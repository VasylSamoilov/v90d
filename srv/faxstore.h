/* The received faxes, in memory only: they are gone when the box restarts.
 *
 * One block of memory of the owner's, divided into pieces of FAX_PIECE
 * octets. A page is a chain of pieces with its coded octets (T.4, T.6) as
 * they came, the first bit on the line in an octet's lowest bit.
 *
 * A fax that was fetched (downloaded or posted) gives its memory up when
 * new pages need it, the oldest first. One that was not is never dropped:
 * fax_write then says -1, and the caller of the store must not let the page
 * be confirmed to the machine that sends it. Only its owner deletes such a
 * fax (faxsvc.h: when it is older than the settings allow).
 *
 * With error correction nobody counts a page's rows, and a TIFF file has to
 * name them. fax_count_step does, with libv90mfax's decoder, a little
 * at a time.
 *
 * Portable C99, no allocation, no clock of its own: the owner counts now_s. */
#ifndef V90D_FAXSTORE_H
#define V90D_FAXSTORE_H
#include <stddef.h>
#include <stdint.h>
#include "v90mfax.h"

#define FAX_PIECE       4096u
#define FAX_LIMIT_MAX   (6u * 1024u * 1024u)    /* for the pages of all faxes */
#define FAX_SPARE       (256u * 1024u)          /* behind the limit, for the pages that have begun */
#define FAX_STORE_MAX   (FAX_LIMIT_MAX + FAX_SPARE)
#define FAX_STORE_MIN   (1536u * 1024u)         /* about the largest page (FAX_PAGE_MAX) */
#define FAX_PIECES      (FAX_STORE_MAX / FAX_PIECE)
#define FAX_FAXES       32                      /* kept at a time */
#define FAX_PAGES       256                     /* pages of all of them */
#define FAX_CALL_PAGES  100                     /* of one fax */
#define FAX_PAGE_MAX    (1536u * 1024u)         /* octets of one page */
#define FAX_ROOM        (128u * 1024u)          /* a call is taken with at least this much */
#define FAX_NONE        0xFFFFu

/* How a page came (faxlog.h fills it in) */
typedef struct {
    uint32_t ms;                /* of the page's signals */
    uint16_t rate;              /* the last one's, bit/s */
    uint16_t level;             /* RMS, 16-bit units; 0 not known */
    int16_t  snr10;             /* 0.1 dB, -1 not known */
    uint16_t frames;            /* asked for again, with error correction */
    uint8_t  mod;               /* V90MFAX_V*, the last signal's */
    uint8_t  answer;            /* our answer to it, T.30's code; 0 none was sent */
    uint8_t  again;             /* times the page was sent before; FAX_AGAIN_MAYBE */
    uint8_t  blocks, pprs, ctcs, eors;
    uint8_t  no_end;            /* its signal was over before its end mark (RTC) was whole: rows may be missing */
} fax_how_t;
#define FAX_AGAIN_MAYBE 0x80u   /* this may be the page before once more */

enum { FAX_PAGE_FREE = 0, FAX_PAGE_OPEN, FAX_PAGE_GOOD, FAX_PAGE_REFUSED /* not confirmed to the sender */ };
typedef struct {
    uint32_t octets;
    int32_t  rows, bad;         /* rows -1: not counted yet; bad: rows that did not decode */
    uint16_t next;              /* the same fax's next page */
    uint16_t first, last;       /* pieces */
    uint16_t width, xres, yres; /* pixels; pixels a metre */
    uint8_t  coding;            /* V90MFAX_MH, _MR, _MMR */
    uint8_t  state;             /* FAX_PAGE_* */
    fax_how_t how;
} fax_page_t;

/* What was heard and said in a call (faxlog.h). All of the sending machine's
 * octets are as they came: any value */
