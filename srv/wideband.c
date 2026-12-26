/* See wideband.h. */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "daemon.h"
#include "config.h"
#include "wideband.h"

#define WORDS      WIDEBAND_WORDS
#define RECHECK_MS 10000u       /* a restart of the part by the driver loads the standard filters */

/* TXACIIR_B0_1 on, the filter from the line to the box */
static unsigned address(int word) { return 518u + (unsigned)word; }

/* Fifth order at 16 kHz, 29-bit two's complement, 2^27 is 1.0: section 1
 * (B0, B1, A1), sections 2 and 3 (B0, B1, B2, A1, A2 each). The gain in the
 * band is one half. */
static const uint32_t filter[2][WORDS] = {
    /* 0.5 dB down at 3450 Hz, 6 dB at 3750 Hz, 15 dB at 4000 Hz */
    { 0x03538E80, 0x03538E80, 0x01AA9100, 0x0216D100, 0x02505400, 0x0216D100, 0x02CB8100, 0x1D7FA500,
      0x02CD9B00, 0x01276D00, 0x02CD9B00, 0x02335300, 0x19D5F700 },
    /* flat to 3750 Hz, 0.7 dB down at 3900 Hz, 2.6 dB at 4000 Hz, 12 dB at 4250 Hz */
    { 0x033B9A00, 0x033B9A00, 0x01E09200, 0x02598800, 0x02D50D80, 0x02598800, 0x02133180, 0x1CFC0400,
      0x0321C180, 0x01DBF300, 0x0321C180, 0x002C5800, 0x1973A180 },
};

const uint32_t *wideband_set(int which) { return filter[!!which]; }

int wideband_match(const uint32_t *words)
{
    unsigned m = 3;             /* bit f set while every word so far is filter f's */
    int f, w;
    for (w = 0; w < WORDS; w++)
        for (f = 0; f < 2; f++)
            if ((words[w] & 0x1FFFFFFFu) != filter[f][w]) m &= ~(1u << f);
    return m == 1 ? 0 : m == 2 ? 1 : -1;
}

int wideband_should_write(int cur, int target) { return cur >= 0 && cur != target; }

enum { CHECK = 0, WRITE, VERIFY, REST };
static struct {
    char     path[200];
    int      state, word, now, target, failed, known;
    uint32_t rest_ms;
    unsigned match;             /* bit f: every word read so far is filter f's */
} P[2];

void wideband_set_path(int port, const char *path)
{
    memset(&P[port], 0, sizeof P[port]);
    snprintf(P[port].path, sizeof P[port].path, "%s", path);
}

/* try again after RECHECK_MS; the reason is logged once */
static void give_up(int port, int want, uint32_t now_ms, const char *why)
{
    if (!P[port].failed) logf_(CFG_LOG_WARN, "port %d: receive filter: %s", port + 1, why);
    P[port].failed = 1;
    P[port].now = want;
    P[port].rest_ms = now_ms;
    P[port].state = REST;
}

/* the attribute of the one device bound to the line driver */
static int find(int port)
{
    static const char dir[] = "/sys/bus/platform/drivers/v90line";
    struct dirent *e;
    DIR *d;
    if (P[port].path[0]) return 0;
    if (!(d = opendir(dir))) return -1;
    while (!P[port].path[0] && (e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        snprintf(P[port].path, sizeof P[port].path, "%s/%.100s/%s", dir, e->d_name, port ? "slic2" : "slic");
        if (access(P[port].path, W_OK)) P[port].path[0] = '\0';
    }
    closedir(d);
    return P[port].path[0] ? 0 : -1;
}

static int request(const char *path, const char *req, uint32_t *val)
{
    char t[64];
    unsigned a;
    ssize_t n = -1;
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (write(fd, req, strlen(req)) != (ssize_t)strlen(req)) { close(fd); return -1; }
    close(fd);
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    n = read(fd, t, sizeof t - 1);
    close(fd);
    if (n <= 0) return -1;
    t[n] = '\0';
    return sscanf(t, "ram %u = %x", &a, val) == 2 ? 0 : -1;
}

void wideband_poll(int port, int want, int idle, uint32_t now_ms)
{
    char req[40];
    uint32_t v = 0;
    int f;
    if (port < 0 || port > 1) return;
    if (!idle && P[port].state != WRITE) return;    /* a set begun is written to its end */
    want = !!want;
    if (P[port].state == REST) {
        if (P[port].now == want && now_ms - P[port].rest_ms < RECHECK_MS) return;
        P[port].state = CHECK;
        P[port].word = 0;
    }
    if (find(port)) { give_up(port, want, now_ms, "no line driver"); return; }
    if (P[port].word == 0) {
        P[port].match = 3;
        if (P[port].state == CHECK) P[port].target = want;
    }
    if (P[port].state == WRITE)
        snprintf(req, sizeof req, "w %u %x", address(P[port].word), (unsigned)filter[P[port].target][P[port].word]);
    else
        snprintf(req, sizeof req, "r %u", address(P[port].word));
    if (request(P[port].path, req, &v)) {
        give_up(port, want, now_ms, "the line driver does not answer");
        return;
    }
    if (P[port].state != WRITE) {
        unsigned had = P[port].match;
        for (f = 0; f < 2; f++)
            if ((v & 0x1FFFFFFFu) != filter[f][P[port].word]) P[port].match &= ~(1u << f);
        if (had && !P[port].match)
            logf_(CFG_LOG_WARN, "port %d: receive filter: word %u reads %08x, in neither set", port + 1,
                  address(P[port].word), (unsigned)v);
    }
    if (++P[port].word < WORDS) return;
    P[port].word = 0;
    f = P[port].match == 1 ? 0 : P[port].match == 2 ? 1 : -1;
    if (P[port].state == WRITE) { P[port].state = VERIFY; return; }
    if (P[port].state == VERIFY && f != P[port].target) {
        give_up(port, want, now_ms, "the part does not hold what was written");
        return;
    }
    if (P[port].state == CHECK) {
        if (wideband_should_write(f, P[port].target)) { P[port].state = WRITE; return; }
        /* neither known set: an unknown part or tuning, not one of ours to
         * overwrite. Leave it and rest; the per-word warning above said why. */
        if (f < 0) { give_up(port, want, now_ms, "the current receive filter is in neither set; left as it is"); return; }
    }
    if (P[port].state == VERIFY || P[port].failed || !P[port].known)
        logf_(CFG_LOG_INFO, "port %d: receive filter: %s, read back", port + 1, f ? "wide (3800 Hz)" : "standard (3400 Hz)");
    P[port].known = 1;
    P[port].failed = 0;
    P[port].now = f;
    P[port].rest_ms = now_ms;
    P[port].state = REST;
}
