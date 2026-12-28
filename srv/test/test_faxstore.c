/* The store of received faxes (srv/faxstore.h): what is written comes back,
 * what nobody fetched is never dropped, rows are counted, and the TIFF file
 * says of each page what it is. */
#include "../faxstore.h"
#include "../../test/test.h"
#include <stdio.h>
#include <string.h>

static faxstore_t s;
static uint8_t mem[FAX_STORE_MAX];
static v90mfax_dec_t *dec;

static uint8_t oct(uint32_t seed, uint32_t i) { uint32_t h = (i + seed * 1000003u) * 2654435761u; return (uint8_t)(h >> 24); }

static v90mfax_page page_of(int coding, int yres)
{
    v90mfax_page p;
    memset(&p, 0, sizeof p);
    p.width = 1728; p.xres = 8031; p.yres = yres; p.coding = coding;
    return p;
}
static int put(fax_t *f, uint32_t seed, uint32_t from, uint32_t n)
{
    uint8_t b[64]; uint32_t i, k;
    while (n) {
        k = n > sizeof b ? sizeof b : n;
        for (i = 0; i < k; i++) b[i] = oct(seed, from + i);
        if (fax_write(&s, f, b, k)) return -1;
        from += k; n -= k;
    }
    return 0;
}
static int same(const fax_page_t *p, uint32_t seed)
{
    static uint8_t b[5000]; uint32_t at = 0; size_t n, i;
    while ((n = fax_read(&s, p, at, b, at % 3 ? 777 : sizeof b)) > 0) {
        for (i = 0; i < n; i++) if (b[i] != oct(seed, at + (uint32_t)i)) return 0;
        at += (uint32_t)n;
    }
    return at == p->octets;
}
/* a fax of one page of n octets; NULL: no room */
static fax_t *one(uint32_t seed, uint32_t n)
{
    v90mfax_page p = page_of(V90MFAX_MH, 3850);
    fax_t *f = fax_begin(&s, 1, 1000 + seed);
    if (!f) return NULL;
    if (fax_page_begin(&s, f, &p) || put(f, seed, 0, n)) { fax_page_drop(&s, f); fax_end(&s, f, 9, V90MFAX_STOPPED); return NULL; }
    fax_page_end(&s, f, 1, 100, 0);
    fax_end(&s, f, 30, V90MFAX_DONE);
    return f;
}

static void budget(void)
{
    CHECK_EQ_I(fax_budget(0, 0), 0);
    CHECK_EQ_I(fax_budget(8192 + 1535, 0), 0); CHECK_EQ_I(fax_budget(8192 + 1535, 1), 0);
    CHECK_EQ_I(fax_budget(8192 + 1536, 0), 4864u * 1024u); CHECK_EQ_I(fax_budget(8192 + 1536, 1), 2432u * 1024u);
    CHECK_EQ_I(fax_budget(12006, 0), 6000u * 1024u); CHECK_EQ_I(fax_budget(12006, 1), 3000u * 1024u);
    CHECK_EQ_I(fax_budget(100000, 0), FAX_LIMIT_MAX); CHECK_EQ_I(fax_budget(100000, 1), FAX_LIMIT_MAX);
}

