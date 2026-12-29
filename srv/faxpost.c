/* See faxpost.h. Ours; written for this project. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "daemon.h"
#include "job.h"
#include "diagsvc.h"
#include "faxpost.h"

static struct {
    char url[CFG_DIAG_URL_MAX + 1], user[CFG_SECRET_MAX + 1], secret[CFG_SECRET_MAX + 1];
    char host[CFG_DIAG_URL_MAX + 1];
    const char *path;                   /* in url */
    unsigned port;
    int kind;                           /* CFG_URL_*, -1: nowhere */
} to = { .kind = -1 };

static job_t    job;
static uint32_t cur;                    /* the fax under way, or the next one; 0 none */
static int      in = -1, out = -1, err = -1;    /* the program's; -1 closed */
static char     head[1536], tail[48];
static size_t   head_n, file_n, tail_n, off;    /* off: of the three together */
static char     reply[16], line[160];   /* the answer's beginning; the last line of standard error */
static size_t   reply_n, line_n;
static uint32_t moved_ms, next_ms;
static int      tries;
static char     why[160];               /* the last failure, */
static uint32_t why_id;                 /* of this fax */

static const uint32_t box_waits[5] = { FAXPOST_FIRST_MS, 60000u, 120000u, 900000u, FAXPOST_STALL_MS };
static const uint32_t *waits = box_waits;
static const char *client = "/proc/self/exe", *ftpput = "ftpput";
void faxpost_set_test(const char *c, const char *f, const uint32_t w[5])
{
    client = c ? c : "/proc/self/exe"; ftpput = f ? f : "ftpput"; waits = w ? w : box_waits;
}

static void shut(int *fd) { if (*fd >= 0) close(*fd); *fd = -1; }

/* the program first, then its input: ftpput takes an input that ends for
 * the end of the file */
static void end_job(faxstore_t *s)
{
    job_drop(&job);
    shut(&in); shut(&out); shut(&err);
    if (s && s->busy) { s->busy = 0; s->seq++; }
}

void faxpost_stop(faxstore_t *s) { end_job(s); cur = 0; }

/* ---- what is sent ---- */

static void file_name(const fax_t *f, char *z, size_t cap)
{
    static uint32_t boot;               /* tells the faxes of a box without a clock from those before its restart */
    time_t t = (time_t)f->time;
    struct tm tm;
    if (f->time && gmtime_r(&t, &tm)) {
        snprintf(z, cap, "fax-%04d%02d%02d-%02d%02d%02d-line%d.tif", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec, f->port);
        return;
    }
    if (!boot) {
        int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { if (read(fd, &boot, sizeof boot) != (ssize_t)sizeof boot) boot = 0; close(fd); }
        boot |= 1u;
    }
    snprintf(z, cap, "fax-%08lx-%lu-line%d.tif", (unsigned long)boot, (unsigned long)f->id, f->port);
}

static void base64(char *o, const char *z)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = strlen(z), i;
    for (i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)(uint8_t)z[i] << 16 | (i + 1 < n ? (uint32_t)(uint8_t)z[i + 1] << 8 : 0) | (i + 2 < n ? (uint8_t)z[i + 2] : 0);
        *o++ = abc[v >> 18]; *o++ = abc[v >> 12 & 63];
        *o++ = i + 1 < n ? abc[v >> 6 & 63] : '='; *o++ = i + 2 < n ? abc[v & 63] : '=';
    }
    *o = 0;
}

