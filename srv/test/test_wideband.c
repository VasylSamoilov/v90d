/* srv/wideband.c: the receive-filter policy, with no I/O. The point under
 * test is the safety rule: a part whose current coefficients match neither
 * known set (an unknown chip or tuning) is left as it is, never overwritten. */
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test.h"
#include "wideband.h"

/* wideband.c calls logf_ on its I/O paths; the policy under test does not,
 * but the linked object still needs the symbol. */
void logf_(int level, const char *fmt, ...) { (void)level; (void)fmt; }

/* The line driver's attribute, played by a file: the daemon writes a request
 * to it and reads the answer at a later call. The file is emptied when the
 * request is taken, and holds the answer some calls afterwards. */
static char path[] = "/tmp/test_wideband.XXXXXX";
static uint32_t ram[WIDEBAND_WORDS], now;
static int asked, writes, delay, foreign, broken, silent, queued_only;
static void put_text(const char *t) { FILE *f = fopen(path, "w"); if (f) { fputs(t, f); fclose(f); } }
static void step(int want, int idle)
{
    static char ans[64];
    static int left = -1;
    int there = 0;
    char req[64] = "", op;
    unsigned a, v = 0, n;
    FILE *f;
    if ((f = fopen(path, "r"))) { there = fgetc(f) != EOF; fclose(f); }
    wideband_poll(0, want, idle, now += 10);
    if (there) { put_text(""); return; }        /* it has read the answer */
    if (left > 0 && --left == 0) { put_text(foreign > 0 && foreign-- ? "ram  768 = 04fdf376\n" : ans); left = -1; }
    if (!(f = fopen(path, "r"))) return;
    n = (unsigned)fread(req, 1, sizeof req - 1, f); fclose(f); req[n] = '\0';
    if (sscanf(req, "+%c %u %x", &op, &a, &v) < 2) {
        if ((req[0] == 'r' || req[0] == 'w') && req[1] == ' ') { queued_only = 0; put_text(""); }     /* a request that waits */
        return;
    }
    asked++;
    CHECK(left < 0);                /* one at a time */
    CHECK(a >= 518 && a < 518 + WIDEBAND_WORDS);
    if (op == 'w') { ram[a - 518] = v; writes++; }
    snprintf(ans, sizeof ans, broken ? "error\n" : "ram %4u = %08x\n", a, (unsigned)ram[a - 518]);
    put_text("");
    left = silent ? -1 : delay;
}
static void part(int which)
{
    memcpy(ram, wideband_set(which), sizeof ram);
    asked = writes = foreign = broken = silent = 0; delay = 2; put_text("");
    wideband_set_path(0, path);
}
static int steps(int want, int n) { while (n--) step(want, 1); return wideband_match(ram); }

static void test_requests(void)
{
    int fd = mkstemp(path), i;
    CHECK(fd >= 0); if (fd < 0) return;
    close(fd); queued_only = 1;
    /* a part as wanted: read once, 13 words, then left alone for 10 s */
    part(0); CHECK_EQ_I(steps(0, 200), 0); CHECK_EQ_I(asked, WIDEBAND_WORDS); CHECK_EQ_I(writes, 0);
    steps(0, 700); CHECK_EQ_I(asked, WIDEBAND_WORDS);
    steps(0, 400); CHECK_EQ_I(asked, 2 * WIDEBAND_WORDS); CHECK_EQ_I(writes, 0);
    /* the other filter wanted: read, written, read back */
    CHECK_EQ_I(steps(1, 400), 1); CHECK_EQ_I(writes, WIDEBAND_WORDS); CHECK_EQ_I(asked, 5 * WIDEBAND_WORDS);
    /* the answer to somebody else's request: asked again */
    part(0); foreign = 3; CHECK_EQ_I(steps(1, 400), 1); CHECK_EQ_I(asked, 3 * WIDEBAND_WORDS + 3);
    /* a line in use: nothing begun, a set begun is written to its end */
    part(0); for (i = 0; i < 100; i++) step(1, 0);
    CHECK_EQ_I(asked, 0);
    while (writes < 3 && i++ < 1000) step(1, 1);
    for (i = 0; i < 200; i++) step(1, 0);
    CHECK_EQ_I(writes, WIDEBAND_WORDS); CHECK_EQ_I(wideband_match(ram), 1);
    /* a request that failed, and one never answered: given up, tried again
     * after 10 s */
    part(0); broken = 1; steps(1, 100); CHECK_EQ_I(asked, 1); CHECK_EQ_I(writes, 0);
    broken = 0; CHECK_EQ_I(steps(1, 1400), 1);
    part(0); silent = 1; steps(1, 250); CHECK_EQ_I(asked, 1);
    silent = 0; CHECK_EQ_I(steps(1, 1800), 1);
    CHECK_EQ_I(queued_only, 1);
    wideband_set_path(0, ""); unlink(path);
}

int main(void)
{
    uint32_t w[WIDEBAND_WORDS];
    int i;

    /* the two factory-known sets each classify as themselves */
    CHECK_EQ_I(wideband_match(wideband_set(0)), 0);
    CHECK_EQ_I(wideband_match(wideband_set(1)), 1);

    /* the top three bits are not part of the 29-bit coefficient: ignored */
    for (i = 0; i < WIDEBAND_WORDS; i++) w[i] = wideband_set(0)[i] | 0xE0000000u;
    CHECK_EQ_I(wideband_match(w), 0);

    /* one coefficient off by one bit puts the readback in neither set */
    for (i = 0; i < WIDEBAND_WORDS; i++) w[i] = wideband_set(1)[i];
    w[5] ^= 1u;
    CHECK_EQ_I(wideband_match(w), -1);

    /* write only to move a RECOGNIZED part to a different set */
    CHECK_EQ_I(wideband_should_write(0, 1), 1);   /* standard -> wide */
    CHECK_EQ_I(wideband_should_write(1, 0), 1);   /* wide -> standard */
    CHECK_EQ_I(wideband_should_write(1, 1), 0);   /* already at target */
    CHECK_EQ_I(wideband_should_write(0, 0), 0);
    CHECK_EQ_I(wideband_should_write(-1, 1), 0);  /* unrecognized: leave it */
    CHECK_EQ_I(wideband_should_write(-1, 0), 0);  /* unrecognized: leave it */

    test_requests();

    T_REPORT("wideband");
}
