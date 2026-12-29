/* Ringing and on-hook transmission of one FXS port (slic.h), for the
 * dual-channel Si3226x rev C. The Si3217x has other ring values and is
 * refused.
 *
 * Values: the ring preset for this converter in the public ProSLIC API 7.3.2
 * (si3226x_LCQCUK_constants.c: 20 Hz sine, 100 ohm source), its amplitude
 * and battery scaled to the voltage asked for.
 *
 * A port rings only when the driver is told a ringing voltage. */
#ifndef V90D_FW_SLICRING_H
#define V90D_FW_SLICRING_H
#include "slic.h"

#define SLIC_RING_MIN_V 15
#define SLIC_RING_MAX_V 66      /* peak between the wires, nothing connected: the preset's own, 78 V of battery */
#define SLIC_RING_MAX_MS 2500   /* the longest burst a driver lets through */

enum { SLIC_RING_TRIP = 1, SLIC_RING_FAULT = 2 };   /* slic_ring_poll */
enum { SLIC_E_RING = -6 };      /* not this part, a voltage out of range, or the line is not in a state to ring from */

/* Load the values for ringing with peak_v volts, on hook and not ringing:
 * after slic_init, and again before each burst. The converter's over-voltage
 * limit is not written; when it is above the 86 V of slic_init, or less than
 * 8 V above the battery needed, nothing is loaded. 0, SLIC_E_RING or SLIC_E_BUS. */
int  slic_ring_setup(const ps_bus *b, int family, int peak_v);
/* on: ring, only from a line in service and on hook; until it is turned off
 * the part opens the line by itself on a power or thermal alarm. Off: back
 * to service, unless the part has opened the line.
 * 0, SLIC_E_RING, or SLIC_E_BUS when the part does not take the state. */
int  slic_ring(const ps_bus *b, int on);
/* While ringing, every 10 ms: SLIC_RING_TRIP the phone has answered,
 * SLIC_RING_FAULT an alarm, or the part has left ringing by itself. Either
 * ends in slic_ring(b, 0) by the caller. */
int  slic_ring_poll(const ps_bus *b);
/* The line in service, its audio path open on hook or not. Does nothing
 * (SLIC_E_RING) while it rings or is open. */
int  slic_line_state(const ps_bus *b, int onhook_audio);

#endif
