/* See wake.h. */
#include "wake.h"

void wake_at(wake_t *w, uint32_t t)
{
    if ((int32_t)(t - w->now) < 0) t = w->now;
    if (!w->timed || (int32_t)(t - w->due) < 0) w->due = t;
    w->timed = 1;
}

void wake_in(wake_t *w, uint32_t ms) { wake_at(w, w->now + ms); }

void wake_fd(wake_t *w, int fd, short events)
{
    if (fd < 0) return;
    if (w->n == WAKE_FDS) { wake_in(w, WAKE_BLOCK_MS); return; }
    w->fd[w->n].fd = fd;
    w->fd[w->n++].events = events;
}
