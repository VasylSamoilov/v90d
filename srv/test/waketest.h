/* For the tests of the daemon's services: a step of its loop for one of them.
 * The service is called only when its X_wait() (cfg/wake.h) says so, so that
 * a wait that leaves something out shows as work that is not done. */
#ifndef V90D_WAKETEST_H
#define V90D_WAKETEST_H
#include <poll.h>
#include "wake.h"

/* w: kept by the caller from step to step, zero at first. 1: call the
 * service now, and it is asked again in the next step */
static int wake_step(wake_t *w, void (*wait)(wake_t *w), uint32_t now)
{
    struct pollfd p[WAKE_FDS];
    uint32_t due;
    int timed, i;
    if (!w->timed) { w->n = 0; wait(w); }       /* as after the last step's call, in its time */
    due = w->due; timed = w->timed;
    w->now = now; w->timed = 0; w->n = 0;
    wait(w);
    if (timed && w->timed) wake_at(w, due);
    for (i = 0; i < w->n; i++) { p[i].fd = w->fd[i].fd; p[i].events = w->fd[i].events; p[i].revents = 0; }
    if (!(w->timed && (int32_t)(now - w->due) >= 0) && !(w->n && poll(p, (nfds_t)w->n, 0) > 0)) return 0;
    w->timed = 0;
    return 1;
}
#endif
