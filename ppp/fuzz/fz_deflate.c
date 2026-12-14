/* Fuzz target: the PPP Deflate decompressor (RFC 1979), as ppp_data.c drives
 * it: packets in turn through one history. The input: the window (first
 * octet: 8 + its value modulo 8 bits), then records of [kind][length, 2
 * octets big-endian][octets]: kind % 3 == 0 a compressed packet (without the
 * sequence number), 1 a packet that went uncompressed into the history
 * (ppp_deflate_dec_add), 2 a Reset-Ack (the history forgotten).
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "ppp_deflate.h"
#include "ppp_hdlc.h"

static ppp_deflate_dec_t D;
static uint8_t win[PPP_DEFLATE_WSIZE];
static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static uint8_t out[PPP_MAX_MRU + 8];
    if (n < 1) return 0;
    ppp_deflate_dec_init(&D, win, 8 + d[0] % 8);
    d++; n--;
    while (n >= 3) {
        unsigned kind = d[0] % 3;
        size_t len = (size_t)d[1] << 8 | d[2];
        int r, i;
        d += 3; n -= 3;
        if (len > n) len = n;
        switch (kind) {
        case 0:
            r = ppp_deflate_decompress(&D, d, len, out, sizeof out);
            if (r > (int)sizeof out) abort();
            for (i = 0; i < r; i++) sink += out[i];
            break;
        case 1:
            ppp_deflate_dec_add(&D, d, len > 2 ? 2 : len, d + (len > 2 ? 2 : len), len > 2 ? len - 2 : 0);
            break;
        default:
            ppp_deflate_dec_reset(&D);
            break;
        }
        d += len; n -= len;
    }
    return 0;
}
