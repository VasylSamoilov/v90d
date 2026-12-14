/* See sbuf.h. */
#include <string.h>
#include "sbuf.h"

void sb_init(sbuf_t *s, char *buf, size_t cap)
{
    s->p = buf; s->cap = cap; s->len = 0; s->ovf = (cap == 0);
    if (cap) buf[0] = '\0';
}

void sb_putc(sbuf_t *s, char c)
{
    if (s->ovf || s->len + 1 >= s->cap) { s->ovf = 1; return; }
    s->p[s->len++] = c;
}

/* what fits in one copy; else the part that fits (one byte kept for the
 * NUL) and the overflow flag, the same prefix as a character at a time */
void sb_puts(sbuf_t *s, const char *z)
{
    size_t n, room;
    if (s->ovf) return;
    n = strlen(z);
    room = s->len + 1 < s->cap ? s->cap - 1 - s->len : 0;
    if (n > room) { memcpy(s->p + s->len, z, room); s->len += room; s->ovf = 1; return; }
    memcpy(s->p + s->len, z, n);
    s->len += n;
}

void sb_u64(sbuf_t *s, uint64_t v)
{
    char t[20]; int n = 0;
    do { t[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
    while (n) sb_putc(s, t[--n]);
}

void sb_i32(sbuf_t *s, int32_t v)
{
    uint32_t u = (uint32_t)v;
    if (v < 0) { sb_putc(s, '-'); u = 0u - u; }
    sb_u64(s, u);
}

void sb_pad(sbuf_t *s, uint32_t v, int width)
{
    char t[10]; int n = 0;
    while (n < width && n < 10) { t[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; }
    while (n) sb_putc(s, t[--n]);
}

void sb_hex2(sbuf_t *s, unsigned v)
{
    static const char hx[] = "0123456789abcdef";
    sb_putc(s, hx[(v >> 4) & 15u]);
    sb_putc(s, hx[v & 15u]);
}

void sb_fix1(sbuf_t *s, int32_t tenths)
{
    uint32_t u = (uint32_t)tenths;
    if (tenths < 0) { sb_putc(s, '-'); u = 0u - u; }
    sb_u64(s, u / 10u);
    sb_putc(s, '.');
    sb_putc(s, (char)('0' + (int)(u % 10u)));
}

void sb_ip(sbuf_t *s, uint32_t a)
{
    int i;
    for (i = 3; i >= 0; i--) {
        sb_u64(s, (a >> (8 * i)) & 255u);
        if (i) sb_putc(s, '.');
    }
}

void sb_html(sbuf_t *s, const char *z, size_t max, int raw8)
{
    size_t i;
    for (i = 0; i < max && z[i]; i++) {
        unsigned ch = (unsigned char)z[i];
        switch (ch) {
        case '&':  sb_puts(s, "&amp;"); break;
        case '<':  sb_puts(s, "&lt;"); break;
        case '>':  sb_puts(s, "&gt;"); break;
        case '"':  sb_puts(s, "&quot;"); break;
        case '\'': sb_puts(s, "&#39;"); break;
        default:
            if (ch < 0x20 || ch == 0x7f || (ch > 0x7f && !raw8)) { sb_puts(s, "\\x"); sb_hex2(s, ch); }
            else sb_putc(s, (char)ch);
        }
    }
}

int sb_end(sbuf_t *s)
{
    if (s->cap) s->p[s->len] = '\0';
    return s->ovf ? -1 : (int)s->len;
}
