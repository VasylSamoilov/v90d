/* Fuzz target: the IPv4/IPv6 translator (xlat.c) on packets from both
 * sides: records of [direction][length, 2 octets big-endian][packet]:
 * direction bit 0 a caller's IPv4 packet (else an IPv6 one from the
 * network), bit 1 a stand-in is asked for the packet's first 16 octets as
 * an IPv6 address. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "xlat.h"

static xlat_t X;
static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const uint8_t clat[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0x64 };
    static const uint8_t pref[16] = { 0, 0x64, 0xff, 0x9b };
    static uint8_t out[1600];
    uint32_t now = 100;
    xlat_init(&X, clat);
    xlat_set_pref64(&X, pref, 96);
    while (n >= 3) {
        unsigned dir = d[0];
        size_t len = (size_t)d[1] << 8 | d[2], on = 0, i;
        d += 3; n -= 3;
        if (len > n) len = n;
        if (dir & 2 && len >= 16) sink += xlat_pool_get(&X, d, now);
        if (dir & 1) sink += (unsigned)xlat_4to6(&X, d, len, out, sizeof out, &on, now);
        else sink += (unsigned)xlat_6to4(&X, d, len, out, sizeof out, &on, now);
        if (on > sizeof out) abort();
        for (i = 0; i < on; i++) sink += out[i];
        d += len; n -= len;
        now += 7;
    }
    return 0;
}