/* a page that has begun may go into the spare pieces; no new page may, and no call */
static void spare(void)
{
    v90mfax_page p = page_of(V90MFAX_MH, 3850);
    fax_t *f; uint32_t id;
    fax_init(&s, mem, FAX_STORE_MIN + FAX_SPARE, NULL);
    CHECK_EQ_I(fax_room(&s), FAX_STORE_MIN + FAX_SPARE);
    fax_spare(&s, FAX_SPARE);
    CHECK_EQ_I(fax_room(&s), FAX_STORE_MIN);
    f = one(1, FAX_STORE_MIN - FAX_PIECE); CHECK(f != NULL); id = f->id;
    CHECK_EQ_I(fax_room(&s), FAX_PIECE);
    f = fax_begin(&s, 1, 2); CHECK_EQ_I(fax_page_begin(&s, f, &p), 0);
    CHECK_EQ_I(put(f, 2, 0, FAX_SPARE), 0); CHECK_EQ_I(fax_room(&s), 0);
    CHECK_EQ_I(put(f, 2, FAX_SPARE, FAX_PIECE), 0); CHECK_EQ_I(s.free, 0);
    CHECK_EQ_I(put(f, 2, FAX_SPARE + FAX_PIECE, 1), -1);
    CHECK(same(fax_page(&s, f, 1), 2));
    fax_page_end(&s, f, 1, 1, 0);
    CHECK_EQ_I(fax_page_begin(&s, f, &p), -1); CHECK_EQ_I(f->n_pages, 1);
    fax_end(&s, f, 1, V90MFAX_STOPPED);
    CHECK(one(3, 10) == NULL); CHECK(fax_by_id(&s, id) != NULL);
    fax_flag(&s, id, FAX_FETCHED);
    CHECK(one(3, 10) != NULL); CHECK(!fax_by_id(&s, id));
}

static void keep(void)
{
    v90mfax_page p = page_of(V90MFAX_MR, 7700);
    fax_t *a, *b;
    uint32_t ida, idb;
    fax_init(&s, mem, FAX_STORE_MIN, NULL);
    CHECK_EQ_I(fax_room(&s), FAX_STORE_MIN); CHECK(!fax_nth(&s, 0));
    /* two lines at a time, their pieces mixed */
    a = fax_begin(&s, 1, 5000); b = fax_begin(&s, 2, 5001);
    CHECK(a && b && a != b);
    ida = a->id; idb = b->id;
    CHECK_EQ_I(fax_page_begin(&s, a, &p), 0); CHECK_EQ_I(fax_page_begin(&s, b, &p), 0);
    CHECK_EQ_I(put(a, 1, 0, 6000), 0); CHECK_EQ_I(put(b, 2, 0, 9000), 0);
    CHECK_EQ_I(put(a, 1, 6000, 6288), 0); CHECK_EQ_I(put(b, 2, 9000, 10), 0);
    CHECK(same(fax_page(&s, a, 1), 1)); CHECK(same(fax_page(&s, b, 1), 2));
    CHECK_EQ_I(fax_page(&s, a, 1)->octets, 12288);
    CHECK_EQ_I(fax_used(&s), 6 * 4096);
    CHECK_EQ_I(fax_delete(&s, ida), -1);        /* still coming */
    fax_page_end(&s, a, 1, 700, 2);
    CHECK_EQ_I(fax_page_begin(&s, a, &p), 0); CHECK_EQ_I(put(a, 3, 0, 100), 0);
    fax_page_end(&s, a, 0, 5, 5);
    CHECK_EQ_I(a->n_pages, 2); CHECK_EQ_I(fax_page(&s, a, 2)->state, FAX_PAGE_REFUSED);
    /* the refused page comes once more */
    fax_page_drop(&s, a);
    CHECK_EQ_I(a->n_pages, 1); CHECK(!fax_page(&s, a, 2));
    CHECK_EQ_I(fax_page_begin(&s, a, &p), 0); CHECK_EQ_I(put(a, 4, 0, 200), 0);
    fax_page_end(&s, a, 1, 6, 0);
    fax_end(&s, a, 77, V90MFAX_DONE);
    fax_page_drop(&s, b); fax_end(&s, b, 5, V90MFAX_LOST);      /* nothing of it is left */
    CHECK(!fax_by_id(&s, idb)); CHECK(fax_by_id(&s, ida) == a);
    CHECK(fax_nth(&s, 0) == a); CHECK(!fax_nth(&s, 1));
    CHECK(same(fax_page(&s, a, 1), 1)); CHECK(same(fax_page(&s, a, 2), 4));
    CHECK_EQ_I(a->seconds, 77); CHECK_EQ_I(fax_unfetched(&s), 1);
    fax_flag(&s, ida, FAX_VIEWED); CHECK_EQ_I(fax_unfetched(&s), 1);
    fax_flag(&s, ida, FAX_FETCHED); CHECK_EQ_I(fax_unfetched(&s), 0);
    CHECK_EQ_I(fax_delete(&s, ida), 0); CHECK_EQ_I(fax_delete(&s, ida), -1);
    CHECK_EQ_I(fax_used(&s), 0); CHECK_EQ_I(s.free, s.pieces);
    /* a line drops in the middle of a page: what came stays, as not confirmed */
    a = fax_begin(&s, 1, 5002); fax_page_begin(&s, a, &p); put(a, 5, 0, 300);
    fax_end(&s, a, 12, V90MFAX_LOST);
    CHECK_EQ_I(a->n_pages, 1); CHECK_EQ_I(fax_page(&s, a, 1)->state, FAX_PAGE_REFUSED);
    CHECK_EQ_I(fax_page(&s, a, 1)->rows, -1);
}

