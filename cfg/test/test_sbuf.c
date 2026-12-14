/* the bounded string builder of sbuf.h (sbuf.c): what fits goes in whole,
 * the first append that does not fit leaves the same clean prefix as
 * appending a character at a time did, and nothing goes in after it */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "sbuf.h"

/* sb_puts as it was: one sb_putc per character */
static void puts_by_char(sbuf_t *s, const char *z)
{
    while (*z && !s->ovf) sb_putc(s, *z++);
}

static int same(const sbuf_t *a, const char *abuf, const sbuf_t *b, const char *bbuf)
{
    return a->len == b->len && a->ovf == b->ovf && memcmp(abuf, bbuf, a->len) == 0;
}

int main(void)
{
    static const char *const parts[] = { "", "a", "<td>", "0123456789", "a longer piece of a page, some forty" };
    char a[64], b[64], t[16];
    sbuf_t s, r;
    unsigned seed = 1;
    int cap, round, i, ok = 1;

    /* exactly full: cap - 1 characters and the NUL */
    sb_init(&s, a, 5);
    sb_puts(&s, "abcd");
    CHECK(!s.ovf && s.len == 4);
    CHECK_EQ_I(sb_end(&s), 4); CHECK(strcmp(a, "abcd") == 0);
    sb_puts(&s, "");                            /* nothing more: still not over */
    CHECK(!s.ovf);
    sb_puts(&s, "e");
    CHECK(s.ovf && s.len == 4);
    CHECK_EQ_I(sb_end(&s), -1); CHECK(strcmp(a, "abcd") == 0);

    /* one too many: the prefix that fits, then nothing */
    sb_init(&s, a, 5);
    sb_puts(&s, "ab");
    sb_puts(&s, "cdef");
    CHECK(s.ovf && s.len == 4);
    sb_puts(&s, "g"); sb_putc(&s, 'h'); sb_u64(&s, 7);
    CHECK_EQ_I(sb_end(&s), -1); CHECK(strcmp(a, "abcd") == 0);

    /* no room at all */
    sb_init(&s, a, 0);
    CHECK(s.ovf);
    sb_puts(&s, "x");
    CHECK_EQ_I(sb_end(&s), -1);
    sb_init(&s, a, 1);
    sb_puts(&s, "x");
    CHECK_EQ_I(sb_end(&s), -1); CHECK(a[0] == '\0');

    /* random runs of appends into every size of buffer, against the old way */
    for (cap = 0; cap <= (int)sizeof a; cap++) {
        for (round = 0; round < 50; round++) {
            sb_init(&s, a, (size_t)cap);
            sb_init(&r, b, (size_t)cap);
            for (i = 0; i < 6; i++) {
                const char *z;
                seed = seed * 1103515245u + 12345u;
                z = parts[(seed >> 16) % (sizeof parts / sizeof parts[0])];
                sb_puts(&s, z);
                puts_by_char(&r, z);
                if (!same(&s, a, &r, b)) ok = 0;
            }
            if (sb_end(&s) != sb_end(&r)) ok = 0;
            if (cap && strcmp(a, b) != 0) ok = 0;
        }
    }
    CHECK(ok);

    /* the number and text helpers */
    sb_init(&s, a, sizeof a);
    sb_u64(&s, 18446744073709551615u); sb_putc(&s, ' ');
    sb_i32(&s, -2147483647 - 1); sb_putc(&s, ' ');
    sb_pad(&s, 42, 5); sb_putc(&s, ' ');
    sb_hex2(&s, 0xa7); sb_putc(&s, ' ');
    sb_fix1(&s, -5); sb_putc(&s, ' ');
    sb_ip(&s, 0xc0a80102u);
    CHECK_EQ_I(sb_end(&s), (long)strlen(a));
    CHECK(strcmp(a, "18446744073709551615 -2147483648 00042 a7 -0.5 192.168.1.2") == 0);
    sb_init(&s, a, sizeof a);
    sb_html(&s, "<a href='x'>&\"\x01\xc3\xa9", 64, 0);
    CHECK(strcmp((sb_end(&s), a), "&lt;a href=&#39;x&#39;&gt;&amp;&quot;\\x01\\xc3\\xa9") == 0);
    sb_init(&s, a, sizeof a);
    sb_html(&s, "\xc3\xa9t\xc3\xa9", 4, 1);
    CHECK(strcmp((sb_end(&s), a), "\xc3\xa9t\xc3") == 0);
    sb_init(&s, t, sizeof t);
    sb_html(&s, "<<<<", 64, 0);                 /* an entity cut short where it no longer fits */
    CHECK_EQ_I(sb_end(&s), -1); CHECK(strcmp(t, "&lt;&lt;&lt;&lt") == 0);
    T_REPORT("test_sbuf");
}
