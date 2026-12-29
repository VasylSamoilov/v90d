/* See wideband.h. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "daemon.h"
#include "config.h"
#include "wideband.h"
#include "rxband.h"             /* rxband_filter, RXBAND_WORDS, RXBAND_BASE */

#define WORDS      RXBAND_WORDS
#define RECHECK_MS 10000u       /* a restart of the part by the driver loads the standard filters */
#define ANSWER_MS  2000u        /* a request not answered for this long has failed */

/* TXACIIR_B0_1 on, the filter from the line to the box */
static unsigned address(int word) { return RXBAND_BASE + (unsigned)word; }

const uint32_t *wideband_set(int which) { return rxband_filter[!!which]; }

int wideband_match(const uint32_t *words)
{
    unsigned m = 3;             /* bit f set while every word so far is filter f's */
    int f, w;
    for (w = 0; w < WORDS; w++)
        for (f = 0; f < 2; f++)
            if ((words[w] & 0x1FFFFFFFu) != rxband_filter[f][w]) m &= ~(1u << f);
    return m == 1 ? 0 : m == 2 ? 1 : -1;
}

int wideband_should_write(int cur, int target) { return cur >= 0 && cur != target; }

enum { CHECK = 0, WRITE, VERIFY, REST };
static struct {
    char     path[200];
    int      state, word, now, target, failed, known, none;     /* none: no driver */
    uint32_t rest_ms;
    int      asked;             /* the word's request is with the driver */
    int      begun; uint32_t from_ms;   /* the word is being dealt with, since when */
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
    P[port].begun = 0;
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

/* The driver does a request that begins with + in its own time and the write
 * returns at once: this runs between two blocks of audio and must not wait.
 * 0, 1 when another request is under way, -1 */
static int ask(const char *path, const char *req)
{
    int r = 0, fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (write(fd, req, strlen(req)) != (ssize_t)strlen(req)) r = errno == EBUSY ? 1 : -1;
    close(fd);
    return r;
}

/* The answer: 0 and the value of RAM word addr, 1 not there yet, 2 to
 * somebody else's request, -1 */
static int answer(const char *path, unsigned addr, uint32_t *val)
{
    char t[64];
    unsigned a, v;
    ssize_t n;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    n = read(fd, t, sizeof t - 1);
    close(fd);
    if (n < 0) return -1;
    if (n == 0) return 1;
    t[n] = '\0';
    if (strncmp(t, "error", 5) == 0) return -1;
    if (sscanf(t, "ram %u = %x", &a, &v) != 2 || a != addr) return 2;
    *val = v;
    return 0;
}

void wideband_wait(int port, int want, int idle, wake_t *w)
{
    if (port < 0 || port > 1 || P[port].none || (!idle && P[port].state != WRITE)) return;
    if (P[port].state != REST) wake_in(w, WAKE_BLOCK_MS);
    else if (P[port].now != !!want) wake_in(w, 0);
    /* the standard filter, once read back, needs no second look: a restart of the part loads it */
    else if (want || P[port].failed) wake_at(w, P[port].rest_ms + RECHECK_MS);
}

void wideband_poll(int port, int want, int idle, uint32_t now_ms)
{
    char req[40];
    uint32_t v = 0;
    int f, r, got = 0;
    if (port < 0 || port > 1) return;
    if (!idle && P[port].state != WRITE) return;    /* a set begun is written to its end */
    want = !!want;
    if (P[port].state == REST) {
        if (P[port].now == want && now_ms - P[port].rest_ms < RECHECK_MS) return;
        P[port].state = CHECK;
        P[port].word = 0;
    }
    P[port].none = find(port) != 0;
    if (P[port].none) { give_up(port, want, now_ms, "no line driver"); return; }
    if (P[port].word == 0) {
        P[port].match = 3;
        if (P[port].state == CHECK) P[port].target = want;
    }
    if (!P[port].begun) { P[port].begun = 1; P[port].asked = 0; P[port].from_ms = now_ms; }
    if (!P[port].asked) {
        if (P[port].state == WRITE)
            snprintf(req, sizeof req, "+w %u %x", address(P[port].word), (unsigned)rxband_filter[P[port].target][P[port].word]);
        else
            snprintf(req, sizeof req, "+r %u", address(P[port].word));
        r = ask(P[port].path, req);
        P[port].asked = r == 0;
    } else {
        r = answer(P[port].path, address(P[port].word), &v);
        got = r == 0;
        if (r == 2) P[port].asked = 0;
    }
    if (r < 0 || (!got && now_ms - P[port].from_ms > ANSWER_MS)) {
        give_up(port, want, now_ms, "the line driver does not answer");
        return;
    }
    if (!got) return;
    P[port].begun = 0;
    if (P[port].state != WRITE) {
        unsigned had = P[port].match;
        for (f = 0; f < 2; f++)
            if ((v & 0x1FFFFFFFu) != rxband_filter[f][P[port].word]) P[port].match &= ~(1u << f);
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
