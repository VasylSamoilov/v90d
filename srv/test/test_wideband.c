/* srv/wideband.c: the receive-filter policy, with no I/O. The point under
 * test is the safety rule: a part whose current coefficients match neither
 * known set (an unknown chip or tuning) is left as it is, never overwritten. */
#include <stdint.h>
#include <stdarg.h>
#include "test.h"
#include "wideband.h"

/* wideband.c calls logf_ on its I/O paths; the policy under test does not,
 * but the linked object still needs the symbol. */
void logf_(int level, const char *fmt, ...) { (void)level; (void)fmt; }

int main(void)
{
    uint32_t w[WIDEBAND_WORDS];
    int i;

    /* the two factory-known sets each classify as themselves */
    CHECK_EQ_I(wideband_match(wideband_set(0)), 0);
    CHECK_EQ_I(wideband_match(wideband_set(1)), 1);

    /* the top three bits are not part of the 29-bit coefficient: ignored */
    for (i = 0; i < WIDEBAND_WORDS; i++) w[i] = wideband_set(0)[i] | 0xE0000000u;
    CHECK_EQ_I(wideband_match(w), 0);

    /* one coefficient off by one bit puts the readback in neither set */
    for (i = 0; i < WIDEBAND_WORDS; i++) w[i] = wideband_set(1)[i];
    w[5] ^= 1u;
    CHECK_EQ_I(wideband_match(w), -1);

    /* write only to move a RECOGNIZED part to a different set */
    CHECK_EQ_I(wideband_should_write(0, 1), 1);   /* standard -> wide */
    CHECK_EQ_I(wideband_should_write(1, 0), 1);   /* wide -> standard */
    CHECK_EQ_I(wideband_should_write(1, 1), 0);   /* already at target */
    CHECK_EQ_I(wideband_should_write(0, 0), 0);
    CHECK_EQ_I(wideband_should_write(-1, 1), 0);  /* unrecognized: leave it */
    CHECK_EQ_I(wideband_should_write(-1, 0), 0);  /* unrecognized: leave it */

    T_REPORT("wideband");
}
