/* See rxband.h. The one copy of the rev-C ProSLIC receive band filter. */
#include "rxband.h"

const uint32_t rxband_filter[2][RXBAND_WORDS] = {
    /* standard: 0.5 dB down at 3450 Hz, 6 dB at 3750 Hz, 15 dB at 4000 Hz */
    { 0x03538E80, 0x03538E80, 0x01AA9100, 0x0216D100, 0x02505400, 0x0216D100, 0x02CB8100, 0x1D7FA500,
      0x02CD9B00, 0x01276D00, 0x02CD9B00, 0x02335300, 0x19D5F700 },
    /* wide: flat to 3750 Hz, 0.7 dB down at 3900 Hz, 2.6 dB at 4000 Hz, 12 dB at 4250 Hz */
    { 0x033B9A00, 0x033B9A00, 0x01E09200, 0x02598800, 0x02D50D80, 0x02598800, 0x02133180, 0x1CFC0400,
      0x0321C180, 0x01DBF300, 0x0321C180, 0x002C5800, 0x1973A180 },
};
