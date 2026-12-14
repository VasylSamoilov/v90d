/* Fuzz target: the game consoles' tunnel (saturn.c): the match server's
 * JSON answer, the other box's datagrams and the dialled digits. The first
 * octet says which: 0 the JSON, 1 records of [length, 2 octets][datagram]
 * from the other side through one receive state, 2 the digits.
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "saturn.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static uint8_t out[600];
    uint32_t addr = 0;
    uint16_t port = 0;
    if (n < 1) return 0;
    switch (d[0] % 3) {
    case 0:
        if (saturn_match_parse((const char *)d + 1, n - 1, "matched", &addr, &port)) sink += addr + port;
        break;
    case 1: {
        saturn_rx r;
        saturn_rx_init(&r);
        d++; n--;
        while (n >= 2) {
            size_t len = (size_t)d[0] << 8 | d[1], k, i;
            d += 2; n -= 2;
            if (len > n) len = n;
            if (!saturn_control(d, len)) {
                k = saturn_unpack(&r, d, len, out, sizeof out);
                if (k > sizeof out) abort();
                for (i = 0; i < k; i++) sink += out[i];
            }
            d += len; n -= len;
        }
        break;
    }
    default: {
        char dial[40], game[3];
        size_t len = n - 1 < sizeof dial - 1 ? n - 1 : sizeof dial - 1;
        memcpy(dial, d + 1, len);
        dial[len] = 0;
        sink += (unsigned)saturn_number(dial, &addr, game);
        break;
    }
    }
    return 0;
}
