/* v90d/cfg - bounded string builder shared by the config writer, the status
 * renderers, the settings form and the HTTP server. Internal header.
 *
 * An sbuf writes into a caller buffer and never past it. One byte is always
 * kept for the terminating NUL. The first append that does not fit sets a
 * sticky overflow flag and nothing more is written, so the buffer holds a
 * clean prefix of the intended text.
 *
 * The functions are in sbuf.c: every program that includes this header
 * links it too. */
#ifndef V90D_CFG_SBUF_H
#define V90D_CFG_SBUF_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char  *p;
    size_t cap;
    size_t len;
    int    ovf;
} sbuf_t;

void sb_init(sbuf_t *s, char *buf, size_t cap);
void sb_putc(sbuf_t *s, char c);
void sb_puts(sbuf_t *s, const char *z);
void sb_u64(sbuf_t *s, uint64_t v);
void sb_i32(sbuf_t *s, int32_t v);
/* v with exactly `width` digits, zero padded (v must fit) */
void sb_pad(sbuf_t *s, uint32_t v, int width);
void sb_hex2(sbuf_t *s, unsigned v);
/* tenths as a decimal with one fraction digit: -145 -> "-14.5", -5 -> "-0.5" */
void sb_fix1(sbuf_t *s, int32_t tenths);
/* IPv4 address in host byte order as a dotted quad */
void sb_ip(sbuf_t *s, uint32_t a);
/* UTC date and time of t (seconds since 1970): 2026-01-31, sep, 23:59:59, tail */
void sb_time(sbuf_t *s, uint32_t t, char sep, const char *tail);
/* Text from outside for an HTML page, element content or a quoted
 * attribute value: at most max octets of z, stopping at NUL. The five
 * special characters become entities, control octets and DEL \xHH. Octets
 * above 126 become \xHH too, so the output is pure ASCII, unless raw8 is
 * set: then they pass (for text the caller knows to be valid UTF-8). */
void sb_html(sbuf_t *s, const char *z, size_t max, int raw8);
/* terminate; length written, or -1 if the text did not fit */
int  sb_end(sbuf_t *s);

#endif
