/* Interop against KallistiOS libppp, the PPP stack of a Dreamcast running
 * openMenu (issue #113). Host only, not part of `make test`, nothing here
 * is shipped: libppp is built from its own sources (a KallistiOS checkout,
 * KOS_ADDONS=<KallistiOS>/addons, see the Makefile) against the shims in
 * test/kos_shim, and talks to our server over a simulated modem line.
 *
 * The line carries 3360 octets/s each way (33600 bit/s, ten bits an octet)
 * behind a fixed latency, and the clock is simulated: libppp's ppp_main
 * runs as it does on the console, and every pass of its loop (thd_pass)
 * is one millisecond for both ends.
 *
 * openMenu as reported: it says nothing for 5 s after the modems connect,
 * then sends its first Configure-Request [ACCM 0, Magic-Number, ACFC]
 * (libppp's defaults) and logs in with PAP. What reached the console in
 * those 5 s is either thrown away or still waiting in its modem's buffer;
 * both are tried. A variant has the console lose the first of two frames
 * that come one right behind the other, as once seen on the issue.
 *
 * Usage: interop_kos [-v]     (-v: every scenario's frame trace) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ppp.h"
#include "ppp_fsm.h"
#include "ppp_hdlc.h"
#include "kos_glue.h"

#define LINE_US_PER_OCTET 298u      /* 1e6 / 3360 */
#define LINE_LATENCY_US   40000u
#define KOS_START_MS      5000u
#define GIVE_UP_MS        70000u

static const ppp_user_t users[] = { { "openMenu", "openMenu" } };

/* what the console loses of what we send it once libppp runs */
enum {
    LOSE_NONE,
    LOSE_FIRST_OF_PAIR,     /* the first of frames we send in the same ms */
    LOSE_FIRST_ACK          /* our first LCP Configure-Ack */
};

typedef struct {
    const char *name;
    unsigned auth;          /* our cfg.auth */
    unsigned comp;          /* our cfg.comp */
    int buffered;           /* what came in the first 5 s waits for libppp */
    int lose;               /* LOSE_* */
} scenario_t;

#define A_NONE  PPP_AUTH_NONE, PPP_COMP_NONE
#define A_PAP   PPP_AUTH_PAP, PPP_COMP_NONE
/* a PAP port with encryption on request (srv.c call_ppp_options) */
#define A_ALL   PPP_AUTH_MSCHAPV1 | PPP_AUTH_MSCHAPV2 | PPP_AUTH_CHAP | PPP_AUTH_PAP, \
                PPP_COMP_DEFLATE | PPP_COMP_MPPC

static const scenario_t scenarios[] = {
    { "auth none, early frames lost",             A_NONE, 0, LOSE_NONE },
    { "auth none, early frames buffered",         A_NONE, 1, LOSE_NONE },
    { "PAP, early frames lost",                   A_PAP,  0, LOSE_NONE },
    { "PAP, early frames buffered",               A_PAP,  1, LOSE_NONE },
    { "MS-CHAP..PAP, early frames lost",          A_ALL,  0, LOSE_NONE },
    { "MS-CHAP..PAP, early frames buffered",      A_ALL,  1, LOSE_NONE },
    { "auth none, first of a pair lost",          A_NONE, 1, LOSE_FIRST_OF_PAIR },
    { "PAP, first of a pair lost",                A_PAP,  1, LOSE_FIRST_OF_PAIR },
    { "MS-CHAP..PAP, first of a pair lost",       A_ALL,  1, LOSE_FIRST_OF_PAIR },
    { "auth none, our first Ack lost",            A_NONE, 0, LOSE_FIRST_ACK },
    { "PAP, our first Ack lost",                  A_PAP,  0, LOSE_FIRST_ACK },
    { "PAP, buffered, our first Ack lost",        A_PAP,  1, LOSE_FIRST_ACK },
    { "MS-CHAP..PAP, our first Ack lost",         A_ALL,  0, LOSE_FIRST_ACK },
};
#define N_SCEN (sizeof scenarios / sizeof scenarios[0])

/* ---- the run's log, printed when asked for or when the run fails ---- */
static char logbuf[1 << 20];
static size_t log_n;
static int verbose;

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    va_list ap;
    int k;

    if (log_n >= sizeof logbuf - 1)
        return;
    va_start(ap, fmt);
    k = vsnprintf(logbuf + log_n, sizeof logbuf - log_n, fmt, ap);
    va_end(ap);
    if (k > 0)
        log_n += (size_t)k < sizeof logbuf - log_n ? (size_t)k : sizeof logbuf - log_n - 1;
}

/* ---- the clock and the line ---- */
static uint64_t now_ms;
static const scenario_t *sc;
static ppp_t S;

typedef struct {
    uint8_t  b[1 << 16];
    uint64_t due[1 << 16];          /* µs */
    size_t   head, tail;
    uint64_t free_us;               /* when the line is next free */
} line_t;
static line_t down, up;             /* down: towards the console */

