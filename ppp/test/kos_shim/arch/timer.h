/* KOS shim (test only): the harness's simulated clock */
#ifndef KOS_SHIM_TIMER_H
#define KOS_SHIM_TIMER_H
#include <stdint.h>
uint64_t timer_ms_gettime64(void);
#endif
