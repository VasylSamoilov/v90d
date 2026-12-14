/* Fuzz target: the MPPC decompressor (RFC 2118), packets in turn through
 * one history, as ppp_data.c drives it. The input: records of [flags][length, 2
 * octets big-endian][octets]: flags bit 0 the A bit (the history starts
 * afresh before the packet), bit 1 the B bit (at the front of it).
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "ppp_mppc.h"
#include "ppp_hdlc.h"

static ppp_mppc_dec_t D;
static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static uint8_t out[PPP_MAX_MRU + 8];
    ppp_mppc_dec_init(&D);
    while (n >= 3) {
        unsigned flags = d[0];
        size_t len = (size_t)d[1] << 8 | d[2];
        int r, i;
        d += 3; n -= 3;
        if (len > n) len = n;
        if (flags & 1) ppp_mppc_dec_flush(&D);
        r = ppp_mppc_decompress(&D, (flags & 2) != 0, d, len, out, sizeof out);
        if (r > (int)sizeof out) abort();
        for (i = 0; i < r; i++) sink += out[i];
        d += len; n -= len;
    }
    return 0;
}
