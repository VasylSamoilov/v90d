/* Fuzz target: what a router on the LAN answers to UPnP (upnp.c): the
 * answer to the search (its LOCATION), the device description (the
 * service's control address and type) and an HTTP answer, then the request
 * built from what was read. The first octet says which the rest is.
 * Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "upnp.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static char req[2048];
    upnp_url u;
    upnp_ctl c;
    const char *t;
    if (n < 1) return 0;
    t = (const char *)d + 1;
    memset(&u, 0, sizeof u);
    memset(&c, 0, sizeof c);
    switch (d[0] % 3) {
    case 0:
        if (upnp_location(t, n - 1, &u) == 0) {
            sink += (unsigned)upnp_trust(0xc0a80102u, 0xc0a80101u, 1900, &u);
            strcpy(c.path, "/ctl/IPConn");
            strcpy(c.type, "urn:schemas-upnp-org:service:WANIPConnection:1");
            sink += (unsigned)upnp_request(req, sizeof req, &u, &c, 1, 6, 5000, 0xc0a80102u, "v90d");
        }
        break;
    case 1:
        if (upnp_control(t, n - 1, &c) == 0) {
            strcpy(u.host, "192.168.1.1"); u.port = 5000; strcpy(u.path, "/rootDesc.xml");
            sink += (unsigned)upnp_request(req, sizeof req, &u, &c, 0, 17, 65535, 0x0a000001u, "v90d");
        }
        break;
    default:
        sink += (unsigned)upnp_ok(t, n - 1);
        break;
    }
    return 0;
}