/* the request around the file; 0, or -1 */
static int request(const fax_t *f, const char *name)
{
    char body[1024], auth[200] = "", when[24] = "", mark[25], from[sizeof f->from];
    uint8_t r[12];
    time_t t = (time_t)f->time;
    struct tm tm;
    int i, n, fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    n = (int)read(fd, r, sizeof r);
    close(fd);
    if (n != (int)sizeof r) return -1;
    snprintf(from, sizeof from, "%s", f->from);
    for (i = 0; from[i]; i++) if (from[i] < ' ' || from[i] > '~') from[i] = '?';
    for (i = 0; i < 12; i++) snprintf(mark + 2 * i, 3, "%02x", r[i]);
    if (f->time && gmtime_r(&t, &tm)) strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", &tm);
#define PART "--%s\r\nContent-Disposition: form-data; name="
    n = snprintf(body, sizeof body,
        PART "\"time\"\r\n\r\n%s\r\n" PART "\"line\"\r\n\r\n%d\r\n" PART "\"from\"\r\n\r\n%s\r\n" PART "\"pages\"\r\n\r\n%d\r\n"
        PART "\"speed\"\r\n\r\n%d\r\n" PART "\"ecm\"\r\n\r\n%d\r\n" PART "\"result\"\r\n\r\n%s\r\n"
        PART "\"fax\"; filename=\"%s\"\r\nContent-Type: image/tiff\r\n\r\n",
        mark, when, mark, f->port, mark, from, mark, f->n_pages, mark, f->bitrate, mark, f->ecm,
        mark, f->end == V90MFAX_DONE && !(f->flags & (FAX_CUT | FAX_OVER | FAX_NO_END)) ? "complete" : "incomplete", mark, name);
    if (n < 0 || (size_t)n >= sizeof body) return -1;
    tail_n = (size_t)snprintf(tail, sizeof tail, "\r\n--%s--\r\n", mark);
    if (to.user[0]) {
        char both[2 * CFG_SECRET_MAX + 2];
        snprintf(both, sizeof both, "%s:%s", to.user, to.secret);
        strcpy(auth, "Basic "); base64(auth + 6, both);
    } else if (to.secret[0]) snprintf(auth, sizeof auth, "Bearer %s", to.secret);
    i = snprintf(head, sizeof head,
        "POST %s HTTP/1.1\r\nHost: %s:%u\r\nUser-Agent: v90d\r\n%s%s%sContent-Type: multipart/form-data; boundary=%s\r\n"
        "Content-Length: %lu\r\nConnection: close\r\n\r\n%s",
        to.path, to.host, to.port, auth[0] ? "Authorization: " : "", auth, auth[0] ? "\r\n" : "", mark,
        (unsigned long)((size_t)n + file_n + tail_n), body);
    if (i < 0 || (size_t)i >= sizeof head) return -1;
    head_n = (size_t)i;
    return 0;
}

static int start(faxstore_t *s, const fax_t *f, uint32_t now_ms)
{
    char name[48], file[CFG_DIAG_URL_MAX + 50], port[8];
    const char *argv[12], *prog = client;
    int p[3][2] = { { -1, -1 }, { -1, -1 }, { -1, -1 } }, fds[3], a = 0, i, r = -1;
    file_n = fax_tiff_size(s, f);
    head_n = tail_n = off = reply_n = line_n = 0;
    line[0] = 0;
    file_name(f, name, sizeof name);
    snprintf(port, sizeof port, "%u", to.port);
    if (to.kind == CFG_URL_FTP) {
        size_t n = strlen(to.path + 1);
        prog = ftpput;
        snprintf(file, sizeof file, "%s%s%s", to.path + 1, n && to.path[n] != '/' ? "/" : "", name);
        argv[a++] = "ftpput"; argv[a++] = "-P"; argv[a++] = port;
        if (to.user[0]) { argv[a++] = "-u"; argv[a++] = to.user; argv[a++] = "-p"; argv[a++] = to.secret; }
        argv[a++] = "--"; argv[a++] = to.host; argv[a++] = file; argv[a++] = "-";
    } else {
        if (request(f, name)) return -1;
        argv[a++] = DIAGSVC_CAPUP_NAME;
        if (to.kind == CFG_URL_HTTP) argv[a++] = "-p";
        argv[a++] = to.host; argv[a++] = port;
    }
    argv[a] = NULL;
    for (i = 0; i < 3; i++) if (pipe2(p[i], O_CLOEXEC) < 0) goto done;
    fds[0] = p[0][0]; fds[1] = p[1][1]; fds[2] = p[2][1];
    r = job_spawn(&job, prog, argv, NULL, fds, 3, JOB_PATH | JOB_CLOSE_REST);
done:
    shut(&p[0][0]); shut(&p[1][1]); shut(&p[2][1]);
    if (r) { shut(&p[0][1]); shut(&p[1][0]); shut(&p[2][0]); return -1; }
    in = p[0][1]; out = p[1][0]; err = p[2][0];
    (void)fcntl(in, F_SETFL, O_NONBLOCK); (void)fcntl(out, F_SETFL, O_NONBLOCK); (void)fcntl(err, F_SETFL, O_NONBLOCK);
    s->busy = f->id; s->seq++;
    moved_ms = now_ms;
    logf_(CFG_LOG_INFO, "fax: sending %s to %s", name, to.host);
    return 0;
}

