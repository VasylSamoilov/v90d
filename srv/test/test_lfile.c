/* Tests for the lists read plainly or through zcat (srv/lfile.c): the
 * image's list of boards gzipped reads as the list itself, a piece at a
 * time from a descriptor that never blocks; a file that is not there does
 * not open; a list closed half read leaves no child behind; the serial of
 * a gzipped list is the plain one's. Needs gzip and zcat. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include "test.h"
#include "lfile.h"
#include "bbs.h"
#include "bbssig.h"

#define LIST "../lists/bbs.txt"
static char plain[256 * 1024], got[256 * 1024];

static void nap_ms(long ms) { struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&ts, NULL); }

/* the whole of what f gives, read as the daemon reads a list: a piece at a
 * time, EAGAIN meaning "later" (a millisecond here, a block there); -1 if
 * it would not end in 10 s. *again: how many reads said EAGAIN */
static long drain(lfile_t *f, char *buf, size_t cap, int *again)
{
    size_t n = 0; int tries = 0;
    *again = 0;
    for (;;) {
        ssize_t r = read(f->fd, buf + n, cap - n < 512 ? cap - n : 512);
        if (r > 0) { n += (size_t)r; continue; }
        if (r == 0) return (long)n;
        if (errno != EAGAIN && errno != EINTR) return -1;
        if (++tries > 10000) return -1;
        (*again)++;
        nap_ms(1);
    }
}

/* the board lines among buf[0..n) */
static int boards(const char *buf, long n)
{
    long i, s = 0; int c = 0; bbs_entry e;
    for (i = 0; i < n; i++)
        if (buf[i] == '\n') { if (bbs_line(buf + s, (size_t)(i - s), &e) == BBS_LINE_BBS) c++; s = i + 1; }
    return c;
}

/* job_reap() as the daemon calls it, every block, until no child is left */
static int none_left(void)
{
    int i;
    for (i = 0; i < 200; i++) {
        siginfo_t si;
        job_reap();
        if (waitid(P_ALL, 0, &si, WEXITED | WNOHANG | WNOWAIT) < 0 && errno == ECHILD) return 1;
        nap_ms(5);
    }
    return 0;
}

int main(void)
{
    char dir[] = "/tmp/test_lfile.XXXXXX", gz[64], txt[64], bad[64], cmd[512];
    lfile_t f;
    long n, m;
    int again, fl, k;
    FILE *p;

    if (!mkdtemp(dir)) { perror("mkdtemp"); return 2; }
    p = fopen(LIST, "rb");
    if (!p) { printf("  (no %s)\n", LIST); return 2; }
    n = (long)fread(plain, 1, sizeof plain, p);
    fclose(p);
    CHECK(n > 60000 && n < (long)sizeof plain);
    snprintf(txt, sizeof txt, "%s/v90d.bbs", dir);
    snprintf(gz, sizeof gz, "%s/v90d.bbs.gz", dir);
    snprintf(bad, sizeof bad, "%s/bad.gz", dir);
    snprintf(cmd, sizeof cmd, "cp %s %s && gzip -9 -n -c %s > %s && echo not gzip > %s", LIST, txt, LIST, gz, bad);
    CHECK(system(cmd) == 0);

    /* a plain list: the file itself, no zcat */
    lfile_init(&f);
    CHECK_EQ_I(f.fd, -1);
    CHECK(lfile_open(&f, txt, 1) >= 0 && f.job.pid == 0);
    m = drain(&f, got, sizeof got, &again);
    CHECK(m == n && memcmp(got, plain, (size_t)n) == 0);
    lfile_close(&f);
    CHECK_EQ_I(f.fd, -1);

    /* the image's: gzipped, read through zcat as the same octets, from a
     * descriptor that does not block (it says EAGAIN until zcat has more) */
    CHECK(lfile_open(&f, gz, 1) >= 0 && f.job.pid > 0);
    fl = fcntl(f.fd, F_GETFL);
    CHECK(fl >= 0 && (fl & O_NONBLOCK) != 0);
    CHECK((fcntl(f.fd, F_GETFD) & FD_CLOEXEC) != 0);
    m = drain(&f, got, sizeof got, &again);
    CHECK_EQ_I(m, n);
    CHECK(m == n && memcmp(got, plain, (size_t)n) == 0);
    CHECK(boards(got, m) > 1000 && boards(got, m) == boards(plain, n));
    lfile_close(&f);
    CHECK(f.fd == -1 && f.job.pid == 0);
    CHECK(none_left());                 /* zcat reaped, by the poll that comes round */

    /* a blocking one, for the BBS page (read whole, while no line is in use) */
    CHECK(lfile_open(&f, gz, 0) >= 0);
    fl = fcntl(f.fd, F_GETFL);
    CHECK(fl >= 0 && (fl & O_NONBLOCK) == 0);
    m = drain(&f, got, sizeof got, &again);
    CHECK(m == n && again == 0);
    lfile_close(&f);

    /* closed after a piece (a board found early): zcat stopped and reaped */
    for (k = 0; k < 3; k++) {
        CHECK(lfile_open(&f, gz, 1) >= 0);
        if (k) { nap_ms(20); CHECK(read(f.fd, got, 100) > 0); }
        lfile_close(&f);
        CHECK(f.fd == -1 && f.job.pid == 0);
    }
    CHECK(none_left());

    /* not there: does not open, as open() would not; no zcat started */
    snprintf(cmd, sizeof cmd, "%s/none.gz", dir);
    CHECK(lfile_open(&f, cmd, 1) < 0 && f.fd == -1 && f.job.pid == 0);
    snprintf(cmd, sizeof cmd, "%s/none", dir);
    CHECK(lfile_open(&f, cmd, 1) < 0 && f.fd == -1);
    CHECK(lfile_open(&f, "", 1) < 0);
    /* not gzip: reads as nothing (no list, as an empty file is none) */
    CHECK(lfile_open(&f, bad, 1) >= 0);
    m = drain(&f, got, sizeof got, &again);
    CHECK_EQ_I(m, 0);
    lfile_close(&f);
    CHECK(none_left());

    /* the serial of the image's list, gzipped or not, as bbs_serial_file says */
    CHECK(bbs_serial_file(txt) > 0);
    CHECK(lfile_serial(gz) == bbs_serial_file(txt));
    CHECK(lfile_serial(txt) == bbs_serial_file(txt));
    CHECK(lfile_serial(bad) == 0 && lfile_serial(cmd) == 0);
    CHECK(none_left());

    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
    T_REPORT("lfile");
}