#define FAX_SPEEDS  8
#define FAX_EVENTS  64          /* the first FAX_EV_HEAD and the last ones of a call */
#define FAX_EV_HEAD 40
#define FAX_FIF     16
typedef struct { uint8_t n, s[20]; } fax_ident_t;       /* a number, its first digit first */
typedef struct { uint8_t n, s[FAX_FIF]; } fax_fif_t;    /* an information field; n is its length, s its beginning */
typedef struct {
    uint32_t ms;
    uint8_t  what;              /* V90MFAX_EV_*, with 0x80 ours */
    uint8_t  fcf;
    uint16_t value;             /* of a tone Hz, a DCS or page bit/s (0: not trained on), a TCF ms, a PPR frames,
                                   a PPS the command in it */
} fax_event_t;
enum { FAX_WHY_SENDER = 0, FAX_WHY_TRAINING, FAX_WHY_ERRORS };
typedef struct { uint32_t ms; uint16_t rate; uint8_t mod, why; } fax_speed_t;
typedef struct {
    fax_ident_t tsi, sub, sid;
    fax_fif_t   nss, dis, dcs, dtc;     /* dis: ours; dcs: the last one */
    fax_speed_t speed[FAX_SPEEDS];      /* the last one takes the last place when there were more */
    uint16_t    n_speeds;
    uint16_t    trains, failed, retrains;       /* retrains: after the first page signal */
    uint16_t    repeats, crps, late, damaged;
    int16_t     min_snr10;      /* over the page signals, -1 not known */
    uint16_t    min_level;      /* the same, RMS in 16-bit units, 0 not known */
    uint8_t     phase;          /* the last V90MFAX_PH_* */
    uint8_t     signals;        /* page signals came, 1 at most */
    uint8_t     waiting;        /* CFR was the last thing said */
    uint8_t     open;           /* a page signal came, and no command after it yet */
    uint8_t     heard;          /* any frame of the sender's */
    uint8_t     dcn;            /* it ended the call with DCN */
    uint8_t     cut;            /* the line was hung up before the end */
    uint32_t    n_events;       /* in all */
    fax_event_t ev[FAX_EVENTS];
} fax_rec_t;

enum { FAX_FREE = 0, FAX_RECEIVING, FAX_KEPT };
#define FAX_VIEWED  1u
#define FAX_FETCHED 2u          /* downloaded or posted: may be dropped for room */
#define FAX_POSTED  4u
#define FAX_FAILED  16u         /* could not be posted (faxpost.h) */
#define FAX_CUT     8u          /* the store had no room for the page after the last one */
#define FAX_OVER    32u         /* that page was one more than a fax may have */
#define FAX_NO_END  64u         /* a page came without its end mark */
typedef struct {
    uint32_t id;                /* from 1, never used twice */
    uint32_t time;              /* UTC seconds, 0: the clock was not set */
    uint32_t ended;             /* the store's now_s at the end of the call */
    uint32_t read;              /* now_s when its octets were last asked for by the web server, 0: never */
    uint16_t seconds;           /* the call's length */
    uint16_t bitrate;
    uint16_t first, last;       /* pages */
    uint8_t  n_pages;
    uint8_t  state;             /* FAX_FREE, ... */
    uint8_t  flags;             /* FAX_VIEWED, ... */
    uint8_t  port;              /* from 1 */
    uint8_t  ecm;
    uint8_t  end;               /* v90mfax_end */
    uint8_t  good;              /* pages confirmed */
    char     from[21];          /* the sender's number as it gave it, "" none */
    fax_rec_t rec;
} fax_t;

