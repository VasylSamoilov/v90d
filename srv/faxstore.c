/* The received faxes (faxstore.h). Ours; written for this project. */
#include <string.h>
#include "faxstore.h"

#define COUNT_OCTETS 256u       /* decoded in a step at most, */
#define COUNT_ROWS   64         /* and no more after this many rows: one octet of MMR can hold 8 */
#define COUNT_PIECE  16u

size_t fax_budget(unsigned long available_kib, int shared)
{
    unsigned long kib = available_kib / (shared ? 4 : 2);
    if (available_kib < 8192 + FAX_STORE_MIN / 1024) return 0;
    if (kib > FAX_LIMIT_MAX / 1024) kib = FAX_LIMIT_MAX / 1024;
    return (size_t)(kib / 4 * 4) * 1024;
}

void fax_init(faxstore_t *s, uint8_t *mem, size_t size, v90mfax_dec_t *dec)
{
    uint32_t i, id = s->last_id;
    memset(s, 0, sizeof *s);
    s->last_id = id;
    s->mem = mem; s->dec = dec;
    s->pieces = s->free = mem ? (uint32_t)(size / FAX_PIECE) : 0;
    if (s->pieces > FAX_PIECES) s->pieces = s->free = FAX_PIECES;
    for (i = 0; i < s->pieces; i++) s->next[i] = (uint16_t)(i + 1 < s->pieces ? i + 1 : FAX_NONE);
    s->free_first = s->pieces ? 0 : FAX_NONE;
    s->c_page = FAX_NONE;
}

void fax_spare(faxstore_t *s, size_t octets) { s->spare = (uint32_t)(octets / FAX_PIECE); }

static int droppable(const faxstore_t *s, const fax_t *f)
{
    return f->state == FAX_KEPT && (f->flags & FAX_FETCHED) && f->id != s->busy;
}

static uint32_t pieces_of(const faxstore_t *s, const fax_t *f)
{
    uint32_t n = 0; uint16_t p;
    for (p = f->first; p != FAX_NONE; p = s->page[p].next) n += (s->page[p].octets + FAX_PIECE - 1) / FAX_PIECE;
    return n;
}

uint32_t fax_room(const faxstore_t *s)
{
    uint32_t n = s->free; int i, faxes = 0, pages = 0;
    for (i = 0; i < FAX_FAXES; i++) {
        if (droppable(s, &s->fax[i])) { n += pieces_of(s, &s->fax[i]); pages += s->fax[i].n_pages; faxes++; }
        else faxes += s->fax[i].state == FAX_FREE;
    }
    for (i = 0; i < FAX_PAGES; i++) pages += s->page[i].state == FAX_PAGE_FREE;
    return faxes && pages && n > s->spare ? (n - s->spare) * FAX_PIECE : 0;
}

uint32_t fax_used(const faxstore_t *s) { return (s->pieces - s->free) * FAX_PIECE; }

int fax_unfetched(const faxstore_t *s)
{
    int i, n = 0;
    for (i = 0; i < FAX_FAXES; i++) n += s->fax[i].state != FAX_FREE && !(s->fax[i].flags & FAX_FETCHED);
    return n;
}

static void page_free(faxstore_t *s, uint16_t k)
{
    fax_page_t *p = &s->page[k];
    if (p->first != FAX_NONE) {
        s->next[p->last] = s->free_first;
        s->free_first = p->first;
        s->free += (p->octets + FAX_PIECE - 1) / FAX_PIECE;
    }
    if (s->c_page == k) s->c_page = FAX_NONE;
    memset(p, 0, sizeof *p);
}

static void drop(faxstore_t *s, fax_t *f)
{
    uint16_t p, n;
    for (p = f->first; p != FAX_NONE; p = n) { n = s->page[p].next; page_free(s, p); }
    memset(f, 0, sizeof *f);
    s->seq++;
}

/* the oldest fax that was fetched makes room; 0: there is none */
static int drop_oldest(faxstore_t *s)
{
    fax_t *old = NULL; int i;
    for (i = 0; i < FAX_FAXES; i++) if (droppable(s, &s->fax[i]) && (!old || s->fax[i].id < old->id)) old = &s->fax[i];
    if (!old) return 0;
    drop(s, old);
    return 1;
}

fax_t *fax_begin(faxstore_t *s, int port, uint32_t time)
{
    int i;
    if (!s->mem) return NULL;
    do {
        for (i = 0; i < FAX_FAXES; i++) {
            fax_t *f = &s->fax[i];
            if (f->state != FAX_FREE) continue;
            f->state = FAX_RECEIVING;
            f->id = ++s->last_id;
            f->port = (uint8_t)port;
            f->time = time;
            f->first = f->last = FAX_NONE;
            s->seq++;
            return f;
        }
    } while (drop_oldest(s));
    return NULL;
}

