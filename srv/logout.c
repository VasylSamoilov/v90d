/* The daemon's log output: see logout.h. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "logout.h"

void logout_open(logout_t *o, int fd)
{
    char path[32];
    int nb;
    o->fd = fd; o->own = 0; o->dropped = 0;
    if (fd < 0 || !isatty(fd)) return;
    /* A file description of our own for the tty, opened non-blocking. Setting
     * O_NONBLOCK on fd itself would change the description we share with rcS
     * and every other writer of the console. If the reopen fails, the old
     * blocking behaviour stays: worse latency, no lost lines. */
    snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
    nb = open(path, O_WRONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (nb >= 0) { o->fd = nb; o->own = 1; }
}

void logout_write(logout_t *o, const char *s, size_t n)
{
    ssize_t w;
    if (o->fd < 0) { o->dropped++; return; }
    if (!o->own) {                          /* pipe or file: every byte, as fputs did */
        while (n > 0) {
            w = write(o->fd, s, n);
            if (w < 0) { if (errno == EINTR) continue; o->dropped++; return; }
            s += w; n -= (size_t)w;
        }
        return;
    }
    do w = write(o->fd, s, n); while (w < 0 && errno == EINTR);
    if (w != (ssize_t)n) o->dropped++;      /* full (EAGAIN) or a short write: the ring has it */
}

void logout_close(logout_t *o)
{
    if (o->own && o->fd >= 0) close(o->fd);
    o->fd = -1; o->own = 0;
}
