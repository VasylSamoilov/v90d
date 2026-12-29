/* A receiver for stateful MPPE (RFC 3078) with MPPC (RFC 2118) inside, for
 * test_ccp.c, that keeps in step in a simpler way than the RFCs ask and
 * than far_mppx.h does:
 * - it changes the key once when one or more changes are due, not once for
 *   each, so it is out of step for good if it misses two in a row;
 * - it asks for a reset for every packet it cannot place, without a pause;
 * - an uncompressed packet leaves its history as it is;
 * - the strict one refuses a packet that ends on the last octet of the history. */
#ifndef V90D_PPP_TEST_FAR_STEP_H
#define V90D_PPP_TEST_FAR_STEP_H
#include <string.h>
#include "far_mppx.h"

#define STEP_ASKS  (-1)          /* dropped, and a Reset-Request sent */
#define STEP_DROPS (-2)          /* dropped */

typedef struct {
    int       strict;               /* the strict one */
    uint8_t   start[16], key[16];
    ppp_rc4_t rc4;
    unsigned  next;             /* the count it waits for */
    unsigned  block;            /* the block of 256 counts its key belongs to */
    far_t     h;                /* only the history is used */
    unsigned  keys, front;      /* key changes made, packets with the B bit */
} far_step_t;

static void step_begin(far_step_t *w, const uint8_t start[16], int strict)
{
    memset(w, 0, sizeof *w);
    w->strict = strict;
    memcpy(w->start, start, 16);
    ppp_mppe_initial_key(w->start, w->key, 16, PPP_MPPE_FORCE_NONE);
    ppp_rc4_init(&w->rc4, w->key, 16);
}

/* The packet f[0..n), its header first: the octets given out, or STEP_* */
static int step_recv(far_step_t *w, const uint8_t *f, size_t n, uint8_t *out)
{
    static uint8_t t[1700];
    unsigned h = (unsigned)f[0] << 8 | f[1], c = h & 0xfff;
    int r;

    if (h & 0x8000) {
        ppp_rc4_init(&w->rc4, w->key, 16);
        memset(w->h.hist, 0, sizeof w->h.hist);
        w->h.hp = 0;
        w->next = c;
    } else if (c != w->next) {
        int behind = ((w->next - c) & 0xfff) < 0x800;
        return behind && !w->strict ? STEP_DROPS : STEP_ASKS;
    }
    /* the packet with a count ending in 0xFF is the first of the new key */
    w->next = (c + 1) & 0xfff;
    if (((c + 1) >> 8 & 15) != w->block) {
        w->block = (c + 1) >> 8 & 15;
        ppp_mppe_change_key(w->start, w->key, 16, PPP_MPPE_FORCE_NONE);
        ppp_rc4_init(&w->rc4, w->key, 16);
        w->keys++;
    }
    ppp_rc4(&w->rc4, f + 2, t, n - 2);
    if (!(h & 0x2000)) {
        memcpy(out, t, n - 2);
        return (int)n - 2;
    }
    if (h & 0x4000) { w->h.hp = 0; w->front++; }
    r = far_unpack(&w->h, t, n - 2, out);
    if (r < 0 || (w->strict && w->h.hp == 8192)) return STEP_ASKS;
    return r;
}
#endif
