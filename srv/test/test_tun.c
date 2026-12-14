/* Tests for the frames tun.c writes on a terminal (the PPP way, without a
 * TUN driver: the OBi200): a frame the terminal cannot take whole is
 * finished later, never waited for and never cut short. A pseudo-terminal
 * stands for the kernel's PPP channel; nothing reads it but the test. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "test.h"
#include "tun.h"

#define FRAME 2500
#define FRAMES 24

static long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000L;
}

static uint8_t want[FRAMES * FRAME + 262144], got[sizeof want];
static size_t n_want, n_got;
static tun_tail_t tail;

/* what the terminal has for the other side, up to max octets */
static void take(int s, size_t max)
{
    ssize_t r;
    while (max && n_got < sizeof got && (r = read(s, got + n_got, max < sizeof got - n_got ? max : sizeof got - n_got)) > 0) {
        n_got += (size_t)r; max -= (size_t)r;
    }
}

int main(void)
{
    struct termios t;
    uint8_t f[FRAME], fill[1000];
    int m, s, k, i, kept = 0, dropped = 0, whole = 0, rr;
    long t0, worst = 0;
    ssize_t r;

    (void)signal(SIGPIPE, SIG_IGN);
    m = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0);
    s = open(ptsname(m), O_RDWR | O_NOCTTY);
    CHECK(s >= 0);
    CHECK(tcgetattr(s, &t) == 0);
    cfmakeraw(&t);
    CHECK(tcsetattr(s, TCSANOW, &t) == 0);
    CHECK(fcntl(m, F_SETFL, O_NONBLOCK) == 0 && fcntl(s, F_SETFL, O_NONBLOCK) == 0);

    /* nothing waiting and room: a frame goes whole, nothing kept */
    for (i = 0; i < FRAME; i++) f[i] = (uint8_t)(i * 7);
    CHECK_EQ_I(tun_tail_write(&tail, m, f, 300), 300);
    CHECK_EQ_I(tail.n, 0);
    CHECK_EQ_I(tun_tail_flush(&tail, m), 0);
    for (i = 0; i < 1000 && n_got < 300; i++) { struct timespec ms = { 0, 1000000L }; take(s, 300 - n_got); if (n_got < 300) nanosleep(&ms, NULL); }
    CHECK_EQ_I(n_got, 300);
    CHECK(memcmp(got, f, 300) == 0);
    n_got = 0;

    /* the terminal full: what the other side has not read yet */
    for (i = 0; i < (int)sizeof fill; i++) fill[i] = (uint8_t)(0xa5 ^ i);
    for (k = 1; k; ) {                      /* until it takes no more, even after a pause */
        struct timespec ms = { 0, 20000000L };
        k = 0;
        while ((r = write(m, fill, sizeof fill)) > 0) { memcpy(want + n_want, fill, (size_t)r); n_want += (size_t)r; k = 1; }
        CHECK(r < 0 && errno == EAGAIN);
        nanosleep(&ms, NULL);
    }
    /* full: not one octet of a frame goes, and none is kept */
    errno = 0;
    CHECK_EQ_I(tun_tail_write(&tail, m, f, FRAME), -1);
    CHECK_EQ_I(errno, EAGAIN);
    CHECK_EQ_I(tail.n, 0);

    /* the other side reads a little at a time while frames come: each is
     * taken whole (its rest kept when it does not fit), or dropped whole
     * while a rest still waits; no call waits */
    for (k = 0; k < FRAMES; k++) {
        for (i = 0; i < FRAME; i++) f[i] = (uint8_t)(k * 31 + i);
        take(s, 37 + (size_t)k * 61);
        t0 = now_us();
        r = tun_tail_write(&tail, m, f, FRAME);
        if (now_us() - t0 > worst) worst = now_us() - t0;
        if (r == FRAME) {
            memcpy(want + n_want, f, FRAME); n_want += FRAME;
            if (tail.n) kept++; else whole++;
        } else {
            CHECK(r == -1 && errno == EAGAIN);
            dropped++;
        }
    }
    CHECK(kept > 0);                        /* a rest was kept at least once */
    CHECK(dropped > 0);                     /* and a frame dropped while it waited */
    CHECK(worst < 2000);
    printf("  %d frames whole, %d with a rest kept, %d dropped; slowest call %ld us\n", whole, kept, dropped, worst);

    /* the other side reads all: the rest goes on with tun_tail_flush, and
     * what came out is the frames taken, in order, none cut */
    for (i = 0; i < 100000; i++) {
        take(s, sizeof got);
        t0 = now_us();
        rr = tun_tail_flush(&tail, m);
        if (now_us() - t0 > worst) worst = now_us() - t0;
        if (rr <= 0) break;
    }
    CHECK_EQ_I(rr, 0);
    for (i = 0; i < 1000 && n_got < n_want; i++) {      /* the terminal passes it on in its own time */
        struct timespec ms = { 0, 1000000L };
        take(s, sizeof got);
        if (n_got < n_want) nanosleep(&ms, NULL);
    }
    CHECK_EQ_I(tail.n, 0);
    CHECK_EQ_I(n_got, n_want);
    CHECK(n_got == n_want && memcmp(got, want, n_want) == 0);
    CHECK(worst < 2000);

    /* a write that fails: the rest dropped */
    close(s); close(m);
    tail.n = 10; tail.off = 0;
    CHECK_EQ_I(tun_tail_flush(&tail, m), -1);
    CHECK_EQ_I(tail.n, 0);

    /* a descriptor that is no terminal of ours goes straight through, even
     * 0: no free place in tun.c's table is taken for one in use */
    {
        int pp[2]; uint8_t b[8];
        CHECK(pipe(pp) == 0);
        CHECK(dup2(pp[0], 0) == 0 && fcntl(0, F_SETFL, O_NONBLOCK) == 0);
        CHECK(write(pp[1], "abc", 3) == 3);
        CHECK_EQ_I(tun_read(0, b, sizeof b), 3);
        CHECK(memcmp(b, "abc", 3) == 0);
        close(pp[0]); close(pp[1]);
    }

    T_REPORT("tun");
}