static void line_put(line_t *l, const uint8_t *b, size_t n)
{
    uint64_t t0 = now_ms * 1000u + LINE_LATENCY_US;
    size_t i;

    if (l->free_us < t0)
        l->free_us = t0;
    for (i = 0; i < n; i++) {
        size_t nt = (l->tail + 1) & ((1u << 16) - 1);
        if (nt == l->head)
            return;
        l->b[l->tail] = b[i];
        l->due[l->tail] = l->free_us;
        l->free_us += LINE_US_PER_OCTET;
        l->tail = nt;
    }
}

static size_t line_get(line_t *l, uint8_t *out, size_t max)
{
    size_t n = 0;

    while (l->head != l->tail && n < max && l->due[l->head] <= now_ms * 1000u) {
        out[n++] = l->b[l->head];
        l->head = (l->head + 1) & ((1u << 16) - 1);
    }
    return n;
}

/* ---- decoding both directions for the trace ---- */
static ppp_hdlc_rx_t dec_dc;        /* what the console sent, accm 0 */
static uint32_t dc_unescaped;       /* control octets the console sent bare */

static const char *code_name(uint16_t proto, uint8_t code)
{
    static const char *const cp[] = { "?", "Conf-Req", "Conf-Ack", "Conf-Nak",
        "Conf-Rej", "Term-Req", "Term-Ack", "Code-Rej", "Proto-Rej",
        "Echo-Req", "Echo-Rep", "Discard" };
    if (proto == 0xc023)
        return code == 1 ? "Auth-Req" : code == 2 ? "Auth-Ack" : code == 3 ? "Auth-Nak" : "?";
    return code < sizeof cp / sizeof cp[0] ? cp[code] : "?";
}

static const char *proto_name(uint16_t proto)
{
    switch (proto) {
    case 0xc021: return "LCP";
    case 0xc023: return "PAP";
    case 0xc223: return "CHAP";
    case 0x8021: return "IPCP";
    case 0x80fd: return "CCP";
    default:     return "proto";
    }
}

static void log_packet(const char *who, uint16_t proto, const uint8_t *p, size_t n,
                       const char *note)
{
    size_t i, show = proto == 0xc023 ? 4 : n;

    logf_("%6llu %s %-4s", (unsigned long long)now_ms, who, proto_name(proto));
    if (n >= 4)
        logf_(" %-9s id=%-3u", code_name(proto, p[0]), p[1]);
    for (i = 4; i < show && i < 40; i++)
        logf_(" %02x", p[i]);
    logf_("%s\n", note);
}

static void our_trace(void *ctx, int out, uint32_t ms, uint16_t proto,
                      const uint8_t *pkt, size_t n, size_t len)
{
    (void)ctx; (void)ms; (void)len;
    log_packet(out ? "v90d >" : "v90d <", proto, pkt, n, "");
}

void kos_harness_tx(const uint8_t *b, size_t n)
{
    size_t i;

    line_put(&up, b, n);
    for (i = 0; i < n; i++) {
        uint8_t c = b[i];
        if (c < 0x20 && !dec_dc.escaped)
            dc_unescaped++;
        if (ppp_hdlc_rx_byte(&dec_dc, c)) {
            uint16_t proto;
            size_t off;
            if (ppp_hdlc_parse(dec_dc.buf, dec_dc.len, 1, 1, &proto, &off) == 0 && proto >= 0x8000)
                log_packet("DC    >", proto, dec_dc.buf + off, dec_dc.len - off,
                           dc_unescaped ? "   (control octets sent unescaped)" : "");
            dc_unescaped = 0;
        }
    }
}

void kos_harness_log(const char *msg)
{
    logf_("%6llu DC     libppp: %s\n", (unsigned long long)now_ms, msg);
}

uint64_t kos_harness_now(void) { return now_ms; }

/* ---- the console's losses ---- */
static int lost_ack;

/* is the frame b[0..n) (flags excluded, still escaped) an LCP Conf-Ack? */
static int is_lcp_ack(const uint8_t *b, size_t n)
{
    uint8_t d[6];
    size_t i, k = 0;

    for (i = 0; i < n && k < sizeof d; i++)
        d[k++] = b[i] == 0x7d && i + 1 < n ? (uint8_t)(b[++i] ^ 0x20) : b[i];
    return k == 6 && d[0] == 0xff && d[1] == 0x03 && d[2] == 0xc0 && d[3] == 0x21 &&
           d[4] == PPP_CONF_ACK;
}

/* Take the frames the console loses out of one burst of ours. The burst
 * is flags and frames; each frame is kept with the flag that closes it. */
