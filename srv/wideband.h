/* The line chip's band filter from the line (Si3217x and Si3226x RAM 518 to
 * 530): as the part has it after its reset, with the edge at 3400 Hz, or with
 * the edge at 3800 Hz, for the switch wide_band. The filter to the line stays
 * at 3400 Hz: with more of our signal near 4000 Hz some callers miss V.92's
 * Sd, depending on the phase of their sampling. Written through the line
 * driver's slic / slic2 attribute, a word at a time, only while every line is
 * on hook. It runs in the loop that carries the audio and never waits: a
 * call asks for a word, a later one takes the answer. Daemon only. */
#ifndef V90D_WIDEBAND_H
#define V90D_WIDEBAND_H
#include <stdint.h>
#include "wake.h"
/* one word a call; want: 1 for the wide filter; idle: every line on hook */
void wideband_poll(int port, int want, int idle, uint32_t now_ms);
void wideband_wait(int port, int want, int idle, wake_t *w);
/* tests: the attribute file of a port instead of the driver's */
void wideband_set_path(int port, const char *path);

/* The policy, no I/O (wideband.c owns the coefficient table and shares it
 * with the OBi line driver, which reaches the same rev-C ProSLIC RAM a
 * different way). WIDEBAND_WORDS words at RAM 518 make one filter set. */
#define WIDEBAND_WORDS 13
/* the coefficients of set which: 0 standard (edge 3400 Hz), 1 wide (3800 Hz) */
const uint32_t *wideband_set(int which);
/* which known set the WIDEBAND_WORDS readback words match on their low 29
 * bits: 0 standard, 1 wide, or -1 for neither (an unknown part or tuning) */
int wideband_match(const uint32_t *words);
/* whether to write target over a part whose current set reads as cur: only
 * when cur is a recognized set (>= 0) and differs from target. An
 * unrecognized readback (cur < 0) is left as it is, never overwritten. */
int wideband_should_write(int cur, int target);
#endif
