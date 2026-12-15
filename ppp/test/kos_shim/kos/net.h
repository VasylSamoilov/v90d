/* KOS shim (test only): netif_t laid out as libppp's ppp.c initialises it
 * (positionally), and the few network-stack calls libppp makes */
#ifndef KOS_SHIM_NET_H
#define KOS_SHIM_NET_H
#include <stdint.h>
#include <sys/queue.h>
#include <netinet/in.h>
#define NETIF_NOETH 0x00000004
typedef struct knetif {
    LIST_ENTRY(knetif) if_list;
    const char *name;
    const char *descr;
    int index;
    uint32_t dev_id;
    uint32_t flags;
    uint8_t mac_addr[6];
    uint8_t ip_addr[4];
    uint8_t netmask[4];
    uint8_t gateway[4];
    uint8_t broadcast[4];
    uint8_t dns[4];
    int mtu;
    struct in6_addr ip6_lladdr;
    struct in6_addr *ip6_addrs;
    int ip6_addr_count;
    struct in6_addr ip6_gateway;
    uint32_t mtu6;
    int hop_limit;
    int (*if_detect)(struct knetif *self);
    int (*if_init)(struct knetif *self);
    int (*if_shutdown)(struct knetif *self);
    int (*if_start)(struct knetif *self);
    int (*if_stop)(struct knetif *self);
    int (*if_tx)(struct knetif *self, const uint8_t *data, int len, int blocking);
    int (*if_tx_commit)(struct knetif *self);
    int (*if_rx_poll)(struct knetif *self);
    int (*if_set_flags)(struct knetif *self, uint32_t flags_and, uint32_t flags_or);
    int (*if_set_mc)(struct knetif *self, const uint8_t *list, int count);
} netif_t;
int net_reg_device(netif_t *device);
int net_unreg_device(netif_t *device);
void net_set_default(netif_t *n);
#endif
