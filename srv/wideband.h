/* The line chip's band filter from the line (Si3217x and Si3226x RAM 518 to
 * 530): as the part has it after its reset, with the edge at 3400 Hz, or with
 * the edge at 3800 Hz, for the switch wide_band. The filter to the line stays
 * at 3400 Hz: with more of our signal near 4000 Hz some callers miss V.92's
 * Sd, depending on the phase of their sampling. Written through the line
 * driver's slic / slic2 attribute, one word a call, only while every line is
 * on hook. Daemon only. */
#ifndef V90D_WIDEBAND_H
#define V90D_WIDEBAND_H
#include <stdint.h>
/* once per block; want: 1 for the wide filter; idle: every line on hook */
void wideband_poll(int port, int want, int idle, uint32_t now_ms);
/* tests: the attribute file of a port instead of the driver's */
void wideband_set_path(int port, const char *path);
#endif
