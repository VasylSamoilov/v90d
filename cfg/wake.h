/* What a service of the daemon waits for. Each service has two functions:
 * X_poll() does what there is to do and never waits, and X_wait() says when
 * it is to be called next: when a descriptor is ready, at a time, or, if it
 * says nothing, not at all. The daemon's loop (srv/main.c) asks after each
 * run, and again when something outside the service may have changed the
 * answer (a setting, the state of a line, a web request).
 *
 * X_wait() only looks: it changes nothing and makes no system call. Times
 * are the loop's milliseconds, which wrap; one is at most 24 days ahead. */
#ifndef V90D_WAKE_H
#define V90D_WAKE_H
#include <stdint.h>

#define WAKE_FDS      8
#define WAKE_BLOCK_MS 10u       /* the loop's step: a block of a line */
#define WAKE_CHILD_MS 100u      /* how often a child process is asked whether it has ended */

typedef struct {
    uint32_t now;               /* set before X_wait() is called */
    uint32_t due;               /* valid with timed */
    int      timed;
    int      n;
    struct { int fd; short events; } fd[WAKE_FDS];   /* events as for poll() */
} wake_t;

/* called at t, or at once when t has passed; the earliest time counts */
static inline void wake_at(wake_t *w, uint32_t t)
{
    if ((int32_t)(t - w->now) < 0) t = w->now;
    if (!w->timed || (int32_t)(t - w->due) < 0) w->due = t;
    w->timed = 1;
}
static inline void wake_in(wake_t *w, uint32_t ms) { wake_at(w, w->now + ms); }

/* called when fd is ready; with more descriptors than fit, every block */
static inline void wake_fd(wake_t *w, int fd, short events)
{
    if (fd < 0) return;
    if (w->n == WAKE_FDS) { wake_in(w, WAKE_BLOCK_MS); return; }
    w->fd[w->n].fd = fd;
    w->fd[w->n++].events = events;
}

#endif