int fax_page_begin(faxstore_t *s, fax_t *f, const v90mfax_page *p)
{
    uint16_t k;
    if (f->n_pages >= FAX_CALL_PAGES || p->coding < V90MFAX_MH || p->coding > V90MFAX_MMR) return -1;
    while (s->free <= s->spare) if (!drop_oldest(s)) return -1;
    do {
        for (k = 0; k < FAX_PAGES; k++) {
            fax_page_t *q = &s->page[k];
            if (q->state != FAX_PAGE_FREE) continue;
            q->state = FAX_PAGE_OPEN;
            q->rows = -1;
            q->how.snr10 = -1;
            q->first = q->last = q->next = FAX_NONE;
            q->width = (uint16_t)p->width; q->xres = (uint16_t)p->xres; q->yres = (uint16_t)p->yres;
            q->coding = (uint8_t)p->coding;
            if (f->last == FAX_NONE) f->first = k; else s->page[f->last].next = k;
            f->last = k;
            f->n_pages++;
            s->seq++;
            return 0;
        }
    } while (drop_oldest(s));
    return -1;
}

int fax_write(faxstore_t *s, fax_t *f, const uint8_t *b, size_t n)
{
    fax_page_t *p = f->last == FAX_NONE ? NULL : &s->page[f->last];
    if (!p || p->state != FAX_PAGE_OPEN || n > FAX_PAGE_MAX - p->octets) return -1;
    while (n) {
        uint32_t at = p->octets % FAX_PIECE, k = FAX_PIECE - at;
        if (!at) {
            uint16_t q;
            while (s->free_first == FAX_NONE) if (!drop_oldest(s)) return -1;
            q = s->free_first;
            s->free_first = s->next[q];
            s->next[q] = FAX_NONE;
            s->free--;
            if (p->last == FAX_NONE) p->first = q; else s->next[p->last] = q;
            p->last = q;
        }
        if (k > n) k = (uint32_t)n;
        memcpy(s->mem + (size_t)p->last * FAX_PIECE + at, b, k);
        p->octets += k; b += k; n -= k;
    }
    return 0;
}

void fax_page_end(faxstore_t *s, fax_t *f, int good, long rows, long bad)
{
    fax_page_t *p = f->last == FAX_NONE ? NULL : &s->page[f->last];
    if (!p || p->state != FAX_PAGE_OPEN) return;
    p->state = good ? FAX_PAGE_GOOD : FAX_PAGE_REFUSED;
    if (rows >= 0) { p->rows = (int32_t)rows; p->bad = (int32_t)bad; }
    s->seq++;
}

void fax_page_drop(faxstore_t *s, fax_t *f)
{
    uint16_t k = f->last, p;
    if (k == FAX_NONE) return;
    if (f->first == k) f->first = f->last = FAX_NONE;
    else {
        for (p = f->first; s->page[p].next != k; p = s->page[p].next) { }
        s->page[p].next = FAX_NONE;
        f->last = p;
    }
    f->n_pages--;
    page_free(s, k);
    s->seq++;
}

void fax_end(faxstore_t *s, fax_t *f, uint32_t seconds, v90mfax_end why)
{
    fax_page_end(s, f, 0, -1, 0);
    if (f->last != FAX_NONE && !s->page[f->last].octets) fax_page_drop(s, f);
    if (!f->n_pages) { drop(s, f); return; }
    f->seconds = (uint16_t)(seconds > 65535 ? 65535 : seconds);
    f->end = (uint8_t)why;
    f->ended = s->now_s;
    f->state = FAX_KEPT;
    s->seq++;
}

const fax_t *fax_nth(const faxstore_t *s, int n)
{
    uint32_t below = 0xFFFFFFFFu; int i; const fax_t *best;
    do {
        for (best = NULL, i = 0; i < FAX_FAXES; i++)
            if (s->fax[i].state != FAX_FREE && s->fax[i].id < below && (!best || s->fax[i].id > best->id)) best = &s->fax[i];
        if (best) below = best->id;
    } while (best && n-- > 0);
    return best;
}

fax_t *fax_by_id(faxstore_t *s, uint32_t id)
{
    int i;
    for (i = 0; i < FAX_FAXES; i++) if (s->fax[i].state != FAX_FREE && s->fax[i].id == id) return &s->fax[i];
    return NULL;
}

