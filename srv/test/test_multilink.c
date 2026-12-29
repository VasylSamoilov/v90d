/* Multilink on the two ports (RFC 1990): a client with two modems dials
 * both, its logins join in one connection, and lines go and come back. The
 * modems are libv90modem's, joined to the ports without a line between. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "srv.h"
#include "mlclient.h"

static srv_t S[2];
static cfg_t C;
static uint32_t loop_ms;

static int c_ip, c_bad, c_last, s_ip, s_bad, s_last;

/* packet k, 24 to 1500 octets made from k */
static size_t mkp(uint32_t k, uint8_t *p)
{
    size_t n = 24 + k * 2654435761u % 1477, i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(i * 31 + k * 7);
    p[0] = 0x45; p[4] = (uint8_t)(k >> 8); p[5] = (uint8_t)k; p[9] = 17;
    return n;
}
static void got(const uint8_t *p, size_t n, int *count, int *bad, int *last)
{
    uint8_t w[1600]; int k = p[4] << 8 | p[5];
    if (mkp((uint32_t)k, w) != n || memcmp(w, p, n) != 0 || k <= *last) ++*bad;
    *last = k; ++*count;
}
static void arrived(const uint8_t *p, size_t n) { got(p, n, &c_ip, &c_bad, &c_last); }
static void from_client(void *ctx, const uint8_t *p, size_t n) { (void)ctx; got(p, n, &s_ip, &s_bad, &s_last); }

/* ---- the ports ---- */
/* the ports' network devices as netsvc.c has them: dev[p] is port p's */
static struct { int mtu, set; } net[2];
static int swaps, dev[2];
static void swapped(void) { int t = dev[0]; dev[0] = dev[1]; dev[1] = t; swaps++; srv_swap_address(&S[0], &S[1]); }
static void mtu(void *ctx)
{
    int d = dev[(srv_t *)ctx == &S[1]], m = srv_call_mtu(ctx);
    if (net[d].mtu != m) { net[d].mtu = m; net[d].set++; }
}

static void go(void)
{
    int p, k;
    for (p = 0; p < 2; p++) {
        for (k = 0; k < 80; k++) {
            client_sample(p);
            P[p].hear = v90m_g711_decode(0, srv_tick_lin(&S[p], P[p].off, P[p].off ? P[p].say : 0));
        }
        client_block(p);
    }
    loop_ms += 10;
}
static void go_ms(int ms) { for (; ms > 0; ms -= 10) go(); }

static void setup(int two)
{
    int i;
    /* what the calls before hold goes back */
    if (P[0].off || P[1].off) { P[0].off = P[1].off = 0; go_ms(500); }
    client_reset();
    c_ip = c_bad = s_ip = s_bad = swaps = 0; c_last = s_last = -1;
    dev[0] = 0; dev[1] = 1;
    cfg_default(&C);
    C.multilink = 1; C.auth = CFG_AUTH_LOGIN; C.logins = CFG_LOGIN_PAP; C.v42 = 0; C.deflate = C.mppc = 0;
    C.n_users = 2; strcpy(C.users[0].name, "alice"); strcpy(C.users[0].secret, "pw"); C.users[0].two_links = (uint8_t)two;
    strcpy(C.users[1].name, "bob"); strcpy(C.users[1].secret, "pw"); C.users[1].two_links = 1;
    C.ppp_peer = 0x0a404002u; C.port2.ppp_peer = 0x0a404003u;
    for (i = 0; i < 2; i++) {
        cfg_t v; cfg_for_port(&C, i, &v);
        srv_init(&S[i], &v, 7u + (uint32_t)i, from_client, NULL);
        srv_set_rx_linear(&S[i], 1);
        srv_set_mtu_fn(&S[i], mtu, &S[i]);
        net[i].mtu = srv_call_mtu(&S[i]); net[i].set = 0;
    }
    srv_set_pair(&S[0], &S[1], (const uint8_t *)"\x02\0\0\0\0\x09", swapped);
    go_ms(100);
}

static void call(int p, unsigned mods)
{
    int i;
    client_dial(p, mods, "5550123");
    for (i = 0; i < 6000 && S[p].status.line != ST_LINE_CONNECTED; i++) go();
    CHECK_EQ_I(S[p].status.line, ST_LINE_CONNECTED);
    go_ms(4000);
}
static void hang_up(int p) { P[p].off = 0; go_ms(500); }

/* packets a to b both ways, each of the client's in as many pieces as it
 * has lines up; port: the one the server's go to */
