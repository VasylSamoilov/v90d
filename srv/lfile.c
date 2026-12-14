/* See lfile.h. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "lfile.h"
#include "bbssig.h"

void lfile_init(lfile_t *f) { f->fd = -1; f->job.pid = 0; f->job.status = 0; }

static int gzipped(const char *path)
{
    size_t n = strlen(path);
    return n > 3 && strcmp(path + n - 3, ".gz") == 0;
}

int lfile_open(lfile_t *f, const char *path, int nonblock)
{
    struct stat st;
    int pp[2], fds[2];
    lfile_init(f);
    if (!path || !path[0]) return -1;
    if (!gzipped(path)) {
        f->fd = open(path, O_RDONLY | O_CLOEXEC | (nonblock ? O_NONBLOCK : 0));
        return f->fd;
    }
    /* zcat would only say so on its standard error: a list that is not
     * there does not open, as a plain one would not */
    if (stat(path, &st) < 0 || !S_ISREG(st.st_mode)) return -1;
    if (pipe2(pp, O_CLOEXEC) < 0) return -1;
    {
        const char *const argv[] = { "zcat", path, NULL };
        fds[0] = -1; fds[1] = pp[1];                    /* its output into the pipe; its input left as it is */
        if (job_spawn(&f->job, "zcat", argv, NULL, fds, 2, JOB_CLOSE_REST | JOB_PATH) < 0) {
            close(pp[0]); close(pp[1]); lfile_init(f);
            return -1;
        }
    }
    close(pp[1]);                                       /* zcat's end of file is the list's */
    if (nonblock) (void)fcntl(pp[0], F_SETFL, fcntl(pp[0], F_GETFL) | O_NONBLOCK);
    f->fd = pp[0];
    return f->fd;
}

void lfile_close(lfile_t *f)
{
    if (f->fd >= 0) close(f->fd);
    /* done or not, zcat is no longer wanted: it has ended, or would end at
     * its next write to a pipe nobody reads */
    if (f->job.pid > 0) (void)job_kill(&f->job);
    lfile_init(f);
}

uint64_t lfile_serial(const char *path)
{
    lfile_t f;
    char *buf;
    size_t n = 0;
    ssize_t r;
    uint64_t v = 0;
    if (lfile_open(&f, path, 0) < 0) return 0;
    buf = malloc(BBS_SIG_FILE_MAX + 1);
    if (buf) {
        while (n <= BBS_SIG_FILE_MAX && ((r = read(f.fd, buf + n, BBS_SIG_FILE_MAX + 1 - n)) > 0 || (r < 0 && errno == EINTR)))
            if (r > 0) n += (size_t)r;
        if (n <= BBS_SIG_FILE_MAX) v = bbs_serial(buf, n);
        free(buf);
    }
    lfile_close(&f);
    return v;
}
