/* See dcprof.h. */
#include <string.h>
#include <stdint.h>
#include "dcprof.h"
#include "sbuf.h"
#include "ppp_md5.h"

static int is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

void dcprof_url(const char *box, char *out)
{
    memcpy(out, DCPROF_URL_PREFIX, sizeof DCPROF_URL_PREFIX - 1);
    memcpy(out + sizeof DCPROF_URL_PREFIX - 1, box, 64);
    memcpy(out + sizeof DCPROF_URL_PREFIX - 1 + 64, "/", 2);
}

int dcprof_email_hash(const char *e, size_t n, char out[33])
{
    static const char hx[] = "0123456789abcdef";
    ppp_md5_t m;
    uint8_t d[16];
    size_t i;

    while (n && is_ws(e[0])) { e++; n--; }
    while (n && is_ws(e[n - 1])) n--;
    out[0] = 0;
    if (!n) return 0;
    ppp_md5_init(&m);
    for (i = 0; i < n; i++) {
        uint8_t c = (uint8_t)e[i];
        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
        ppp_md5_update(&m, &c, 1);
    }
    ppp_md5_final(&m, d);
    for (i = 0; i < 16; i++) { out[2 * i] = hx[d[i] >> 4]; out[2 * i + 1] = hx[d[i] & 15]; }
    out[32] = 0;
    return 1;
}

/* a token as the site makes them: letters, digits, - and _, so that it can
 * go into a header line and an argument as it is */
static void put_token(char *dst, const char *s, size_t n)
{
    size_t i;
    dst[0] = 0;
    if (!n || n > DCPROF_TOKEN_MAX) return;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return;
    }
    memcpy(dst, s, n); dst[n] = 0;
}

/* the character reference s[0..n) (from '&' to ';'), or 0 if it is none we read */
static unsigned long reference(const char *s, size_t n)
{
    static const struct { const char *t; char c; } named[] = {
        { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    unsigned long v = 0;
    size_t i, k;
    int hex;

    for (k = 0; k < sizeof named / sizeof named[0]; k++)
        if (strlen(named[k].t) == n && memcmp(s, named[k].t, n) == 0) return (unsigned char)named[k].c;
    if (n < 4 || s[1] != '#') return 0;
    hex = s[2] == 'x' || s[2] == 'X';
    if (n < (size_t)(4 + hex)) return 0;
    for (i = 2 + (size_t)hex; i < n - 1; i++) {
        int d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0'
              : hex && s[i] >= 'a' && s[i] <= 'f' ? s[i] - 'a' + 10
              : hex && s[i] >= 'A' && s[i] <= 'F' ? s[i] - 'A' + 10 : -1;
        if (d < 0) return 0;
        v = v * (hex ? 16u : 10u) + (unsigned)d;
        if (v > 0x10ffff) return 0;
    }
    return v >= 0xd800 && v <= 0xdfff ? 0 : v;
}

/* s[0..n) with its character references decoded (numeric ones as UTF-8)
 * into out of cap octets with the NUL; 0, or -1 (out "") if it does not fit */
static int unescape(const char *s, size_t n, char *out, size_t cap)
{
    size_t i = 0, o = 0;
    while (i < n) {
        unsigned long c = (unsigned char)s[i];
        size_t used = 1, need;
        if (c == '&') {
            const char *semi = memchr(s + i, ';', n - i < 12 ? n - i : 12);
            unsigned long r = semi ? reference(s + i, (size_t)(semi - s - i) + 1) : 0;
            if (r) { c = r; used = (size_t)(semi - s - i) + 1; }
        }
        need = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (o + need >= cap) { out[0] = 0; return -1; }
        if (need == 1) out[o++] = (char)c;
        else {
            static const unsigned char lead[5] = { 0, 0, 0xc0, 0xe0, 0xf0 };
            size_t k;
            out[o] = (char)(lead[need] | (c >> (6 * (need - 1))));
            for (k = 1; k < need; k++) out[o + k] = (char)(0x80 | ((c >> (6 * (need - 1 - k))) & 0x3f));
            o += need;
        }
        i += used;
    }
    out[o] = 0;
    return 0;
}

/* In the attributes of a tag, from p (after its name) to its '>' or e: the
 * value of attribute `want` into *v, *vn (empty for one with no value).
 * 1 when the tag has it. */
static int attr(const char *p, const char *e, const char *want, const char **v, size_t *vn)
{
    size_t wl = strlen(want);
    while (p < e) {
        const char *a, *val;
        size_t an, vl = 0;
        while (p < e && (is_ws(*p) || *p == '/')) p++;
        if (p >= e || *p == '>') return 0;
        for (a = p; p < e && !is_ws(*p) && *p != '/' && *p != '>' && *p != '='; p++) ;
        an = (size_t)(p - a);
        while (p < e && is_ws(*p)) p++;
        val = p;
        if (p < e && *p == '=') {
            for (p++; p < e && is_ws(*p); p++) ;
            if (p < e && (*p == '"' || *p == '\'')) {
                char q = *p++;
                for (val = p; p < e && *p != q; p++) ;
                vl = (size_t)(p - val);
                if (p < e) p++;
            } else {
                for (val = p; p < e && !is_ws(*p) && *p != '>'; p++) ;
                vl = (size_t)(p - val);
            }
        }
        if (an == wl && memcmp(a, want, wl) == 0) { *v = val; *vn = vl; return 1; }
    }
    return 0;
}

static int starts_nocase(const char *s, const char *e, const char *lower)
{
    size_t i, n = strlen(lower);
    if ((size_t)(e - s) < n) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != lower[i]) return 0;
    }
    return 1;
}