/* memory is left, but no place for one more fax, or for one more page */
static void places(void)
{
    v90mfax_page p = page_of(V90MFAX_MH, 3850); fax_t *f; int i, k;
    fax_init(&s, mem, FAX_STORE_MAX, NULL);
    for (i = 0; i < FAX_FAXES; i++) { CHECK(fax_room(&s) >= FAX_ROOM); CHECK(one((uint32_t)i, 100) != NULL); }
    CHECK(s.free > FAX_ROOM / FAX_PIECE);
    CHECK_EQ_I(fax_room(&s), 0); CHECK(one(99, 100) == NULL);
    fax_flag(&s, fax_nth(&s, 5)->id, FAX_FETCHED);
    CHECK(fax_room(&s) >= FAX_ROOM); CHECK(one(99, 100) != NULL);
    CHECK_EQ_I(fax_room(&s), 0);
    CHECK_EQ_I(fax_delete(&s, fax_nth(&s, 0)->id), 0); CHECK(fax_room(&s) >= FAX_ROOM);

    fax_init(&s, mem, FAX_STORE_MAX, NULL);
    for (i = 0; i < FAX_PAGES; i += k) {
        CHECK(fax_room(&s) >= FAX_ROOM);
        f = fax_begin(&s, 1, 1);
        for (k = 0; k < 64; k++) { CHECK_EQ_I(fax_page_begin(&s, f, &p), 0); CHECK_EQ_I(put(f, 1, 0, 10), 0); fax_page_end(&s, f, 1, 1, 0); }
        fax_end(&s, f, 1, V90MFAX_DONE);
    }
    CHECK(s.free > FAX_ROOM / FAX_PIECE);
    CHECK_EQ_I(fax_room(&s), 0); CHECK(one(99, 100) == NULL);
    fax_flag(&s, fax_nth(&s, 0)->id, FAX_FETCHED);
    CHECK(fax_room(&s) >= FAX_ROOM); CHECK(one(99, 100) != NULL);
}