const fax_page_t *fax_page(const faxstore_t *s, const fax_t *f, int n)
{
    uint16_t p;
    if (n < 1) return NULL;
    for (p = f->first; p != FAX_NONE && --n; p = s->page[p].next) { }
    return p == FAX_NONE ? NULL : &s->page[p];
}

int fax_no_end(const faxstore_t *s, const fax_t *f)
{
    const fax_page_t *p;
    int k, n = 0;
    for (k = 1; (p = fax_page(s, f, k)) != NULL; k++) n += p->how.no_end;
    return n;
}

fax_page_t *fax_last_page(faxstore_t *s, const fax_t *f)
{
    return f->last == FAX_NONE ? NULL : &s->page[f->last];
}

int fax_delete(faxstore_t *s, uint32_t id)
{
    fax_t *f = fax_by_id(s, id);
    if (!f || f->state != FAX_KEPT || id == s->busy) return -1;
    drop(s, f);
    return 0;
}

void fax_flag(faxstore_t *s, uint32_t id, unsigned flags)
{
    fax_t *f = fax_by_id(s, id);
    if (!f || f->state != FAX_KEPT || (f->flags & flags) == flags) return;
    f->flags |= (uint8_t)flags;
    s->seq++;
}

size_t fax_read(const faxstore_t *s, const fax_page_t *p, uint32_t from, uint8_t *out, size_t cap)
{
    uint16_t q = p->first; uint32_t skip = from / FAX_PIECE; size_t done = 0;
    if (from >= p->octets) return 0;
    if (cap > p->octets - from) cap = p->octets - from;
    while (skip--) q = s->next[q];
    from %= FAX_PIECE;
    while (done < cap) {
        size_t k = FAX_PIECE - from;
        if (k > cap - done) k = cap - done;
        memcpy(out + done, s->mem + (size_t)q * FAX_PIECE + from, k);
        done += k; from = 0;
        q = s->next[q];
    }
    return done;
}

/* ---- the rows ---- */

static void one_row(void *user, const uint8_t *row, int bad)
{
    (void)row; (void)bad;
    ((faxstore_t *)user)->c_rows++;
}

/* the first page whose rows are to be counted, FAX_PAGES: none */
static uint16_t uncounted(const faxstore_t *s)
{
    uint16_t k;
    for (k = 0; k < FAX_PAGES; k++) if (s->page[k].state != FAX_PAGE_FREE && s->page[k].rows < 0 && s->page[k].octets) break;
    return k;
}

int fax_counting(const faxstore_t *s)
{
    return s->mem && s->dec && (s->c_page != FAX_NONE || uncounted(s) != FAX_PAGES);
}

void fax_count_step(faxstore_t *s)
{
    fax_page_t *p; uint32_t left = COUNT_OCTETS; uint16_t k;
    s->c_rows = 0;
    if (!s->mem || !s->dec) return;
    if (s->c_page == FAX_NONE) {
        k = uncounted(s);
        if (k == FAX_PAGES || v90mfax_dec_init(s->dec, s->page[k].coding, s->page[k].width, one_row, s)) return;
        s->c_page = k; s->c_pos = 0; s->c_piece = s->page[k].first;
    }
    p = &s->page[s->c_page];
    if (p->rows >= 0) { s->c_page = FAX_NONE; return; }         /* page_end had them */
    while (left && s->c_rows < COUNT_ROWS && s->c_pos < p->octets) {
        uint32_t at = s->c_pos % FAX_PIECE, n = FAX_PIECE - at;
        if (!at && s->c_pos) s->c_piece = s->next[s->c_piece];
        if (n > p->octets - s->c_pos) n = p->octets - s->c_pos;
        if (n > COUNT_PIECE) n = COUNT_PIECE;
        v90mfax_dec_write(s->dec, s->mem + (size_t)s->c_piece * FAX_PIECE + at, n);
        s->c_pos += n; left -= n;
    }
    if (s->c_pos < p->octets || p->state == FAX_PAGE_OPEN) return;
    {
        long bad = 0, rows = v90mfax_dec_end(s->dec, &bad);
        p->rows = (int32_t)(rows > 0 ? rows : 0);
        p->bad = (int32_t)bad;
        s->c_page = FAX_NONE;
        s->seq++;
    }
}

/* ---- the TIFF file (TIFF 6.0, class F's tags): the header, a directory with
 * its two resolutions for each page, then the pages' octets ---- */
#define T_TAGS 15
#define T_DIR  (2 + 12 * T_TAGS + 4 + 16 + 2)   /* the last 2 make it a multiple of 4 */
#define T_HEAD 8

