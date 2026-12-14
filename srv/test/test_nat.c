/* The nftables batches of nat.c, built on the host and never sent (sending
 * them takes a network namespace: test/ns_nat.c). The file is included
 * whole so that the builders, which are static, can be called. */
#include "../nat.c"     /* first: it sets _GNU_SOURCE for the headers */
#include <errno.h>
#include <string.h>
#include "test.h"

/* the batch in m is whole: every message's length is in range and aligned,
 * and they add up to m->n; returns how many there are, or -1 */
static int walk(const nlbuf *m)
{
    size_t off = 0; int k = 0;
    while (off < m->n) {
        const struct nlmsghdr *h = (const struct nlmsghdr *)(const void *)(m->b + off);
        if (m->n - off < sizeof *h || h->nlmsg_len < sizeof *h || h->nlmsg_len > m->n - off || h->nlmsg_len % 4) return -1;
        off += h->nlmsg_len; k++;
    }
    return off == m->n ? k : -1;
}

/* the plan with everything at once: both ports, every list at its longest */
static void widest(nat_plan *p)
{
    static nat_rewrite rw[NAT_REWRITE_MAX];
    static nat_open op[NAT_OPEN_MAX];
    int i;
    for (i = 0; i < NAT_REWRITE_MAX; i++) { rw[i].from = 0xCB007101u + (uint32_t)i; rw[i].to = 0xC6336407u; rw[i].port = 9500; rw[i].proto = 6; }
    for (i = 0; i < NAT_OPEN_MAX; i++) { op[i].proto = 17; op[i].lo = (uint16_t)(20000 + 2 * i); op[i].hi = (uint16_t)(20001 + 2 * i); }
    memset(p, 0, sizeof *p);
    p->peer[0] = 0x0A404002u; p->peer[1] = 0x0A404003u;
    p->masquerade = 1;
    p->archive[0] = p->archive[1] = 1;
    p->http_port = 8080; p->ftp_port = 2121; p->dns_port = 5353; p->pasv_lo = 30000; p->pasv_hi = 30009;
    p->console[0] = p->console[1] = 1;
    p->webtv[0] = p->webtv[1] = NAT_WEBTV_BOX;
    p->webtv_to = 0xC6336414u; p->webtv_dns = 0x0A404001u;
    p->rewrite = rw; p->n_rewrite = NAT_REWRITE_MAX;
    p->open = op; p->n_open = NAT_OPEN_MAX;
    strcpy(p->wan, "eth0"); strcpy(p->vpn, "tap0");
}

int main(void)
{
    nlbuf *m = nl_buf();
    nat_plan p;
    static const uint8_t pre96[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0 };

    /* the widest plan fits: begin, three table messages, the post-routing
     * chain, two masquerades, the tunnel's, the pre-routing chain, six
     * WebTV rules and four archive rules a port, 32 rewrites a port, 40
     * opened ranges, end */
    widest(&p);
    nft_plan_msgs(m, &p);
    CHECK_EQ_I(m->bad, 0);
    CHECK_EQ_I(walk(m), 1 + 3 + 1 + 2 + 1 + 1 + 2 * 6 + 2 * 4 + 2 * NAT_REWRITE_MAX + NAT_OPEN_MAX + 1);
    CHECK(m->n <= sizeof m->b);
    printf("  the widest NAT plan: %zu of %zu octets\n", m->n, sizeof m->b);

    /* the others are small and whole */
    nft_remove_msgs(m);
    CHECK_EQ_I(m->bad, 0); CHECK_EQ_I(walk(m), 3);
    nft_clat6_msgs(m, 1, pre96);
    CHECK_EQ_I(m->bad, 0); CHECK_EQ_I(walk(m), 7);
    nft_clat6_msgs(m, 0, pre96);
    CHECK_EQ_I(m->bad, 0); CHECK_EQ_I(walk(m), 4);

    /* a piece that does not fit is refused before anything is written: the
     * messages already there stay as they are, nothing goes past the end,
     * nothing more is taken after it, and the batch is never sent */
    {
        uint8_t first[64]; size_t n0, nf; int k = 0;
        nl_start(m, 100);
        table_msg(m, NFT_MSG_NEWTABLE, NLM_F_CREATE | NLM_F_ACK);
        nf = m->n; CHECK(nf <= sizeof first);
        memcpy(first, m->b, nf);
        while (!m->bad && k++ < 10000) dnat_msg(m, 0x0A404002u, "eth0", 0xCB007101u, 6, 1000, 2000, 0xC6336407u);
        CHECK_EQ_I(m->bad, 1);
        CHECK(m->n <= sizeof m->b);
        CHECK(memcmp(first, m->b, nf) == 0);
        n0 = m->n;
        attr_u32(m, NFTA_NAT_TYPE, NFT_NAT_DNAT);
        CHECK_EQ_I(m->n, n0);
        errno = 0;
        CHECK_EQ_I(transact(m, 101), -1);
        CHECK_EQ_I(errno, ENOBUFS);
    }
    /* the same at the very end of the buffer: an attribute whose header
     * fits and whose value does not */
    {
        uint8_t first[64]; size_t nf;
        nl_start(m, 200);
        table_msg(m, NFT_MSG_NEWTABLE, NLM_F_CREATE | NLM_F_ACK);
        nf = m->n; CHECK(nf <= sizeof first);
        memcpy(first, m->b, nf);
        m->n = sizeof m->b - 8;
        attr_str(m, NFTA_TABLE_NAME, "longer than four octets");
        CHECK_EQ_I(m->bad, 1);
        CHECK(m->n <= sizeof m->b);
        CHECK(memcmp(first, m->b, nf) == 0);
    }
    T_REPORT("nat");
}
