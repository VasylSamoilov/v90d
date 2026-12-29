/* The far end of a link that runs MPPC (RFC 2118) and MPPE (RFC 3078) in one
 * packet, for test_ccp.c. Written from the two RFCs apart from ppp_mppc.c
 * and ppp_mppe.c; shared are only RC4 and the key derivation, which
 * test_crypto.c checks against RFC 3079's own examples.
 *
 * The receiver is stricter than the RFCs ask: it takes no copy from outside
 * what was written since the history was last at its front, no compressed
 * packet that a history it does not have is needed for, and no second start of
 * RC4 from a key that has been used, unless it asked for it or the packet
 * before was lost or sent uncompressed. After an uncompressed packet it wants the A
 * bit in the next one, compressed or not. */
#ifndef V90D_PPP_TEST_FAR_MPPX_H
#define V90D_PPP_TEST_FAR_MPPX_H
#include <string.h>
#include "ppp_crypto.h"

/* What a sender does about a packet that would grow. RFC 2118 section 3 has
 * the A bit on the next packet; the others are met as well. */
enum {
    FAR_NEXT,                   /* A on the next packet */
    FAR_SELF,                   /* A on the uncompressed packet itself */
    FAR_FRONT,                  /* no A, the next compressed packet has B */
    FAR_KEEP                    /* nothing: the history goes on without that packet */
};

typedef struct {
    uint8_t   start[16], key[16];
    size_t    kl;
    int       force, stateless;
    unsigned  count;            /* of the last packet */
    ppp_rc4_t rc4;
    int       flush;            /* send: start afresh with the next packet */
    int       lost;             /* receive: waiting for the A bit */
    int       asked;            /* receive: a Reset-Request was sent, so A may come with a
                                   key that has been used (RFC 3078 8.2) */
    int       used;             /* receive: octets have been decrypted with this key */
    int       clears;           /* receive: an uncompressed packet empties the history,
                                   as the sender must (RFC 2118 section 3) */
    int       mppc;             /* receive: MPPC runs inside MPPE */
    int       due;              /* receive: the last packet was uncompressed, so the
                                   next one must have the A bit */
    int       grow;             /* send: what follows a packet that would grow, FAR_* */
    int       no_b;             /* send: A without B, although the packet is at the front */
    int       bare;             /* send: MPPC alone, not encrypted */
    uint8_t   hist[8192];
    unsigned  hp;
    int       last[4096];       /* send: where three octets were last seen, -1 nowhere */
    /* receive: what was seen */
    unsigned  n_a, n_b, n_c, n_plain, n_flag;
} far_t;

static void far_key(far_t *d)
{
    ppp_mppe_change_key(d->start, d->key, d->kl, d->force);
    d->used = 0;
}

static void far_begin(far_t *d, const uint8_t *start, size_t kl, int force, int stateless)
{
    unsigned i;
    memset(d, 0, sizeof *d);
    memcpy(d->start, start, kl);
    d->kl = kl; d->force = force; d->stateless = stateless;
    ppp_mppe_initial_key(d->start, d->key, kl, force);
    ppp_rc4_init(&d->rc4, d->key, kl);
    d->count = 0xfff;
    d->flush = 1;
    for (i = 0; i < 4096; i++) d->last[i] = -1;
}

static unsigned far_bit(const uint8_t *in, size_t bits, size_t *at)
{
    size_t i = (*at)++;
    return i < bits ? in[i / 8] >> (7 - i % 8) & 1u : 2u;
}

/* RFC 2118 section 4, bit by bit; the length, or -1 */
static int far_unpack(far_t *d, const uint8_t *in, size_t n, uint8_t *out)
{
    size_t at = 0, bits = n * 8;
    unsigned from = d->hp;
    while (bits - at >= 8) {
        unsigned v = 0, i, off, len, b[4], w, base;
        for (i = 0; i < 4; i++) b[i] = in[(at + i) / 8] >> (7 - (at + i) % 8) & 1;
        if (!b[0] || !b[1]) {                       /* a literal */
            unsigned k = b[0] ? 7 : 8;
            at += b[0] ? 2 : 0;
            for (i = 0; i < k; i++) { unsigned x = far_bit(in, bits, &at); if (x > 1) return -1; v = v << 1 | x; }
            if (b[0]) v |= 0x80;
            if (d->hp >= 8192) return -1;
            d->hist[d->hp++] = (uint8_t)v;
            continue;
        }
        if (!b[2]) { at += 3; w = 13; base = 320; }
        else if (!b[3]) { at += 4; w = 8; base = 64; }
        else { at += 4; w = 6; base = 0; }
        for (i = 0; i < w; i++) { unsigned x = far_bit(in, bits, &at); if (x > 1) return -1; v = v << 1 | x; }
        off = v + base;
        for (w = 0;; w++) { unsigned x = far_bit(in, bits, &at); if (x > 1 || w > 11) return -1; if (!x) break; }
        len = 3;
        if (w) {
            for (v = 0, i = 0; i <= w; i++) { unsigned x = far_bit(in, bits, &at); if (x > 1) return -1; v = v << 1 | x; }
            len = (2u << w) + v;
        }
        if (!off || off > d->hp || d->hp + len > 8192) return -1;
        while (len--) { d->hist[d->hp] = d->hist[d->hp - off]; d->hp++; }
    }
    memcpy(out, d->hist + from, d->hp - from);
    return (int)(d->hp - from);
}

/* The packet in f[0..n): its length without the header, -1 when it cannot be
 * used and a Reset-Request is due, -2 when it breaks a rule. */