static void full(void)
{
    fax_t *f; uint32_t id[8], cur; int i, n;
    fax_init(&s, mem, FAX_STORE_MIN, NULL);     /* 384 pieces */
    for (i = 0; i < 3; i++) { f = one((uint32_t)i, 512000); CHECK(f != NULL); id[i] = f ? f->id : 0; }     /* 125 each */
    CHECK_EQ_I(s.free, 9);
    CHECK_EQ_I(fax_room(&s), 9 * 4096);
    /* nobody has fetched one: the fourth is refused and the three stay */
    CHECK(one(3, 512000) == NULL);
    for (i = 0; i < 3; i++) CHECK(fax_by_id(&s, id[i]) && same(fax_page(&s, fax_by_id(&s, id[i]), 1), (uint32_t)i));
    CHECK_EQ_I(s.free, 9);
    /* viewed is not fetched */
    fax_flag(&s, id[0], FAX_VIEWED); CHECK(one(3, 512000) == NULL);
    /* the second and third were: the older goes, and only that */
    fax_flag(&s, id[2], FAX_FETCHED); fax_flag(&s, id[1], FAX_FETCHED);
    CHECK_EQ_I(fax_room(&s), 259 * 4096);
    f = one(3, 512000); CHECK(f != NULL);
    CHECK(fax_by_id(&s, id[0])); CHECK(!fax_by_id(&s, id[1])); CHECK(fax_by_id(&s, id[2]));
    /* being posted: it stays until that is over */
    s.busy = id[2]; CHECK_EQ_I(fax_room(&s), 9 * 4096); CHECK(one(4, 512000) == NULL); CHECK(fax_by_id(&s, id[2]));
    s.busy = 0; CHECK(one(4, 512000) != NULL); CHECK(!fax_by_id(&s, id[2]));
    /* a page over its limit */
    fax_init(&s, mem, FAX_STORE_MAX, NULL);
    f = fax_begin(&s, 1, 1);
    { v90mfax_page p = page_of(V90MFAX_MH, 3850); CHECK_EQ_I(fax_page_begin(&s, f, &p), 0); }
    CHECK_EQ_I(put(f, 1, 0, FAX_PAGE_MAX), 0); CHECK_EQ_I(put(f, 1, FAX_PAGE_MAX, 1), -1);
    fax_page_drop(&s, f);
    /* pages of one call, then faxes */
    for (n = 0; n < FAX_CALL_PAGES + 5; n++) {
        v90mfax_page p = page_of(V90MFAX_MH, 3850);
        if (fax_page_begin(&s, f, &p)) break;
        put(f, 9, 0, 10); fax_page_end(&s, f, 1, 3, 0);
    }
    CHECK_EQ_I(n, FAX_CALL_PAGES);
    fax_end(&s, f, 9, V90MFAX_STOPPED); cur = f->id;
    for (n = 0; n < FAX_FAXES + 5; n++) if (!one(1, 10)) break;
    CHECK_EQ_I(n, FAX_FAXES - 1);
    fax_flag(&s, cur, FAX_FETCHED);
    CHECK(one(1, 10) != NULL); CHECK(!fax_by_id(&s, cur));
}

/* rows are counted as the library codes them, while the page still comes */
static void rows(void)
{
    static uint8_t row[216], out[V90MFAX_ROW_MAX];
    int coding, y, n, k, most = 0;
    dec = malloc(v90mfax_dec_size());
    for (coding = 0; coding < 3; coding++) {
        v90mfax_page p = page_of(coding, 7700);
        v90mfax_enc_t *e = v90mfax_enc_create(coding, 1728, 7700);
        fax_t *f, *g;
        fax_init(&s, mem, FAX_STORE_MAX, dec);
        f = fax_begin(&s, 1, 1); fax_page_begin(&s, f, &p);
        g = fax_begin(&s, 2, 1); fax_page_begin(&s, g, &p);
        for (y = 0; y < 900; y++) {
            /* 300 empty rows, 300 of dots, 300 of a bar */
            memset(row, y < 300 ? 0 : y < 600 ? (y & 1 ? 0x55 : 0xC3) : 0, sizeof row);
            if (y >= 600) memset(row + 50, 255, 40);
            n = v90mfax_enc_row(e, row, out, sizeof out);
            fax_write(&s, f, out, (size_t)n); fax_write(&s, g, out, (size_t)n);
            fax_count_step(&s); if (s.c_rows > most) most = s.c_rows;
        }
        CHECK_EQ_I(fax_page(&s, f, 1)->rows, -1);
        n = v90mfax_enc_end(e, out, sizeof out);
        fax_write(&s, f, out, (size_t)n); fax_write(&s, g, out, (size_t)n);
        fax_page_end(&s, f, 1, -1, 0); fax_page_end(&s, g, 1, -1, 0);
        fax_end(&s, f, 9, V90MFAX_DONE); fax_end(&s, g, 9, V90MFAX_DONE);
        CHECK_EQ_I(fax_tiff_size(&s, f), 0);
        for (k = 0; k < 5000 && (fax_page(&s, f, 1)->rows < 0 || fax_page(&s, g, 1)->rows < 0); k++) { fax_count_step(&s); if (s.c_rows > most) most = s.c_rows; }
        CHECK_EQ_I(fax_page(&s, f, 1)->rows, 900); CHECK_EQ_I(fax_page(&s, f, 1)->bad, 0);
        CHECK_EQ_I(fax_page(&s, g, 1)->rows, 900);
        CHECK(fax_tiff_size(&s, f) > fax_page(&s, f, 1)->octets);
        /* the page under way goes: nothing is left of its counting */
        g = fax_begin(&s, 2, 1); fax_page_begin(&s, g, &p); fax_write(&s, g, out, (size_t)n); fax_count_step(&s);
        fax_page_drop(&s, g); CHECK_EQ_I(s.c_page, FAX_NONE); fax_count_step(&s); fax_end(&s, g, 1, V90MFAX_LOST);
        v90mfax_enc_destroy(e);
    }
    CHECK(most <= 64 + 8 * 16);
    printf("  rows counted in one step: %d at most\n", most);
}