static size_t lose_frames(uint8_t *buf, size_t n)
{
    static uint8_t keep[4096];
    size_t i = 0, k = 0, frames = 0, nth = 0;

    for (i = 0; i < n; i++)
        if (buf[i] == 0x7e && i > 0 && buf[i - 1] != 0x7e)
            frames++;
    i = 0;
    while (i < n && buf[i] == 0x7e)
        keep[k++] = buf[i++];
    while (i < n) {
        size_t s = i, e;
        int drop = 0;

        while (i < n && buf[i] != 0x7e)
            i++;
        e = i;                              /* buf[e] closes the frame */
        if (sc->lose == LOSE_FIRST_OF_PAIR)
            drop = frames >= 2 && nth == 0;
        else if (sc->lose == LOSE_FIRST_ACK)
            drop = !lost_ack && is_lcp_ack(buf + s, e - s);
        if (drop) {
            if (sc->lose == LOSE_FIRST_ACK)
                lost_ack = 1;
            logf_("%6llu line   the console loses frame %zu of %zu we sent together\n",
                  (unsigned long long)now_ms, nth + 1, frames);
        } else {
            memcpy(keep + k, buf + s, e - s);
            k += e - s;
            if (e < n)
                keep[k++] = 0x7e;
        }
        nth++;
        i = e < n ? e + 1 : e;
    }
    memcpy(buf, keep, k);
    return k;
}

/* ---- the end of a run ---- */
static int finished(void);

static void report_and_exit(int ok, const char *why)
{
    ppp_status_t st;

    ppp_get_status(&S, &st);
    logf_("result: %s (%s); v90d phase %d, LCP state %d, end %d, bad FCS %u; "
          "console phase %d\n", ok ? "converged" : "FAILED", why, st.phase,
          st.lcp_state, st.end_reason, st.counters.rx_bad_fcs, kos_glue_phase());
    if (verbose || !ok)
        fwrite(logbuf, 1, log_n, stdout);
    fflush(stdout);
    _exit(ok ? 0 : 1);
}

void kos_harness_step(void)
{
    uint8_t buf[4096];
    size_t n;

    now_ms++;
    ppp_tick(&S, 1);

    /* what we send now goes onto the line, in one burst */
    n = ppp_output_bytes(&S, buf, sizeof buf);
    if (n && sc->lose != LOSE_NONE && kos_glue_running())
        n = lose_frames(buf, n);
    if (n)
        line_put(&down, buf, n);

    while ((n = line_get(&down, buf, sizeof buf)) > 0)
        if (kos_glue_running() || sc->buffered)
            kos_glue_rx_put(buf, n);
    while ((n = line_get(&up, buf, sizeof buf)) > 0) {
        ppp_status_t a, b;
        ppp_get_status(&S, &a);
        ppp_input_bytes(&S, buf, n);
        ppp_get_status(&S, &b);
        if (b.counters.rx_bad_fcs != a.counters.rx_bad_fcs)
            logf_("%6llu v90d   frame from the console dropped: bad FCS (%u so far)\n",
                  (unsigned long long)now_ms, b.counters.rx_bad_fcs);
    }
    finished();
}

static int finished(void)
{
    ppp_status_t st;

    ppp_get_status(&S, &st);
    if (st.ip_up && kos_glue_phase() == KOS_PHASE_NETWORK)
        report_and_exit(1, "IPCP up at both ends");
    if (st.phase == PPP_PHASE_DEAD)
        report_and_exit(0, "our side gave up");
    if (now_ms >= GIVE_UP_MS)
        report_and_exit(0, "time limit");
    return 0;
}

static void run(const scenario_t *s)
{
    ppp_config_t c;

    sc = s;
    ppp_config_default(&c);
    c.auth = s->auth;
    c.comp = s->comp;
    c.users = users;
    c.n_users = 1;
    c.our_ip = PPP_IP4(10, 0, 0, 1);
    c.peer_ip = PPP_IP4(10, 0, 0, 2);
    c.dns1 = PPP_IP4(10, 0, 0, 1);
    c.seed = 0x1130u;
    c.trace = our_trace;
    ppp_init(&S, &c);
    ppp_hdlc_rx_init(&dec_dc, PPP_HDLC_BUF);
    dec_dc.rx_accm = 0;
    logf_("== %s\n", s->name);
    ppp_lower_up(&S);
    while (now_ms < KOS_START_MS)
        kos_harness_step();
    logf_("%6llu DC     openMenu starts libppp\n", (unsigned long long)now_ms);
    kos_glue_run("openMenu", "openMenu");
    logf_("%6llu DC     libppp's ppp_main returned (phase Dead)\n", (unsigned long long)now_ms);
    for (;;)
        kos_harness_step();
}

int main(int argc, char **argv)
{
    size_t i;
    int failed = 0;

    verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (i = 0; i < N_SCEN; i++) {
        pid_t pid = fork();
        int status = 0;

        if (pid == 0)
            run(&scenarios[i]);
        if (pid < 0 || waitpid(pid, &status, 0) != pid) {
            printf("FAIL  %s: could not run\n", scenarios[i].name);
            failed++;
            continue;
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            printf("ok    %s\n", scenarios[i].name);
        } else {
            printf("FAIL  %s\n", scenarios[i].name);
            failed++;
        }
    }
    if (failed)
        printf("KOS INTEROP: %d of %zu scenarios FAILED\n", failed, N_SCEN);
    else
        printf("KOS INTEROP: all %zu scenarios converge\n", N_SCEN);
    return failed ? 1 : 0;
}
