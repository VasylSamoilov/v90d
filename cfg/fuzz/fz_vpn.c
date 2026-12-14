/* Fuzz target: the OpenVPN profile check (vpn.c), the gate in front of a
 * program that runs as root: a profile posted from the Dreamcast page.
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include "vpn.h"

static volatile int sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    char msg[VPN_MSG_MAX], remote[80];
    if (n > VPN_PROFILE_MAX) return 0;
    sink += vpn_profile_check((const char *)d, n, msg, sizeof msg);
    sink += vpn_profile_remote((const char *)d, n, remote, sizeof remote);
    sink += vpn_profile_routes((const char *)d, n);
    return 0;
}
