/* The dial-out modem's glue in the daemon (dialsvc.c): its memory is there
 * only once the FXO line is opened (-x, the HT813), and the line then runs
 * as before. A pseudo-terminal stands for the FXO line's device. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include "test.h"
#include "waketest.h"
#include "daemon.h"
#include "dialsvc.h"

/* the little of main.c that dialsvc.c uses */
const char *lan_if = "lo";
const char *spec_dir = "/nonexistent";
void logf_(int level, const char *fmt, ...) { (void)level; (void)fmt; }

int main(void)
{
    struct termios t;
    dce_cfg_t dc;
    uint8_t blk[161], tx[80], c;
    int m, s, i, sent = 0;
    wake_t w;
    const status_t *st;

    /* without the FXO line (the HT802, HT801): nothing of it */
    CHECK_EQ_I(dialsvc_fd(), -1);
    CHECK_EQ_I(dialsvc_in_use(), 0);
    CHECK(dialsvc_status() == NULL);
    memset(&w, 0, sizeof w);
    CHECK(!wake_step(&w, dialsvc_wait, 0));
    dialsvc_poll(0);                    /* nothing to do, and nothing touched */

    m = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0);
    s = open(ptsname(m), O_RDWR | O_NOCTTY);
    CHECK(s >= 0 && tcgetattr(s, &t) == 0);
    cfmakeraw(&t);
    CHECK(tcsetattr(s, TCSANOW, &t) == 0);

    /* a line that is not there: still nothing */
    dce_cfg_default(&dc);
    CHECK_EQ_I(dialsvc_open("/nonexistent/v90fxo", &dc), -1);
    CHECK(dialsvc_status() == NULL);

    /* with the line: the modem, its calls (none yet), the law asked for */
    CHECK_EQ_I(dialsvc_open(ptsname(m), &dc), 0);
    CHECK(dialsvc_fd() >= 0);
    st = dialsvc_status();
    CHECK(st != NULL);
    CHECK(st != NULL && st->calls_total == 0);
    CHECK(read(m, &c, 1) == 1 && c == 'u');
    CHECK_EQ_I(dialsvc_in_use(), 0);

    /* blocks of silence on hook: each answered with 80 codewords, and the
     * hook said once ('h', after the first) */
    memset(blk, 0, sizeof blk);
    CHECK(fcntl(m, F_SETFL, O_NONBLOCK) == 0);
    for (i = 0; i < 20; i++) {
        int tries;
        CHECK(write(m, blk, sizeof blk) == (ssize_t)sizeof blk);
        dialsvc_block();
        CHECK(!wake_step(&w, dialsvc_wait, (uint32_t)i * 10));      /* no port set, no computer */
        for (tries = 0; tries < 100 && sent < (i + 1) * 80 + 1; tries++) {
            ssize_t r = read(m, tx, sizeof tx);
            if (r > 0) sent += (int)r;
            else usleep(1000);
        }
    }
    CHECK_EQ_I(sent, 20 * 80 + 1);
    CHECK(dialsvc_fd() >= 0);
    CHECK_EQ_I(dialsvc_in_use(), 0);
    CHECK(dialsvc_status() == st);

    /* going down: on hook, the line closed */
    dialsvc_stop();
    CHECK_EQ_I(dialsvc_fd(), -1);
    for (i = 0; i < 100 && read(m, &c, 1) != 1; i++) usleep(1000);
    CHECK(c == 'h');
    close(s); close(m);
    T_REPORT("dialsvc");
}
