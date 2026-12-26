/* The rev-C ProSLIC receive band filter (the part's TX path, line to PCM),
 * RAM words 518..530. The Si3217x and Si3226x share the rev-C RAM map, so one
 * set of coefficients serves every v90d board: the Grandstream line driver
 * writes them through its sysfs attribute (srv/wideband.c), the OBi200 through
 * the ProSLIC driver (fw/drv/slic.c). This is the one copy; see HARDWARE.md. */
#ifndef V90D_RXBAND_H
#define V90D_RXBAND_H
#include <stdint.h>

#define RXBAND_WORDS 13
#define RXBAND_BASE  518u       /* TXACIIR_B0_1, the first of the 13 words */

/* [0] standard, the edge at 3400 Hz (the value the part has after its reset);
 * [1] wide, the edge at 3800 Hz. Fifth order at 16 kHz, 29-bit two's
 * complement (2^27 is 1.0), band gain one half. */
extern const uint32_t rxband_filter[2][RXBAND_WORDS];

#endif