static uint8_t *le16(uint8_t *o, unsigned v) { o[0] = (uint8_t)v; o[1] = (uint8_t)(v >> 8); return o + 2; }
static uint8_t *le32(uint8_t *o, uint32_t v) { return le16(le16(o, v & 0xFFFF), v >> 16); }
static uint8_t *tag(uint8_t *o, unsigned id, unsigned type, uint32_t v)
{
    return le32(le32(le16(le16(o, id), type), 1), v);
}
enum { T_SHORT = 3, T_LONG = 4, T_RATIO = 5 };

static int in_file(const fax_page_t *p) { return p->rows > 0 && p->octets; }

static void directory(uint8_t *o, const fax_page_t *p, uint32_t at, uint32_t strip, unsigned n, unsigned of)
{
    uint32_t end = at + 2 + 12 * T_TAGS + 4;
    memset(o, 0, T_DIR);
    o = le16(o, T_TAGS);
    o = tag(o, 254, T_LONG, 2);                 /* a page of several */
    o = tag(o, 256, T_LONG, p->width);
    o = tag(o, 257, T_LONG, (uint32_t)p->rows);
    o = tag(o, 258, T_SHORT, 1);                /* bits a pixel */
    o = tag(o, 259, T_SHORT, p->coding == V90MFAX_MMR ? 4 : 3);         /* T.6, T.4 */
    o = tag(o, 262, T_SHORT, 0);                /* 0 is white */
    o = tag(o, 266, T_SHORT, 2);                /* the first bit is the lowest */
    o = tag(o, 273, T_LONG, strip);
    o = tag(o, 278, T_LONG, (uint32_t)p->rows);
    o = tag(o, 279, T_LONG, p->octets);
    o = tag(o, 282, T_RATIO, end);
    o = tag(o, 283, T_RATIO, end + 8);
    if (p->coding == V90MFAX_MMR) o = tag(o, 293, T_LONG, 0);
    else o = tag(o, 292, T_LONG, p->coding == V90MFAX_MR);              /* two-dimensional rows */
    o = tag(o, 296, T_SHORT, 3);                /* dots a centimetre */
    o = le16(le16(le32(le16(le16(o, 297), T_SHORT), 2), n), of);        /* page n of */
    o = le32(o, n + 1 < of ? at + T_DIR : 0);
    le32(le32(le32(le32(o, p->xres), 100), p->yres), 100);
}

size_t fax_tiff_size(const faxstore_t *s, const fax_t *f)
{
    size_t n = T_HEAD; uint16_t k;
    if (f->state != FAX_KEPT) return 0;
    for (k = f->first; k != FAX_NONE; k = s->page[k].next) {
        if (s->page[k].rows < 0 && s->page[k].octets) return 0;
        if (in_file(&s->page[k])) n += T_DIR + s->page[k].octets;
    }
    return n > T_HEAD ? n : 0;
}

/* out has the octets from `from` to `to` of the file: what of a part at `at`,
 * n long, is among them goes there */
static void part(uint8_t *out, size_t from, size_t to, size_t at, const uint8_t *b, size_t n)
{
    size_t a = at > from ? at : from, e = at + n < to ? at + n : to;
    if (a < e) memcpy(out + (a - from), b + (a - at), e - a);
}

size_t fax_tiff_read(const faxstore_t *s, const fax_t *f, size_t from, uint8_t *out, size_t cap)
{
    size_t size = fax_tiff_size(s, f), to, at = T_HEAD, strip; uint8_t b[T_DIR]; unsigned n = 0, of = 0; uint16_t k;
    if (from >= size) return 0;
    to = cap < size - from ? from + cap : size;
    memcpy(b, "II*\0", 4); le32(b + 4, T_HEAD);
    part(out, from, to, 0, b, T_HEAD);
    for (k = f->first; k != FAX_NONE; k = s->page[k].next) of += in_file(&s->page[k]) != 0;
    strip = T_HEAD + (size_t)of * T_DIR;
    for (k = f->first; k != FAX_NONE; k = s->page[k].next) {
        const fax_page_t *p = &s->page[k];
        if (!in_file(p)) continue;
        directory(b, p, (uint32_t)at, (uint32_t)strip, n++, of);
        part(out, from, to, at, b, T_DIR);
        if (strip < to && strip + p->octets > from) {
            size_t a = strip > from ? strip : from, e = strip + p->octets < to ? strip + p->octets : to;
            fax_read(s, p, (uint32_t)(a - strip), out + (a - from), e - a);
        }
        at += T_DIR; strip += p->octets;
    }
    return to - from;
}