typedef struct {
    uint8_t *mem;               /* NULL: the store is off */
    uint32_t pieces, free;      /* of mem */
    uint32_t spare;             /* pieces of them that no new page may count on */
    uint32_t last_id;
    uint32_t busy;              /* the id of a fax that must stay, being posted; 0 none */
    uint32_t now_s;             /* seconds, the owner's count, never set back; not the time of day */
    uint32_t seq;               /* changes with every change of what the list shows */
    fax_t      fax[FAX_FAXES];
    fax_page_t page[FAX_PAGES];
    uint16_t   next[FAX_PIECES];        /* chains of pieces, the free ones from free_first */
    uint16_t   free_first;
    /* the counting of rows */
    v90mfax_dec_t *dec;         /* v90mfax_dec_size() octets; NULL: nothing is counted */
    uint16_t   c_page;          /* the page under way, FAX_NONE */
    uint16_t   c_piece;
    uint32_t   c_pos;
    int32_t    c_rows;          /* in this step */
} faxstore_t;

/* size octets at mem, FAX_STORE_MAX at most. dec: the row counter's memory */
void    fax_init(faxstore_t *s, uint8_t *mem, size_t size, v90mfax_dec_t *dec);
/* the last octets of mem are for pages that have begun: with only those free
 * no call is taken and no page begins. fax_init leaves none */
void    fax_spare(faxstore_t *s, size_t octets);
/* the limit for the pages when kib are available: half of them, or a quarter
 * when a full-call recording has the other quarter (shared); FAX_LIMIT_MAX at
 * most. 0: less than FAX_STORE_MIN and 8 MiB are available. FAX_SPARE is not
 * in it */
size_t  fax_budget(unsigned long available_kib, int shared);
/* octets that a new fax can have: free without the spare ones, and those of
 * fetched faxes; 0 when there is no place for one more fax (FAX_FAXES) or page
 * (FAX_PAGES) */
uint32_t fax_room(const faxstore_t *s);
/* octets in use; how many faxes nobody has fetched */
uint32_t fax_used(const faxstore_t *s);
int     fax_unfetched(const faxstore_t *s);

/* A call. All of these: 0, or NULL / -1 when the store has no room */
fax_t  *fax_begin(faxstore_t *s, int port, uint32_t time);
int     fax_page_begin(faxstore_t *s, fax_t *f, const v90mfax_page *p);
int     fax_write(faxstore_t *s, fax_t *f, const uint8_t *b, size_t n);
/* rows -1: not known, counted here */
void    fax_page_end(faxstore_t *s, fax_t *f, int good, long rows, long bad);
/* the page under way, or the last one, is not kept */
void    fax_page_drop(faxstore_t *s, fax_t *f);
/* the call is over; a fax without a page is not kept */
void    fax_end(faxstore_t *s, fax_t *f, uint32_t seconds, v90mfax_end why);

/* The list. n 0: the newest; NULL: there are no more */
const fax_t *fax_nth(const faxstore_t *s, int n);
fax_t  *fax_by_id(faxstore_t *s, uint32_t id);
/* page n of a fax, from 1; NULL: not there */
const fax_page_t *fax_page(const faxstore_t *s, const fax_t *f, int n);
int fax_no_end(const faxstore_t *s, const fax_t *f);     /* pages without their end mark */
fax_page_t *fax_last_page(faxstore_t *s, const fax_t *f);
int     fax_delete(faxstore_t *s, uint32_t id);         /* -1: not there, or still coming */
void    fax_flag(faxstore_t *s, uint32_t id, unsigned flags);
/* octets of a page from `from` on, at most cap; how many */
size_t  fax_read(const faxstore_t *s, const fax_page_t *p, uint32_t from, uint8_t *out, size_t cap);

/* a step of the row counting, for once in a 10 ms block, while a page is to be counted */
void    fax_count_step(faxstore_t *s);
int     fax_counting(const faxstore_t *s);
/* The fax as one TIFF file with its coded octets unchanged: its length, 0
 * while rows are being counted or the fax is still coming; and its octets from
 * `from` on */
size_t  fax_tiff_size(const faxstore_t *s, const fax_t *f);
size_t  fax_tiff_read(const faxstore_t *s, const fax_t *f, size_t from, uint8_t *out, size_t cap);
#endif