static int far_recv(far_t *d, const uint8_t *f, size_t n, uint8_t *out)
{
    static uint8_t t[1600];
    unsigned h = (unsigned)f[0] << 8 | f[1], c = h & 0xfff;
    int a = (h & 0x8000) != 0, r;

    if (n < 3 || !(h & 0x1000)) return -2;
    if (d->stateless) {
        if (!a) return -2;
        do { d->count = (d->count + 1) & 0xfff; far_key(d); } while (d->count != c);
        ppp_rc4_init(&d->rc4, d->key, d->kl);
    } else {
        if (c != ((d->count + 1) & 0xfff)) d->due = d->asked = 1;
        if (!a && (d->lost || c != ((d->count + 1) & 0xfff))) { d->lost = 1; return -1; }
        while (d->count != c) {
            d->count = (d->count + 1) & 0xfff;
            if ((d->count & 0xff) == 0xff) { far_key(d); ppp_rc4_init(&d->rc4, d->key, d->kl); }
        }
        if (a) {
            if (d->used && !d->asked && !d->due) return -2;
            d->asked = 0;
            ppp_rc4_init(&d->rc4, d->key, d->kl);
        }
        d->lost = 0;
        if ((c & 0xff) == 0xff) d->n_flag++;
    }
    d->used = 1;
    ppp_rc4(&d->rc4, f + 2, t, n - 2);
    if (d->due && !a) return -2;
    d->due = 0;
    if (a) { memset(d->hist, 0, sizeof d->hist); d->hp = 0; d->n_a++; }
    if (!(h & 0x2000)) {
        if (h & 0x4000) return -2;
        d->due = d->mppc;
        if (d->clears) { memset(d->hist, 0, sizeof d->hist); d->hp = 0; }
        d->n_plain++;
        memcpy(out, t, n - 2);
        return (int)n - 2;
    }
    d->n_c++;
    if (h & 0x4000) { d->hp = 0; d->n_b++; }
    r = far_unpack(d, t, n - 2, out);
    return r < 0 ? -2 : r;
}

typedef struct { uint8_t *p; size_t at; } farbits_t;
static void far_put(farbits_t *b, unsigned v, unsigned n)
{
    while (n--) {
        if (b->at % 8 == 0) b->p[b->at / 8] = 0;
        b->p[b->at / 8] |= (uint8_t)((v >> n & 1) << (7 - b->at % 8));
        b->at++;
    }
}

/* One packet out, its header first. One that would grow goes as it is, and
 * d->grow says what follows. pack 0: MPPE alone. */
static size_t far_send(far_t *d, const uint8_t *in, size_t n, uint8_t *f, int pack)
{
    static uint8_t t[4000], keep[8192];
    farbits_t b = { t, 0 };
    unsigned h = d->bare ? 0 : 0x1000, i, k, end, k0, was = d->hp;

    memcpy(keep, d->hist, sizeof keep);
    d->count = (d->count + 1) & 0xfff;
    if (d->stateless || (d->count & 0xff) == 0xff) { far_key(d); ppp_rc4_init(&d->rc4, d->key, d->kl); }
    if (d->stateless || d->flush) {
        ppp_rc4_init(&d->rc4, d->key, d->kl);
        h |= 0x8000; d->hp = 0; d->flush = 0;
    }
    if (pack) {
        if (!d->hp || d->hp + n > 8192) { d->hp = 0; if (!(d->no_b && (h & 0x8000))) h |= 0x4000; }
        k0 = d->hp; i = d->hp; end = i + (unsigned)n;
        memcpy(d->hist + i, in, n);
        while (i < end) {
            unsigned len = 0, off = 0, z = i + 2 < end ? (d->hist[i] * 33u ^ d->hist[i + 1] * 7u ^ d->hist[i + 2] * 257u) & 4095 : 4096;
            if (z < 4096) {
                int c = d->last[z];
                if (c >= 0 && (unsigned)c < i) {
                    while (i + len < end && d->hist[(unsigned)c + len] == d->hist[i + len]) len++;
                    off = i - (unsigned)c;
                }
                d->last[z] = (int)i;
            }
            if (len < 3) {
                if (d->hist[i] < 0x80) far_put(&b, d->hist[i], 8); else far_put(&b, 0x100u | (d->hist[i] & 0x7fu), 9);
                i++;
                continue;
            }
            if (off < 64) far_put(&b, 0x3c0u | off, 10);
            else if (off < 320) far_put(&b, 0xe00u | (off - 64), 12);
            else far_put(&b, 0xc000u | (off - 320), 16);
            for (k = 1; len >> (k + 1); k++) far_put(&b, 1, 1);
            far_put(&b, 0, 1);
            if (len > 3) far_put(&b, len - (1u << k), k);
            i += len;
        }
        if ((b.at + 7) / 8 < n) {
            d->hp = end;
            h |= 0x2000;
            in = t; n = (b.at + 7) / 8;
        } else {
            h &= ~0x4000u;
            if (d->grow == FAR_NEXT) d->flush = 1;
            else if (d->grow == FAR_FRONT) d->hp = 0;
            else if (d->grow == FAR_SELF) { ppp_rc4_init(&d->rc4, d->key, d->kl); h |= 0x8000; d->hp = 0; }
            else { d->hp = (h & 0x8000) ? k0 : was; memcpy(d->hist, keep, sizeof keep); }
        }
    }
    h |= d->count;
    f[0] = (uint8_t)(h >> 8); f[1] = (uint8_t)h;
    if (d->bare) memcpy(f + 2, in, n);
    else ppp_rc4(&d->rc4, in, f + 2, n);
    return n + 2;
}
#endif
