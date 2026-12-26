/* The receive band filter, written in user space: the OBi helper (obiline)
 * and the host tests use this; the in-kernel v90line driver does not, so it
 * lives apart from slic.c, which the kernel builds. See slic.h / rxband.h. */
#include "slic.h"
#include "rxband.h"

int slic_rx_band(const ps_bus *b, int wide)
{
    const uint32_t *f = rxband_filter[!!wide];
    unsigned i;
    if (ps_user_mode(b, 1)) return SLIC_E_BUS;
    for (i = 0; i < RXBAND_WORDS; i++)
        if (ps_ram_wr(b, RXBAND_BASE + i, f[i])) return SLIC_E_BUS;
    return 0;
}
