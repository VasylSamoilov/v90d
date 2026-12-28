/* What went on in a fax call: collected from the fax library's events into
 * the call's record (fax_rec_t, faxstore.h), and shown as text.
 *
 * Every octet of the sending machine's is kept as it came and may be
 * anything: in the text a character that is not printable ASCII is <0xNN>.
 * Portable C99, no allocation, all of a bounded size. */
#ifndef V90D_FAXLOG_H
#define V90D_FAXLOG_H
#include <stddef.h>
#include <stdint.h>
#include "faxstore.h"

/* collects; how is of the page under way */
typedef struct {
    fax_how_t how;
    uint32_t  from;             /* when its signal began */
    int       on;               /* it is there */
    int       why;              /* FAX_WHY_* of the next change of rate */
    int       pps;              /* a block is over, and not confirmed yet */
} faxlog_t;
/* since the daemon started */
typedef struct {
    uint32_t calls, faxes, pages;       /* faxes: calls that left a page; pages: confirmed */
    uint32_t no_end;                    /* in order, but with a page without its end mark */
    uint32_t full, over;                /* calls ended for want of memory; for too many pages */
    uint32_t end[V90MFAX_PAGE_LOST + 1];        /* the other calls, by v90mfax_end */
    fax_t    none;                      /* the last call that left no page; state FAX_FREE: there was none */
} fax_totals_t;

void faxlog_begin(faxlog_t *l, fax_rec_t *r);
void faxlog_event(faxlog_t *l, fax_rec_t *r, const v90mfax_event *e);
/* the call ended ms after it began, perhaps within a page's signal */
void faxlog_cut(faxlog_t *l, uint32_t ms);
/* the page is over: how it came goes to *how, and the next one begins */
void faxlog_page(faxlog_t *l, fax_how_t *how);
int  faxlog_is_answer(int fcf);         /* the code of an answer to a page */
/* a call is over; kept: it left a fax */
void faxlog_count(fax_totals_t *t, const fax_t *f, int kept);

const char *faxlog_mod(int mod);        /* V90MFAX_V27TER: "V.27ter" */
const fax_speed_t *faxlog_speed(const fax_rec_t *r);    /* the last one tried, or NULL */
int  faxlog_dbm0(int level);            /* RMS in 16-bit units as whole dBm0, -70 at least */
const char *faxlog_result(const fax_t *f);              /* "Complete" */
const char *faxlog_end(int end);        /* the same for a v90mfax_end */
/* The log of one call, as /calls/log has a modem's: its length, or -1 when cap
 * is under 8 KB. Pages that do not fit are counted */
int  faxlog_text(const faxstore_t *s, const fax_t *f, char *buf, size_t cap);
/* one line for the system log; n 0 or 1. "" when there is nothing to say */
void faxlog_line(const fax_t *f, int n, char *buf, size_t cap);
#endif
