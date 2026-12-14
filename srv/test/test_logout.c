/* Tests for the daemon's log output (srv/logout.c). On the box the daemon's
 * stderr is the serial console, a tty that drains at 115200 baud, about 11 KB
 * a second. A burst of log lines must never make the 10 ms loop wait for it:
 * on a tty a line that does not fit is dropped and counted, while a pipe or a
 * file (the tests, a log collector) still gets every byte. */
#define _XOPEN_SOURCE 700
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test.h"
#include "logout.h"

static void on_alarm(int sig)
{
    (void)sig;
    printf("  FAIL logout_write blocked on a full tty\n");
    printf("logout: blocked\n");
    _exit(1);
}

static void tty_full_drops(void)
{
    char line[81]; logout_t o; int m, s, i;
    m = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(m >= 0);
    if (m < 0) return;
    CHECK(grantpt(m) == 0);
    CHECK(unlockpt(m) == 0);
    s = open(ptsname(m), O_WRONLY | O_NOCTTY);
    CHECK(s >= 0);
    if (s < 0) { close(m); return; }
    memset(line, 'x', 79); line[79] = '\n'; line[80] = 0;
    logout_open(&o, s);
    signal(SIGALRM, on_alarm);
    alarm(5);
    for (i = 0; i < 4000; i++) logout_write(&o, line, 80);   /* 320 KB, nobody reading */
    alarm(0);
    CHECK(o.dropped > 0);
    CHECK(o.dropped < 4000);                                  /* the first lines did fit */
    /* the shared descriptor the daemon was handed stays as it was: blocking */
    CHECK((fcntl(s, F_GETFL) & O_NONBLOCK) == 0);
    logout_close(&o);
    close(s); close(m);
}

static void pipe_keeps_all(void)
{
    char buf[4096]; logout_t o; int p[2], i, n, got = 0;
    CHECK(pipe(p) == 0);
    logout_open(&o, p[1]);
    for (i = 0; i < 20; i++) logout_write(&o, "v90d info: hello\n", 17);
    logout_close(&o);
    close(p[1]);
    while ((n = (int)read(p[0], buf + got, sizeof buf - (size_t)got)) > 0) got += n;
    close(p[0]);
    CHECK_EQ_I(got, 20 * 17);
    CHECK(memcmp(buf, "v90d info: hello\n", 17) == 0);
    CHECK_EQ_I(o.dropped, 0);
}

static void bad_fd_is_harmless(void)
{
    logout_t o;
    logout_open(&o, -1);
    logout_write(&o, "x\n", 2);                               /* no crash, counted */
    CHECK_EQ_I(o.dropped, 1);
    logout_close(&o);
}

int main(void)
{
    tty_full_drops();
    pipe_keeps_all();
    bad_fd_is_harmless();
    T_REPORT("logout");
}
