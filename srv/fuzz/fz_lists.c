/* Fuzz target: the lists the box fetches from the internet: the bulletin
 * boards (bbs.c, bbs_line on each line; bbssig.c, the signature and the
 * serial) and the game revival projects' address list (dclist.c). The
 * first octet says which. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "bbs.h"
#include "bbssig.h"
#include "dclist.h"

static volatile unsigned sink;

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static const uint8_t keys[BBS_SIG_KEYS][32] = {      /* the tests' key, never a real one */
#include "../test/bbskeys_test.h"
    };
    const char *t;
    if (n < 1) return 0;
    t = (const char *)d + 1;
    n--;
    if (d[0] & 1) {
        static nat_rewrite rw[64];
        int k = dclist_parse(t, n, rw, 64);
        if (k > 64) abort();
    } else {
        size_t at = 0;
        uint64_t serial = 0;
        while (at < n) {
            bbs_entry e;
            size_t end = at;
            while (end < n && t[end] != '\n') end++;
            memset(&e, 0, sizeof e);
            if (bbs_line(t + at, end - at, &e) == BBS_LINE_BBS)
                sink += (unsigned)bbs_match(&e, "tele") + e.port + (unsigned)strlen(e.host);
            at = end + 1;
        }
        sink += (unsigned)bbs_sig_check(t, n, keys, BBS_SIG_KEYS, &serial);
        sink += (unsigned)serial + (unsigned)bbs_serial(t, n);
    }
    return 0;
}