/* ---- while it runs ---- */

static void feed(const faxstore_t *s, const fax_t *f, uint32_t now_ms)
{
    uint8_t b[4096];                    /* as much as a pipe takes at once or not at all */
    int k;
    for (k = 0; k < 4 && in >= 0; k++) {
        const uint8_t *from = b;
        size_t n;
        ssize_t w;
        if (off < head_n) { from = (const uint8_t *)head + off; n = head_n - off; }
        else if (off < head_n + file_n) n = fax_tiff_read(s, f, off - head_n, b, sizeof b);
        else { from = (const uint8_t *)tail + (off - head_n - file_n); n = head_n + file_n + tail_n - off; }
        if (!n) { shut(&in); return; }
        w = write(in, from, n);
        if (w > 0) { off += (size_t)w; moved_ms = now_ms; }
        else if (w < 0 && errno == EINTR) continue;
        else if (w < 0 && errno == EAGAIN) return;
        else { shut(&in); return; }     /* it reads no more: what it says decides */
    }
}

static void listen_to(uint32_t now_ms)
{
    char b[256];
    ssize_t n, i;
    while ((n = read(out, b, sizeof b)) > 0) {
        for (i = 0; i < n && reply_n < sizeof reply - 1; i++) reply[reply_n++] = b[i];
        moved_ms = now_ms;
    }
    reply[reply_n] = 0;
    while ((n = read(err, b, sizeof b)) > 0) {
        for (i = 0; i < n; i++) {
            if (b[i] == '\n') { line_n = 0; continue; }
            if (line_n < sizeof line - 1) { line[line_n++] = b[i] >= ' ' && b[i] <= '~' ? b[i] : '?'; line[line_n] = 0; }
        }
        moved_ms = now_ms;
    }
}

/* for_good: only the owner can change it */
static void failed(faxstore_t *s, const char *what, int for_good, uint32_t now_ms)
{
    snprintf(why, sizeof why, "%s", what);
    why_id = cur;
    if (for_good) {
        fax_flag(s, cur, FAX_FAILED);
        tries = 0; next_ms = now_ms + waits[0];
    } else {
        tries++;
        next_ms = now_ms + waits[tries > 3 ? 3 : tries];
    }
    s->seq++;
    logf_(CFG_LOG_WARN, "fax: not sent: %s", why);
}

static void ended(faxstore_t *s, int r, uint32_t now_ms)
{
    char z[200];
    int code = 0;
    if (to.kind == CFG_URL_FTP) {
        /* "ftpput: unexpected server response to PASS: 530 Login incorrect" */
        const char *t = strstr(line, "server response"), *l = strncmp(line, "ftpput: ", 8) ? line : line + 8;
        if (r == 0) code = 200;
        else {
            if (t && (t = strstr(t, ": ")) != NULL) code = atoi(t + 2);
            if (r == 127) snprintf(z, sizeof z, "ftpput is not there");
            else if (strncmp(l, "write error", 11) == 0) snprintf(z, sizeof z, "the server stopped taking the file: its disk may be full");
            else snprintf(z, sizeof z, "%s", l[0] ? l : "ftpput failed");
            /* 552: the server's disk or the owner's share of it is full */
            failed(s, z, code >= 500 && code <= 599 && code != 552, now_ms);
            return;
        }
    } else if (r == 0 && sscanf(reply, "HTTP/1.%*1d %3d", &code) != 1) {
        failed(s, "the answer is not HTTP", 0, now_ms);
        return;
    } else if (r) {
        failed(s, line[0] ? line : "the client failed", 0, now_ms);
        return;
    }
    if (code < 200 || code > 299) {
        snprintf(z, sizeof z, "the server answered %d", code);
        failed(s, z, code >= 400 && code <= 499 && code != 408 && code != 429, now_ms);
        return;
    }
    fax_flag(s, cur, FAX_POSTED | FAX_FETCHED);
    tries = 0; next_ms = now_ms;
    logf_(CFG_LOG_INFO, "fax: sent to %s", to.host);
}

