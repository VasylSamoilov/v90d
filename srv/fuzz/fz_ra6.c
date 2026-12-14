/* Fuzz target: router advertisements as the LAN brings them (ra6.c,
 * ra6_parse): records of [length, 2 octets big-endian][the ICMPv6
 * message], heard a minute apart into one ra6_info, which is then let run
 * out. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "ra6.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    ra6_info in;
    uint32_t now = 1000;
    int i;
    memset(&in, 0, sizeof in);
    while (n >= 2) {
        size_t len = (size_t)d[0] << 8 | d[1];
        d += 2; n -= 2;
        if (len > n) len = n;
        sink += (unsigned)ra6_parse(d, len, now, &in);
        if (in.n_dns < 0 || in.n_dns > RA6_DNS_MAX) abort();
        d += len; n -= len;
        now += 60;
    }
    for (i = 0; i < in.n_dns; i++) sink += in.dns[i][15];
    ra6_expire(&in, now + 100000);
    return 0;
}
