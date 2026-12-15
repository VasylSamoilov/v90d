/* The seam between test/interop_kos.c (our server, the line, the clock)
 * and test/kos_glue.c (KallistiOS libppp, the Dreamcast's PPP stack, built
 * from its own sources against test/kos_shim). Plain C types only: the two
 * sides are compiled against different headers. Host only, never shipped. */
#ifndef V90D_KOS_GLUE_H
#define V90D_KOS_GLUE_H
#include <stddef.h>
#include <stdint.h>

/* KOS libppp's phases (its ppp/ppp.h) */
#define KOS_PHASE_DEAD          1
#define KOS_PHASE_ESTABLISH     2
#define KOS_PHASE_AUTHENTICATE  3
#define KOS_PHASE_NETWORK       4
#define KOS_PHASE_TERMINATE     5

/* provided by the harness */
uint64_t kos_harness_now(void);                        /* ms */
void kos_harness_step(void);                           /* one ms passes */
void kos_harness_tx(const uint8_t *b, size_t n);       /* the DC modem sends */
void kos_harness_log(const char *msg);                 /* libppp's DBG lines */

/* provided by the glue */
void kos_glue_rx_put(const uint8_t *b, size_t n);      /* reaches the DC modem */
int  kos_glue_phase(void);                             /* the latest phase */
int  kos_glue_running(void);                           /* ppp_main has begun */
/* ppp_init, the modem as the device, the login, then ppp_main: returns
 * when libppp's phase is Dead (or never, if the harness exits first) */
void kos_glue_run(const char *user, const char *pass);
#endif
