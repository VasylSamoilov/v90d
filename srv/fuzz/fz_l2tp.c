/* Fuzz target: the L2TP access concentrator (l2tp.c) on what the LNS sends
 * and what the caller's modem sends. Its parser is static, so this file
 * includes l2tp.c, as test/test_l2tp.c does, and drives a tunnel as
 * l2tp_poll would: a datagram from the LNS goes to control() or data() by
 * its T bit, after the same checks. No socket is opened (the tunnel's is
 * -1: what it sends goes nowhere).
 *
 * The first octet picks the tunnel's state: 0 the start request is out
 * (shared secret "sample", our challenge 00 01 .. 0f), 1 the same without
 * a secret, 2 the call is being asked for, 3 the call is up. Then records
 * of [kind][length, 2 octets big-endian][octets]: kind % 3 == 0 a datagram
 * from the LNS, 1 octets from the caller's modem, 2 time passes (the
 * length is the milliseconds) and the tunnel is polled. Test side only. */
#include <stdlib.h>
#include "../l2tp.c"

srv_t S[PORTS];
int n_ports = 1;
static volatile unsigned sink;

void logf_(int level, const char *fmt, ...) { (void)level; (void)fmt; }
const char *srv_dialed(const srv_t *s) { (void)s; return "5551111"; }
void srv_hangup(srv_t *s) { (void)s; }
int srv_link(const srv_t *s, uint32_t *a, int *on)
{
    (void)s; *a = 0; *on = 1; return SRV_LINK_L2TP;
}
size_t srv_send_raw(srv_t *s, const uint8_t *p, size_t n)
{
    size_t i;
    (void)s;
    for (i = 0; i < n; i++) sink += p[i];
    return n;
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const int states[4] = { START, START, CALL, UP };
    tunnel *t = &lines[0];
    uint32_t now = 1000;
    unsigned st;
    int i;
    if (n < 1) return 0;
    st = d[0] % 4;
    d++; n--;
    memset(t, 0, sizeof *t);
    memset(&S[0], 0, sizeof S[0]);
    S[0].cfg.lns = 0x7f000001u;
    if (st != 1) strcpy(S[0].cfg.tunnel_secret, "sample");
    t->fd = -1;
    t->peer.sin_family = AF_INET;
    t->peer.sin_addr.s_addr = htonl(0x7f000001u);
    t->state = states[st];
    t->started = now;
    t->local_t = 0x1235; t->local_s = 0x4321;
    for (i = 0; i < 16; i++) t->challenge[i] = (uint8_t)i;
    ppp_hdlc_rx_init(&t->rx, PPP_HDLC_BUF); t->rx.rx_accm = 0;
    if (st <= 1) { t->ns = 1; t->nr = 0; }
    else { t->peer_t = 123; t->ns = st == 2 ? 3 : 4; t->nr = st == 2 ? 1 : 2; }
    if (st == 3) { t->peer_s = 321; t->keepalive = now + 30000; }

    while (n >= 3 && t->state != FAILED) {
        unsigned kind = d[0] % 3;
        size_t len = (size_t)d[1] << 8 | d[2];
        d += 3; n -= 3;
        if (kind == 2) {
            now += (uint32_t)len;
            l2tp_poll(now);
            continue;
        }
        if (len > n) len = n;
        if (kind == 1) {
            l2tp_from_modem(S, d, len);
        } else if (len >= 2 && len < 2048 && !t->len) {
            if (d[0] & 128) control(t, &S[0], d, len, htons(1701), now);
            else data(t, d, len);
        }
        d += len; n -= len;
    }
    l2tp_poll(now + 1);
    return 0;
}
