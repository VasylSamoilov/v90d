/* Fuzz target: the DNS relay's message handling (dnsrelay.c): a caller's
 * question and a name server's answer are the same octets here. Each
 * input is one message, taken as both. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "dnsrelay.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    uint8_t out[600], rd[512];
    uint32_t ttl = 0;
    size_t k, i;
    sink += (unsigned)dnsrelay_qtype(d, n);
    k = dnsrelay_none(d, n, out, sizeof out);
    for (i = 0; i < k; i++) sink += out[i];
    k = dnsrelay_answer_a(d, n, 0xc6120001u, 60, out, sizeof out);
    for (i = 0; i < k; i++) sink += out[i];
    k = dnsrelay_first(d, n, DNS_T_A, rd, sizeof rd, &ttl);
    for (i = 0; i < k; i++) sink += rd[i];
    k = dnsrelay_first(d, n, DNS_T_AAAA, rd, 16, &ttl);
    for (i = 0; i < k; i++) sink += rd[i];
    sink += ttl;
    return 0;
}