static uint32_t le(const uint8_t *b, int n) { uint32_t v = 0; while (n--) v = v << 8 | b[n]; return v; }
static uint32_t tag(const uint8_t *t, uint32_t ifd, unsigned id)
{
    unsigned i, n = le(t + ifd, 2);
    for (i = 0; i < n; i++) if (le(t + ifd + 2 + 12 * i, 2) == id) return le(t + ifd + 2 + 12 * i + 8, le(t + ifd + 2 + 12 * i + 2, 2) == 3 ? 2 : 4);
    return 0xFFFFFFFFu;
}
static void tiff(const char *save)
{
    static uint8_t t[300000], row[216], out[V90MFAX_ROW_MAX];
    static const int res[3] = { 3850, 7700, 7700 };
    fax_t *f; size_t n, at; uint32_t ifd; int i, y, k;
    fax_init(&s, mem, FAX_STORE_MAX, dec);
    f = fax_begin(&s, 1, 1);
    for (i = 0; i < 3; i++) {
        v90mfax_page p = page_of(i, res[i]);
        v90mfax_enc_t *e = v90mfax_enc_create(i, 1728, res[i]);
        fax_page_begin(&s, f, &p);
        for (y = 0; y < 400 + i; y++) {
            for (k = 0; k < 216; k++) row[k] = (uint8_t)((y / 8 + k) % 5 ? 0 : 0x3C);
            fax_write(&s, f, out, (size_t)v90mfax_enc_row(e, row, out, sizeof out));
        }
        fax_write(&s, f, out, (size_t)v90mfax_enc_end(e, out, sizeof out));
        fax_page_end(&s, f, 1, i ? -1 : 400, 0);
        v90mfax_enc_destroy(e);
    }
    CHECK_EQ_I(fax_tiff_size(&s, f), 0);
    fax_end(&s, f, 1, V90MFAX_DONE);
    for (k = 0; k < 9000; k++) fax_count_step(&s);
    n = fax_tiff_size(&s, f);
    CHECK(n > 0 && n < sizeof t);
    /* in pieces of any size */
    for (at = 0, k = 1; (y = (int)fax_tiff_read(&s, f, at, t + at, (size_t)k)) > 0; at += (size_t)y, k = k % 5000 + 37) { }
    CHECK_EQ_I(at, n);
    CHECK(!memcmp(t, "II*\0", 4));
    for (ifd = le(t + 4, 4), i = 0; ifd && i < 9; i++, ifd = le(t + ifd + 2 + 12 * le(t + ifd, 2), 4)) {
        const fax_page_t *p = fax_page(&s, f, i + 1);
        uint32_t o = tag(t, ifd, 273), x = tag(t, ifd, 282), v = tag(t, ifd, 283);
        CHECK_EQ_I(ifd % 2, 0);
        CHECK_EQ_I(tag(t, ifd, 256), 1728); CHECK_EQ_I(tag(t, ifd, 257), 400 + i); CHECK_EQ_I(tag(t, ifd, 278), 400 + i);
        CHECK_EQ_I(tag(t, ifd, 259), i == 2 ? 4 : 3); CHECK_EQ_I(tag(t, ifd, 262), 0); CHECK_EQ_I(tag(t, ifd, 266), 2);
        CHECK_EQ_I(tag(t, ifd, i == 2 ? 293 : 292), i == 1); CHECK_EQ_I(tag(t, ifd, 297), i);
        CHECK_EQ_I(le(t + x, 4), 8031); CHECK_EQ_I(le(t + x + 4, 4), 100); CHECK_EQ_I(le(t + v, 4), res[i]);
        CHECK_EQ_I(tag(t, ifd, 279), p->octets); CHECK(o + p->octets <= n);
        CHECK_EQ_I(fax_read(&s, p, 0, mem + FAX_STORE_MAX - 200000, 200000), p->octets);
        CHECK(!memcmp(t + o, mem + FAX_STORE_MAX - 200000, p->octets));
    }
    CHECK_EQ_I(i, 3);
    if (save) { FILE *q = fopen(save, "wb"); if (q) { if (fwrite(t, 1, n, q) != n) CHECK(0); fclose(q); } }
}

