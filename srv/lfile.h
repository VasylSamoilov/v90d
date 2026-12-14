/* A list file the daemon reads (the boards, srv/bbslink.c and termsvc.c),
 * plainly or, when its name ends in ".gz", through zcat. The image keeps
 * its list of boards gzipped (/etc/v90d.bbs.gz, fw/mkinitramfs.sh): the
 * initramfs is RAM, and the list is a third of its size so. It is never
 * unpacked to a file: zcat runs as a job (job.h, at normal priority) and
 * the daemon reads its output from a pipe, a piece per block as it reads
 * any list, so a call's loop never waits for the whole of it. Daemon and
 * tests; Linux. No allocation but lfile_serial's, in a child. */
#ifndef V90D_SRV_LFILE_H
#define V90D_SRV_LFILE_H
#include <stdint.h>
#include "job.h"

typedef struct {
    int   fd;               /* what to read, -1 = not open */
    job_t job;              /* zcat, for a .gz; pid 0 otherwise */
} lfile_t;

/* An empty one (fd -1), for a lfile_t that may be closed before it was
 * ever opened. */
void lfile_init(lfile_t *f);
/* Open path for reading: f->fd, or -1 when there is no such file (or zcat
 * cannot be started). nonblock: the descriptor is non-blocking (a read
 * says EAGAIN until zcat has more). Its end of file is the list's end; a
 * .gz that is not gzip reads as nothing. */
int  lfile_open(lfile_t *f, const char *path, int nonblock);
/* Closed, and zcat stopped and reaped if it still runs; f->fd -1 again. */
void lfile_close(lfile_t *f);
/* bbs_serial (bbssig.h) of the whole of the list at path: its serial, 0
 * when it has none or cannot be read. Reads the file to its end, waiting:
 * for a child of the daemon (the fetch), never its loop. Allocates the
 * buffer that bbs_serial_file would. */
uint64_t lfile_serial(const char *path);

#endif