void dcprof_parse(const char *t, size_t n, dcprof_page_t *p)
{
    const char *e = t + n, *s, *l;
    unsigned seen = 0;

    memset(p, 0, sizeof *p);
    /* the heads: their lines indented by two spaces */
    for (l = t; l < e; l = s) {
        const char *le = memchr(l, '\n', (size_t)(e - l));
        if (!le) le = e;
        s = le < e ? le + 1 : e;
        if (starts_nocase(l, le, "  http/")) {
            const char *c = memchr(l + 7, ' ', (size_t)(le - l - 7));
            int v = 0, k = 0;
            while (c && c + 1 + k < le && k < 3 && c[1 + k] >= '0' && c[1 + k] <= '9') { v = v * 10 + c[1 + k] - '0'; k++; }
            if (k == 3) p->status = v;
        } else if (!p->cookie[0] && starts_nocase(l, le, "  set-cookie:")) {
            const char *v = l + 13, *ve;
            while (v < le && *v == ' ') v++;
            if (starts_nocase(v, le, "csrftoken=")) {
                for (v += 10, ve = v; ve < le && *ve != ';' && !is_ws(*ve); ve++) ;
                put_token(p->cookie, v, (size_t)(ve - v));
            }
        }
    }
    /* the form's fields */
    for (s = t; s < e && (s = memchr(s, '<', (size_t)(e - s))) != NULL; ) {
        const char *nm, *v;
        size_t nn, vn;
        s++;
        if (!starts_nocase(s, e, "input") || s + 5 >= e || !is_ws(s[5])) continue;
        s += 5;
        if (!attr(s, e, "name", &nm, &nn)) continue;
        if (!attr(s, e, "value", &v, &vn)) vn = 0;
        if (nn == 19 && memcmp(nm, "csrfmiddlewaretoken", 19) == 0 && !(seen & 1)) {
            seen |= 1; put_token(p->token, v, vn);
        } else if (nn == 8 && memcmp(nm, "username", 8) == 0 && !(seen & 2)) {
            seen |= 2; (void)unescape(v, vn, p->user, sizeof p->user);
        } else if (nn == 10 && memcmp(nm, "email_hash", 10) == 0 && !(seen & 4)) {
            seen |= 4; (void)unescape(v, vn, p->hash, sizeof p->hash);
        }
    }
}

/* application/x-www-form-urlencoded, as a browser sends a form */
static void put_enc(sbuf_t *b, const char *s)
{
    static const char hx[] = "0123456789ABCDEF";
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '*')
            sb_putc(b, (char)c);
        else if (c == ' ') sb_putc(b, '+');
        else { sb_putc(b, '%'); sb_putc(b, hx[c >> 4]); sb_putc(b, hx[c & 15]); }
    }
}

int dcprof_body(const char *token, const char *user, const char *hash, char *out, size_t cap)
{
    sbuf_t b;
    sb_init(&b, out, cap);
    sb_puts(&b, "csrfmiddlewaretoken="); put_enc(&b, token);
    sb_puts(&b, "&username="); put_enc(&b, user);
    sb_puts(&b, "&email_hash="); put_enc(&b, hash);
    return sb_end(&b);
}