static int lose = -1;    /* the packet whose last piece the line loses */
static void traffic(int port, int a, int b)
{
    const int all = b - a - (lose >= a && lose < b);
    static uint8_t w[1700]; int to = a, i, k, idle = 0;
    s_ip = c_ip = 0;
    for (k = a; k < b; k++) {
        size_t n = mkp((uint32_t)k, w);
        client_send(w, n, k == lose);
        for (i = 0; i < 100; i++) {
            while (to < b) { n = mkp((uint32_t)to, w); if (srv_send_ip(&S[port], w, n) != 0) break; to++; }
            go();
            if (s_ip >= k - a) break;
        }
    }
    while (idle++ < 3000 && (s_ip < all || c_ip < b - a)) go();
    CHECK_EQ_I(s_ip, all); CHECK_EQ_I(s_bad, 0); CHECK_EQ_I(c_ip, b - a); CHECK_EQ_I(c_bad, 0);
}
static ppp_status_t *status(int p) { static ppp_status_t st; ppp_get_status(&S[p].dce.ppp, &st); return &st; }

static void test_join(unsigned m1, unsigned m2)
{
    uint32_t t;
    int a, b;
    setup(1);
    call(0, m1);
    CHECK(L[0].login == 2 && L[0].ip == 0x0a404002u); CHECK_EQ_I(status(0)->links, 1); CHECK_EQ_I(status(0)->multilink, 1);
    call(1, m2);
    CHECK(L[1].login == 2 && !L[1].network && !L[1].ended); CHECK_EQ_I(status(0)->links, 2); CHECK_EQ_I(status(1)->links, 2);
    CHECK_EQ_I(srv_ip_up(&S[1]), 1);
    t = loop_ms; traffic(0, 0, 60);
    a = L[0].frags; b = L[1].frags;
    CHECK(net[0].set == 0 && net[1].set == 0);
    printf("  %u and %u bit/s: 60 packets each way in %.1f s, %d and %d fragments\n", S[0].status.down_bps, S[1].status.down_bps, (loop_ms - t) / 1000.0, a, b);
    CHECK(a > 10 && b > 10);
    /* a second line that carries nothing of its own is not idle */
    CHECK(S[1].tel.idle_s < 5);
    /* a piece that is lost costs its packet and does not hold up those after it */
    CHECK_EQ_I(status(0)->counters.mp_lost, 0);
    lose = 62; traffic(0, 60, 64); traffic(0, 64, 70); lose = -1;
    CHECK_EQ_I(status(0)->counters.mp_lost, 1);
    /* the first line goes: the second has the address, the first is free */
    hang_up(0);
    CHECK_EQ_I(swaps, 1); CHECK_EQ_I(status(1)->links, 1);
    CHECK_EQ_I(S[1].cfg.ppp_peer, 0x0a404002u); CHECK_EQ_I(S[0].cfg.ppp_peer, 0x0a404003u);
    traffic(1, 70, 80);
    CHECK_EQ_I(S[1].with_call, 1);
    /* it comes back, then the second goes */
    call(0, m1); CHECK(S[1].with_call == 2 && S[0].with_call == 1); CHECK_EQ_I(status(0)->links, 2); CHECK(!L[0].network);
    traffic(1, 80, 110); CHECK(L[0].frags > 0);
    hang_up(1); CHECK_EQ_I(swaps, 2); CHECK_EQ_I(status(0)->links, 1); CHECK_EQ_I(S[0].cfg.ppp_peer, 0x0a404002u);
    traffic(0, 110, 120);
    /* and the second again, which leaves the first with everything */
    call(1, m2); CHECK_EQ_I(status(1)->links, 2);
    hang_up(1); CHECK_EQ_I(swaps, 2); traffic(0, 120, 130);
    hang_up(0); CHECK_EQ_I(swaps, 2);
}

/* The device of the connection has the client's MRRU from the first line on
 * and until the last one is gone, whichever that is. */
