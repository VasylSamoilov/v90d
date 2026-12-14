/* Fuzz target: a STUN Binding response from the network (stun.c), for our
 * transaction id 01 02 .. 0c. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "stun.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const uint8_t txid[STUN_TXID_LEN] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
    uint32_t addr = 0;
    uint16_t port = 0;
    if (stun_parse(d, n, txid, &addr, &port)) sink += addr + port;
    return 0;
}
