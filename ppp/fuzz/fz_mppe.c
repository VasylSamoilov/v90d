/* Fuzz target: MPPE decryption (RFC 3078) as ppp_data.c drives it: received
 * packets (the two-octet header and the ciphertext) in turn, stateless or
 * stateful, with lost frames between them. The input: the first octet
 * says the key (bit 0: 128-bit, else 40-bit) and the direction's state
 * (bit 1: stateful), then records of [kind][length, 2 octets big-endian]
 * [octets]: kind % 4 == 3 a frame lost (ppp_mppe_rx_lost), else a packet.
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "ppp_crypto.h"
#include "ppp_mppe.h"
#include "ppp_hdlc.h"

static ppp_mppe_t M;
static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const uint8_t ks[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t kr[16] = { 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116 };
    static uint8_t out[PPP_MAX_MRU + 8];
    if (n < 1) return 0;
    ppp_mppe_begin(&M, ks, kr, (d[0] & 1) ? 16 : 8, (d[0] & 1) ? PPP_MPPE_FORCE_NONE : PPP_MPPE_FORCE_40);
    if (d[0] & 2) ppp_mppe_stateful(&M, 0, 1);
    d++; n--;
    while (n >= 3) {
        unsigned kind = d[0] % 4;
        size_t len = (size_t)d[1] << 8 | d[2];
        int r, i;
        d += 3; n -= 3;
        if (len > n) len = n;
        if (kind == 3) {
            ppp_mppe_rx_lost(&M);
        } else {
            r = ppp_mppe_decrypt(&M, d, len, out, sizeof out);
            if (r > (int)sizeof out) abort();
            for (i = 0; i < r; i++) sink += out[i];
            sink += ppp_mppe_rx_late(&M) + (unsigned)ppp_mppe_rx_out_of_step(&M);
        }
        d += len; n -= len;
    }
    return 0;
}