static void test_mtu(void)
{
    uint8_t p[1500];
    setup(1);
    CHECK(net[0].mtu == 1500 && net[1].mtu == 1500);
    /* a line whose own MRU is less: long packets go in fragments */
    K.mru = 576;
    call(0, V90M_MOD_V34); CHECK_EQ_I(status(0)->links, 1); CHECK_EQ_I(status(0)->peer_mru, 576);
    CHECK_EQ_I(net[0].mtu, 1500);
    traffic(0, 0, 20); CHECK(L[0].frags > 10);
    call(1, V90M_MOD_V34); CHECK_EQ_I(status(0)->links, 2); traffic(0, 20, 40);
    CHECK(net[0].set == 0 && net[1].set == 0);
    /* a packet for the address of the second line has nobody to go to */
    CHECK_EQ_I(srv_send_ip(&S[1], p, mkp(41, p)), PPP_ERR_DOWN);

    setup(1);
    K.mrru = 1400;
    call(0, V90M_MOD_V34); CHECK_EQ_I(net[0].mtu, 1400);
    call(1, V90M_MOD_V34); CHECK_EQ_I(status(1)->links, 2);
    hang_up(1);
    call(1, V90M_MOD_V34); CHECK_EQ_I(status(1)->links, 2);
    hang_up(0); CHECK_EQ_I(swaps, 1); CHECK_EQ_I(dev[1], 0);
    call(0, V90M_MOD_V34); CHECK_EQ_I(status(0)->links, 2);
    CHECK_EQ_I(net[0].mtu, 1400); CHECK_EQ_I(net[0].set, 1);
    CHECK_EQ_I(net[1].mtu, 1500); CHECK_EQ_I(net[1].set, 0);
    hang_up(0); hang_up(1);
    CHECK_EQ_I(net[0].mtu, 1500); CHECK_EQ_I(net[0].set, 2); CHECK_EQ_I(net[1].set, 0);
}

static void *no_memory(size_t n) { (void)n; return NULL; }
static int kept(void) { return (S[0].dce.ppp.own.mp.kept != NULL) + (S[1].dce.ppp.own.mp.kept != NULL); }

/* The second line needs memory: refused without it, and the first call goes
 * on. It goes back whichever line is the last, and with the line alone. */
static void test_memory(void)
{
    int last;
    setup(1);
    call(0, V90M_MOD_V34); traffic(0, 0, 10); CHECK_EQ_I(kept(), 0);
    S[0].dce.ppp.b->cfg.mp_get = no_memory;
    call(1, V90M_MOD_V34);
    CHECK(L[1].login == 2 && L[1].ended && !L[1].network); CHECK_EQ_I(S[1].ds.ppp_end, PPP_END_MEMORY);
    CHECK_EQ_I(status(0)->links, 1); CHECK_EQ_I(srv_ip_up(&S[0]), 1);
    hang_up(1); traffic(0, 10, 30); CHECK_EQ_I(swaps, 0);
    S[0].dce.ppp.b->cfg.mp_get = malloc;
    call(1, V90M_MOD_V34); CHECK_EQ_I(status(1)->links, 2); CHECK_EQ_I(kept(), 1); traffic(0, 30, 40);
    hang_up(0); hang_up(1); CHECK_EQ_I(kept(), 0);
    for (last = 0; last < 2; last++) {
        setup(1);
        call(0, V90M_MOD_V34); call(1, V90M_MOD_V34); CHECK_EQ_I(kept(), 1);
        hang_up(!last); CHECK_EQ_I(S[last].dce.ppp.own.mp.kept != NULL, 1); CHECK(S[!last].dce.ppp.own.mp.kept == NULL);
        hang_up(last); CHECK_EQ_I(kept(), 0);
    }
}

static void test_apart(void)
{
    cfg_t v;
    /* one link for the user: the same computer's second line is hung up */
    setup(0); call(0, V90M_MOD_V34); call(1, V90M_MOD_V34);
    CHECK(L[1].login == 2 && L[1].ended && !L[1].network); CHECK_EQ_I(S[1].ds.ppp_end, PPP_END_LINKS);
    CHECK_EQ_I(status(0)->links, 1); CHECK_EQ_I(srv_ip_up(&S[0]), 1); CHECK_EQ_I(swaps, 0);
    /* another computer, or another user: a connection of its own */
    setup(1); call(0, V90M_MOD_V34); K.disc = 2; call(1, V90M_MOD_V34);
    CHECK(L[1].network && L[1].ip == 0x0a404003u); CHECK_EQ_I(status(1)->links, 1);
    setup(1); call(0, V90M_MOD_V34); K.user = "bob"; call(1, V90M_MOD_V34);
    CHECK(L[1].network && L[1].ip == 0x0a404003u); CHECK_EQ_I(status(1)->links, 1);
    /* off: not offered, and the client's request turned down */
    setup(1);
    C.multilink = 0;
    cfg_for_port(&C, 0, &v); srv_reconfigure(&S[0], &v);
    K.multilink = 0; call(0, V90M_MOD_V34); CHECK_EQ_I(status(0)->multilink, 0); CHECK_EQ_I(status(0)->ip_up, 1);
}

int main(void)
{
    test_join(V90M_MOD_V34, V90M_MOD_V34);
    test_join(V90M_MOD_V34, V90M_MOD_V32BIS);
    test_mtu();
    test_memory();
    test_apart();
    setup(0);
    T_REPORT("test_multilink");
}
