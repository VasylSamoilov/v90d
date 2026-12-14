/* The daemon's log output (logf_ in main.c). On the box stderr is the serial
 * console, a tty that drains at 115200 baud; a burst of lines there must not
 * stall the 10 ms loop that carries both calls. On a tty each line goes in
 * one non-blocking write, and a line that does not fit is dropped and
 * counted (it is still in the log ring that GET /log serves). Anything else
 * (a pipe, a file) is written as before, every byte. */
#ifndef V90D_LOGOUT_H
#define V90D_LOGOUT_H
#include <stddef.h>

typedef struct {
    int fd;                 /* where lines go; -1 for nowhere */
    int own;                /* 1: fd is our own non-blocking open, close it */
    unsigned long dropped;  /* lines not written in full */
} logout_t;

void logout_open(logout_t *o, int fd);
void logout_write(logout_t *o, const char *s, size_t n);
void logout_close(logout_t *o);

#endif
