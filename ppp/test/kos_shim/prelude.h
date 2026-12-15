/* Force-included ahead of every KallistiOS libppp source the KOS interop
 * test builds (test/interop_kos.c; host only, never shipped). KOS's public
 * names are moved out of the way of ours: both libraries have a ppp_init. */
#ifndef KOS_SHIM_PRELUDE_H
#define KOS_SHIM_PRELUDE_H
#define ppp_init                    kos_ppp_init
#define ppp_shutdown                kos_ppp_shutdown
#define ppp_send                    kos_ppp_send
#define ppp_main                    kos_ppp_main
#define ppp_connect                 kos_ppp_connect
#define ppp_add_protocol            kos_ppp_add_protocol
#define ppp_del_protocol            kos_ppp_del_protocol
#define ppp_set_device              kos_ppp_set_device
#define ppp_set_login               kos_ppp_set_login
#define ppp_get_flags               kos_ppp_get_flags
#define ppp_get_peer_flags          kos_ppp_get_peer_flags
#define ppp_set_flags               kos_ppp_set_flags
#define ppp_lcp_send_proto_reject   kos_ppp_lcp_send_proto_reject
#define ppp_scif_init               kos_ppp_scif_init
#define ppp_modem_init              kos_ppp_modem_init
#define _ppp_enter_phase            kos__ppp_enter_phase
#define _ppp_lcp_init               kos__ppp_lcp_init
#define _ppp_pap_init               kos__ppp_pap_init
#define _ppp_ipcp_init              kos__ppp_ipcp_init
#define __packed                    __attribute__((packed))
#define __fallthrough               __attribute__((fallthrough))
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include <arpa/inet.h>
#endif
