/* KOS shim (test only) */
#ifndef KOS_SHIM_NET_IPV4_H
#define KOS_SHIM_NET_IPV4_H
#include <stddef.h>
#include <stdint.h>
#include <kos/net.h>
uint32_t net_ipv4_address(const uint8_t addr[4]);
int net_ipv4_input(netif_t *src, const uint8_t *pkt, size_t pktsize, const void *hdr);
#endif
