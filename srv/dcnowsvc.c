/* See dcnowsvc.h. */
#define _GNU_SOURCE                     /* pipe2 */
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "dcnowsvc.h"
#include "dcnow.h"
#include "dcprof.h"
#include "job.h"

static const char *prog = "wget";
static struct {
    job_t    job;
    int      fd;                /* the child's output, or -1 */
    int      step;              /* 0 idle, 1 the GET, 2 the POST */
    int      save, outcome;
    uint32_t until;             /* now_ms when it is given up */
    char     url[DCPROF_URL_MAX];
    char     user[DCPROF_USER_MAX + 1], hash[DCPROF_HASH_MAX + 1];
    char     text[4096];        /* the fragment is about 1.3 KB, its head 0.5 */
    size_t   len;
} R = { { 0, 0 }, -1, 0, 0, DCPROF_OK, 0, "", "", "", "", 0 };

void dcnowsvc_set_prog(const char *p) { prog = p; }

static void drain(void)
{
    char junk[256];
    ssize_t r;
    while (R.fd >= 0) {
        if (R.len < sizeof R.text) r = read(R.fd, R.text + R.len, sizeof R.text - R.len);
        else r = read(R.fd, junk, sizeof junk);         /* more than the page can be: dropped */
        if (r <= 0) break;
        if (R.len < sizeof R.text) R.len += (size_t)r;
    }
}

static void finish(int outcome)
{
    if (R.fd >= 0) close(R.fd);
    R.fd = -1; R.step = 0; R.outcome = outcome;
    memset(R.text, 0, sizeof R.text);                   /* tokens */
    R.len = 0;
}

/* the GET (cookie NULL) or the POST of body: 0 once the child runs */
static int run(const char *cookie, const char *body)
{
    char ck[sizeof "Cookie: csrftoken=" + DCPROF_TOKEN_MAX], ref[sizeof "Referer: " + DCPROF_URL_MAX];
    const char *argv[18];
    int pp[2], fds[3], i = 0, r;

    argv[i++] = prog; argv[i++] = "-q"; argv[i++] = "-S"; argv[i++] = "-T"; argv[i++] = "5";
    argv[i++] = "-O"; argv[i++] = "-"; argv[i++] = "-U"; argv[i++] = DCNOW_AGENT;
    if (cookie) {
        strcpy(ck, "Cookie: csrftoken="); strcat(ck, cookie);
        strcpy(ref, "Referer: "); strcat(ref, R.url);
        argv[i++] = "--header"; argv[i++] = ck; argv[i++] = "--header"; argv[i++] = ref;
        argv[i++] = "--post-data"; argv[i++] = body;
    }
    argv[i++] = R.url; argv[i] = NULL;
    if (pipe2(pp, O_CLOEXEC | O_NONBLOCK) < 0) return -1;
    (void)fcntl(pp[1], F_SETFL, 0);                     /* the child writes without hurry */
    fds[0] = -1; fds[1] = fds[2] = pp[1];
    r = job_spawn(&R.job, prog, argv, NULL, fds, 3, strchr(prog, '/') ? 0u : JOB_PATH);
    memset(ck, 0, sizeof ck);
    close(pp[1]);
    if (r < 0) { close(pp[0]); return -1; }
    R.fd = pp[0]; R.len = 0;
    return 0;
}

/* the child is done (its status st): read what it said and go on */
static void step_done(int st)
{
    static dcprof_page_t p;
    drain();
    dcprof_parse(R.text, R.len, &p);
    if (R.step == 1) {
        if (!p.token[0] || !p.cookie[0]) finish(p.status || st == 0 ? DCPROF_BADPAGE : DCPROF_UNREACHABLE);
        else if (!R.save) { memcpy(R.user, p.user, sizeof R.user); finish(DCPROF_OK); }
        else {
            static char body[DCPROF_BODY_MAX];
            close(R.fd); R.fd = -1;
            memset(R.text, 0, sizeof R.text);
            if (dcprof_body(p.token, R.user, R.hash[0] ? R.hash : p.hash, body, sizeof body) < 0 || run(p.cookie, body) < 0)
                finish(DCPROF_UNREACHABLE);
            else R.step = 2;
            memset(body, 0, sizeof body);
        }
    } else {
        finish(p.status == 200 && strcmp(p.user, R.user) == 0 ? DCPROF_OK : p.status ? DCPROF_REFUSED : DCPROF_UNREACHABLE);
    }
    memset(&p, 0, sizeof p);
}

int dcnowsvc_poll(void *ctx, char *user, size_t cap, uint32_t now_ms)
{
    (void)ctx;
    if (R.step) {
        int r;
        drain();
        r = job_poll(&R.job);
        if (r == JOB_RUNNING && (int32_t)(now_ms - R.until) < 0) return DCPROF_RUNNING;
        if (r == JOB_RUNNING) { (void)job_kill(&R.job); finish(DCPROF_TIMEOUT); }
        else step_done(r);
        if (R.step) return DCPROF_RUNNING;
    }
    if (cap) {
        size_t n = strlen(R.user);
        if (n >= cap) n = cap - 1;
        memcpy(user, R.user, n); user[n] = 0;
    }
    return R.outcome;
}

int dcnowsvc_start(void *ctx, const char *box, const char *user, const char *hash, uint32_t now_ms)
{
    if (dcnowsvc_poll(ctx, NULL, 0, now_ms) == DCPROF_RUNNING) return user || R.save ? -1 : 0;
    R.save = user != NULL;
    R.user[0] = R.hash[0] = 0;
    if (user) {
        strncat(R.user, user, DCPROF_USER_MAX);
        strncat(R.hash, hash ? hash : "", DCPROF_HASH_MAX);
    }
    dcprof_url(box, R.url);
    R.until = now_ms + DCPROF_TIME_MS;
    R.outcome = DCPROF_RUNNING;
    if (run(NULL, NULL) < 0) finish(DCPROF_UNREACHABLE);
    else R.step = 1;
    return 0;
}
