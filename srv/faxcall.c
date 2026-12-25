/* A call to the fax number (faxcall.h). Ours; written for this project. */
#include <string.h>
#include "faxcall.h"

void faxcall_init(faxcall_t *c, faxstore_t *store, void *memory, int port)
{
    memset(c, 0, sizeof *c);
    c->store = store; c->fax = memory; c->port = port;
}

/* The page under way cannot be kept. v90mfax_stop inside page_end, or
 * before it, is what keeps the library from confirming the page. */
static void no_room(faxcall_t *c)
{
    c->lost = 1;
    v90mfax_stop(c->fax);
}

static void page_begin(void *user, const v90mfax_page *p)
{
    faxcall_t *c = user;
    if (c->lost) return;
    if (!c->f && !(c->f = fax_begin(c->store, c->port, c->time))) { no_room(c); return; }
    if (p->reserved[V90MFAX_PAGE_AGAIN] == V90MFAX_SAME_PAGE) fax_page_drop(c->store, c->f);
    if (fax_page_begin(c->store, c->f, p)) no_room(c);
}

static void page_write(void *user, const uint8_t *b, int n)
{
    faxcall_t *c = user;
    if (c->lost) return;
    if (fax_write(c->store, c->f, b, (size_t)n)) {
        fax_page_drop(c->store, c->f);
        no_room(c);
    }
}

static void page_end(void *user, int good, long rows, long bad)
{
    faxcall_t *c = user;
    if (c->lost) v90mfax_stop(c->fax);
    else fax_page_end(c->store, c->f, good, rows, bad);
}

/* what there is to look at: the store's page (or NULL) and, when more than 0
 * octets, the block being collected behind it. The page's number, 0: none */
static int live(const faxcall_t *c, const fax_page_t **q, v90mfax_page *p, const uint8_t **block, size_t *n)
{
    int at = c->f ? c->f->n_pages : 0;
    *q = at ? fax_page(c->store, c->f, at) : NULL;
    *n = 0;
    if (!c->running) return 0;
    if (!c->lost && v90mfax_get_block(c->fax, p, block, n)) {
        if (!*q || (*q)->state != FAX_PAGE_OPEN) { *q = NULL; at++; }
        return at;
    }
    if (!*q) return 0;
    memset(p, 0, sizeof *p);
    p->width = (*q)->width; p->xres = (*q)->xres; p->yres = (*q)->yres; p->coding = (*q)->coding;
    return at;
}

int faxcall_live(const faxcall_t *c, v90mfax_page *p, uint32_t *octets)
{
    const fax_page_t *q; const uint8_t *b; size_t n;
    int at = live(c, &q, p, &b, &n);
    *octets = (q ? q->octets : 0) + (uint32_t)n;
    return at;
}

size_t faxcall_live_read(const faxcall_t *c, size_t from, uint8_t *out, size_t cap)
{
    const fax_page_t *q; const uint8_t *b; size_t n, k = 0, had; v90mfax_page p;
    if (!live(c, &q, &p, &b, &n)) return 0;
    had = q ? q->octets : 0;
    if (from < had) { k = fax_read(c->store, q, (uint32_t)from, out, cap); from += k; }
    if (from < had || from - had >= n) return k;
    n -= from - had;
    if (n > cap - k) n = cap - k;
    memcpy(out + k, b + (from - had), n);
    return k + n;
}

int faxcall_begin(faxcall_t *c, const char *id, int max_rate, int tx_level, uint32_t time)
{
    v90mfax_cfg cfg;
    size_t n = strlen(id);
    v90mfax_cfg_default(&cfg);
    cfg.resolutions = V90MFAX_RES_FINE | V90MFAX_RES_SFINE;
    cfg.reserved[V90MFAX_CFG_MAX_RATE] = max_rate;
    cfg.tx_level = tx_level < 1 ? 1 : tx_level > 11000 ? 11000 : tx_level;
    if (n >= sizeof cfg.id) n = sizeof cfg.id - 1;
    memcpy(cfg.id, id, n); cfg.id[n] = 0;
    cfg.user = c;
    cfg.page_begin = page_begin; cfg.write = page_write; cfg.page_end = page_end;
    if (v90mfax_init(c->fax, &cfg)) return -1;
    memset(&c->st, 0, sizeof c->st);
    c->st.size = sizeof c->st;
    c->st.ended = V90MFAX_RUNNING;
    c->running = 1;
    c->lost = c->n = c->page = 0;
    c->octets = 0;
    c->blocks = 0;
    c->time = time;
    c->f = NULL;
    memset(c->tx, 0, sizeof c->tx);
    return 0;
}

static void finish(faxcall_t *c, int why)
{
    size_t i;
    c->running = 0;
    c->st.ended = why;
    if (!c->f) return;
    c->f->bitrate = (uint16_t)c->st.bitrate;
    c->f->ecm = c->st.ecm != 0;
    /* the number came over the line: printable ASCII only */
    for (i = 0; i + 1 < sizeof c->f->from && c->st.far_id[i]; i++)
        c->f->from[i] = c->st.far_id[i] >= 0x20 && c->st.far_id[i] < 0x7f ? c->st.far_id[i] : '?';
    c->f->from[i] = 0;
    if (c->lost) c->f->flags |= FAX_CUT;
    fax_end(c->store, c->f, c->blocks / (8000 / FAXCALL_BLOCK), (v90mfax_end)why);
    c->f = NULL;
}

int faxcall_tick(faxcall_t *c, int16_t rx, int16_t *tx)
{
    if (!c->running) { *tx = 0; return 0; }
    *tx = c->tx[c->n];
    c->rx[c->n] = rx;
    if (++c->n < FAXCALL_BLOCK) return 1;
    c->n = 0;
    v90mfax_run(c->fax, c->rx, c->tx, FAXCALL_BLOCK);
    v90mfax_get_status(c->fax, &c->st);
    if (++c->blocks == FAXCALL_MAX_S * (8000u / FAXCALL_BLOCK)) v90mfax_stop(c->fax);
    if (c->st.ended == V90MFAX_RUNNING) {
        v90mfax_page p; uint32_t octets;
        int page = faxcall_live(c, &p, &octets);
        if (page != c->page || octets < c->octets) c->view++;
        c->page = page; c->octets = octets;
        return 1;
    }
    finish(c, c->st.ended);
    return 0;
}

void faxcall_stop(faxcall_t *c)
{
    if (c->running) v90mfax_stop(c->fax);
}

void faxcall_gone(faxcall_t *c)
{
    if (c->running) finish(c, V90MFAX_LOST);
}
