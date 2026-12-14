/* Fuzz target: Van Jacobson TCP/IP header compression (RFC 1144) both
 * ways, and the MSS clamp, on what comes from either side: the caller's
 * compressed and uncompressed TCP packets, and IP packets from the network
 * to be compressed towards the caller. The input: the slots (first octet,
 * 1 + its value modulo 16) and whether the slot number may be left out
 * (bit 4), then records of [kind][length, 2 octets big-endian][octets]:
 * kind % 5 == 0 compressed TCP (protocol 0x2d), 1 uncompressed TCP (0x2f),
 * 2 an IP packet to compress, 3 a frame lost, 4 an IP packet whose SYN's
 * MSS is clamped. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "ppp.h"
#include "ppp_vj.h"
#include "ppp_hdlc.h"

static ppp_vj_t V;
static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static uint8_t out[PPP_MAX_MRU], buf[PPP_MAX_MRU];
    if (n < 1) return 0;
    memset(&V, 0, sizeof V);
    ppp_vj_tx_init(&V, 1 + d[0] % 16, (d[0] >> 4) & 1);
    ppp_vj_rx_init(&V, 1 + d[0] % 16);
    d++; n--;
    while (n >= 3) {
        unsigned kind = d[0] % 5;
        size_t len = (size_t)d[1] << 8 | d[2], olen = 0, i;
        int r;
        d += 3; n -= 3;
        if (len > n) len = n;
        switch (kind) {
        case 0: case 1:
            r = ppp_vj_uncompress(&V, kind ? PPP_PROTO_VJUC : PPP_PROTO_VJC, d, len, out, sizeof out);
            if (r > (int)sizeof out) abort();
            for (i = 0; r > 0 && i < (size_t)r; i++) sink += out[i];
            break;
        case 2:
            if (len > sizeof buf) break;
            sink += ppp_vj_compress(&V, d, len, out, sizeof out, &olen);
            if (olen > sizeof out) abort();
            for (i = 0; i < olen; i++) sink += out[i];
            break;
        case 3:
            ppp_vj_rx_lost(&V);
            break;
        default:
            if (len > sizeof buf) break;
            memcpy(buf, d, len);
            sink += (unsigned)ppp_mss_clamp(buf, len, 536);
            break;
        }
        d += len; n -= len;
    }
    return 0;
}