/* anything in any order: every piece is in one chain, and what is kept is whole */
static void any(void)
{
    uint32_t r = 12345, lost = 0; int turn, i;
    fax_t *open[2] = { NULL, NULL }; uint32_t seed[2] = { 0, 0 };
    v90mfax_page p = page_of(V90MFAX_MH, 3850);
    fax_init(&s, mem, FAX_STORE_MIN, dec);
    for (turn = 0; turn < 60000; turn++) {
        int k = (r = r * 1664525u + 1013904223u) >> 31, what = (int)(r >> 8) % 10;
        fax_t *f = open[k];
        if (!f) { open[k] = f = fax_begin(&s, k + 1, 1); if (f && fax_page_begin(&s, f, &p)) { fax_end(&s, f, 1, V90MFAX_STOPPED); open[k] = NULL; } seed[k] = (uint32_t)turn; if (f) f->seconds = 0; continue; }
        if (what < 8 || !fax_page(&s, f, 1)->octets) {
            uint32_t have = fax_page(&s, f, f->n_pages)->octets;
            if (put(f, seed[k], have, 1 + (r >> 12) % 40000)) { lost++; fax_page_drop(&s, f); fax_end(&s, f, 1, V90MFAX_STOPPED); open[k] = NULL; }
        } else {
            uint32_t id = f->id;
            fax_page_end(&s, f, 1, 1, 0); f->bitrate = (uint16_t)(seed[k] % 65536); fax_end(&s, f, 1, V90MFAX_DONE); open[k] = NULL;
            CHECK(same(fax_page(&s, f, 1), seed[k]));
            if (what == 9) fax_flag(&s, id, FAX_FETCHED);
            else if (r >> 28 & 1) { const fax_t *q = fax_nth(&s, 3); if (q) { uint32_t d = q->id; fax_delete(&s, d); } }
        }
        fax_count_step(&s);
        if (turn % 500 == 0) {
            uint32_t n = 0, a; const fax_page_t *q; uint16_t c;
            for (c = s.free_first; c != FAX_NONE; c = s.next[c]) n++;
            CHECK_EQ_I(n, s.free);
            for (i = 0; i < FAX_PAGES; i++) { q = &s.page[i]; if (q->state) { for (a = 0, c = q->first; c != FAX_NONE; c = s.next[c]) a++; CHECK_EQ_I(a, (q->octets + 4095) / 4096); n += a; } }
            CHECK_EQ_I(n, s.pieces);
        }
    }
    CHECK(lost > 5);
    for (i = 0; i < 2; i++) if (open[i]) fax_end(&s, open[i], 1, V90MFAX_LOST);
    while (fax_nth(&s, 0)) { uint32_t d = fax_nth(&s, 0)->id; CHECK_EQ_I(fax_delete(&s, d), 0); }
    CHECK_EQ_I(s.free, s.pieces);
}

int main(int argc, char **argv)
{
    budget(); spare(); keep(); full(); places(); rows(); tiff(argc > 1 ? argv[1] : NULL); any();
    free(dec);
    T_REPORT("test_faxstore");
}