/* the settings: anything new stops what is under way and begins afresh */
static void configure(const cfg_t *c, faxstore_t *s)
{
    int i;
    if (!strcmp(to.url, c->fax_post_url) && !strcmp(to.user, c->fax_post_user) && !strcmp(to.secret, c->fax_post_secret)) return;
    end_job(s);
    snprintf(to.url, sizeof to.url, "%s", c->fax_post_url);
    snprintf(to.user, sizeof to.user, "%s", c->fax_post_user);
    snprintf(to.secret, sizeof to.secret, "%s", c->fax_post_secret);
    to.kind = cfg_url_parts(to.url, to.host, sizeof to.host, &to.port, &to.path);
    cur = why_id = 0; tries = 0;
    for (i = 0; s && i < FAX_FAXES; i++) s->fax[i].flags &= (uint8_t)~FAX_FAILED;
    if (s) s->seq++;
}

void faxpost_wait(const faxstore_t *s, int lines_free, wake_t *w)
{
    if (!s) return;
    if (job.pid > 0) {
        if (!lines_free) { wake_in(w, 0); return; }
        wake_fd(w, in, POLLOUT); wake_fd(w, out, POLLIN); wake_fd(w, err, POLLIN);
        wake_in(w, WAKE_CHILD_MS);              /* its end, and the time without progress */
    } else if (cur && lines_free) wake_at(w, next_ms);
}

void faxpost_poll(const cfg_t *c, faxstore_t *s, uint32_t now_ms, int lines_free)
{
    const fax_t *f, *first = NULL;
    int i, r;
    configure(c, s);
    if (!s) return;
    if (job.pid > 0) {
        f = fax_by_id(s, cur);
        if (!f || !lines_free) {
            end_job(s);
            next_ms = now_ms + waits[0];
            logf_(CFG_LOG_INFO, "fax: sending stopped, a line is in use");
            return;
        }
        feed(s, f, now_ms);
        listen_to(now_ms);
        r = job_poll(&job);
        if (r != JOB_RUNNING) { listen_to(now_ms); end_job(s); ended(s, r, now_ms); }
        else if (now_ms - moved_ms >= waits[4]) { end_job(s); failed(s, "the server stopped answering", 0, now_ms); }
        return;
    }
    if (to.kind < 0 || !lines_free) return;
    for (i = 0; (f = fax_nth(s, i)) != NULL; i++)
        if (f->state == FAX_KEPT && !(f->flags & (FAX_POSTED | FAX_FAILED))) first = f;
    if (!first) { cur = 0; return; }
    if (cur != first->id) {
        cur = first->id;
        if (!tries) next_ms = now_ms + waits[0];
    }
    if ((int32_t)(now_ms - next_ms) < 0 || !fax_tiff_size(s, first)) return;
    if (start(s, first, now_ms)) failed(s, "the sender could not be started", 0, now_ms);
}

const char *faxpost_state(const fax_t *f, uint32_t now_ms, char *buf, size_t cap)
{
    const char *reason = why_id == f->id ? why : "";
    buf[0] = 0;
    if (f->state != FAX_KEPT) return buf;
    if (f->flags & FAX_POSTED) snprintf(buf, cap, "Sent");
    else if (to.kind < 0) return buf;
    else if (f->flags & FAX_FAILED) snprintf(buf, cap, "Failed%s%s", reason[0] ? ": " : "", reason);
    else if (job.pid > 0 && cur == f->id) snprintf(buf, cap, "Sending");
    else if (reason[0]) {
        int32_t left = (int32_t)(next_ms - now_ms);
        if (left > 0) snprintf(buf, cap, "Waiting, again in %ld min: %s", (long)(left + 59999) / 60000, reason);
        else snprintf(buf, cap, "Waiting: %s", reason);
    } else snprintf(buf, cap, "Waiting to be sent");
    return buf;
}

int faxpost_again(faxstore_t *s, uint32_t id)
{
    fax_t *f = s ? fax_by_id(s, id) : NULL;
    if (!f || f->state != FAX_KEPT || to.kind < 0 || (job.pid > 0 && cur == id)) return -1;
    f->flags &= (uint8_t)~(FAX_POSTED | FAX_FAILED);
    s->seq++;
    if (why_id == id) why_id = 0;
    if (job.pid <= 0) { cur = 0; tries = 0; }
    return 0;
}
