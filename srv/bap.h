/* The client of a multilink connection adds its second line by itself: it
 * asks first (BAP, RFC 2125; ppp.h, ppp_bap_request_t), and this says yes or
 * no for the other port and gives the number to dial.
 *
 * The client has called one port, and its other modem is on the other one. The
 * number for it is made from the one that the first modem dialled, by its last
 * digits: the same number, if the other port answers it with PPP too, else the
 * other port's own.
 *
 * After a yes the other port is kept from the server's own calls for
 * BAP_KEEP_MS, or until somebody picks up there. */
#ifndef V90D_BAP_H
#define V90D_BAP_H
#include "srv.h"
#include "wake.h"

#define BAP_KEEP_MS 60000u

/* after callback_init, with the same ports */
void bap_init(srv_t *const *ports, int n);
/* before callsvc_poll */
void bap_poll(uint32_t now_ms);
void bap_wait(wake_t *w);
/* lines for the daemon's log */
void bap_on_log(void (*fn)(int port, const char *text));

#endif
