/* A call to the fax number ([fax] in config.h): libv90mfax answers it in
 * the modem's place, and its pages go to the store (faxstore.h).
 *
 * A page is confirmed to the sending machine only when all of it is in the
 * store. When the store has no room for one, the call is ended without
 * confirming that page; those before it stay.
 *
 * One faxcall_t for each port, for one call at a time. Its fax machine
 * works in blocks of FAXCALL_BLOCK samples, one block behind the line.
 * Portable C99, no allocation. */
#ifndef V90D_FAXCALL_H
#define V90D_FAXCALL_H
#include <stddef.h>
#include <stdint.h>
#include "faxstore.h"

#define FAXCALL_BLOCK 80
#define FAXCALL_MAX_S 3600      /* the longest call, seconds */

typedef struct {
    faxstore_t *store;
    v90mfax_t  *fax;            /* v90mfax_size() octets of the owner's */
    int         port;           /* from 1 */
    int         running;
    int         lost;           /* the store did not take a page */
    uint32_t    time;           /* UTC seconds of the answer, 0: not known */
    uint32_t    blocks;         /* of the call so far */
    fax_t      *f;              /* NULL until the first page begins */
    v90mfax_status st;          /* of the call, or of the last one */
    int         n;
    int16_t     rx[FAXCALL_BLOCK], tx[FAXCALL_BLOCK];
} faxcall_t;

/* memory: v90mfax_size() octets, aligned as malloc's */
void faxcall_init(faxcall_t *c, faxstore_t *store, void *memory, int port);
/* the call is answered. id: our number for the sending machine; max_rate:
 * the fastest rate offered, bit/s; tx_level: RMS, 16-bit units. 0, or -1:
 * the call cannot be had */
int  faxcall_begin(faxcall_t *c, const char *id, int max_rate, int tx_level, uint32_t time);
/* a sample each way, 16-bit linear; 0: the call is over */
int  faxcall_tick(faxcall_t *c, int16_t rx, int16_t *tx);
/* end the call: the sending machine is told, which takes a few seconds */
void faxcall_stop(faxcall_t *c);
/* the line is gone (nothing if the call is over already) */
void faxcall_gone(faxcall_t *c);
#endif
