/* Faxes sent on (srv/faxpost.c). This program stands for ftpput and for the
 * HTTP client, by its argv[0]: it keeps its arguments and its input in
 * files, says what the test told it to and ends as told. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "test.h"
#include "waketest.h"
#include "daemon.h"
#include "faxpost.h"

#define CHECK_EQ_S(a, b) do { \
    const char *a_ = (a), *b_ = (b); int same_ = !strcmp(a_, b_); \
    if (!same_) printf("  '%s', want '%s'\n", a_, b_); \
    CHECK(same_); } while (0)

srv_t S[PORTS];
int   n_ports = 1;
static char logged[8192];
void logf_(int level, const char *fmt, ...)
{
    size_t n = strlen(logged); va_list ap;
    (void)level; va_start(ap, fmt); vsnprintf(logged + n, sizeof logged - n, fmt, ap); va_end(ap);
}

static char dir[] = "/tmp/v90d-faxpost-XXXXXX", argsf[64], bodyf[64];
/* PLAY: "EXIT|STDOUT|STDERR", or "hang" (reads nothing) or "slow" (reads all, then says nothing) */
static int play(int argc, char **argv)
{
    const char *p = getenv("PLAY"), *o, *e; char b[4096]; ssize_t n; int i, fd; FILE *f = fopen(getenv("ARGSF"), "w");
    for (i = 0; i < argc; i++) fprintf(f, "%s\n", argv[i]);
    fclose(f);
    if (!strcmp(p, "hang")) for (;;) pause();
    fd = open(getenv("BODYF"), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    while ((n = read(0, b, sizeof b)) > 0) if (write(fd, b, (size_t)n) != n) return 9;
    close(fd);
    if (!strcmp(p, "slow")) for (;;) pause();
    o = strchr(p, '|') + 1; e = strchr(o, '|') + 1;
    if (write(1, o, (size_t)(e - 1 - o)) < 0 || write(2, e, strlen(e)) < 0) return 9;
    return atoi(p);
}

static char got[400000]; static size_t got_n;
static int slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    got_n = f ? fread(got, 1, sizeof got - 1, f) : 0; got[got_n] = 0;
    if (f) fclose(f);
    unlink(path);
    return f != NULL;
}

static faxstore_t s; static uint8_t mem[1024 * 1024]; static cfg_t c;
static uint32_t now;
static uint32_t put(uint32_t time, size_t octets, v90mfax_end end)
{
    static uint8_t d[4096]; v90mfax_page p; fax_t *f = fax_begin(&s, 1, time); size_t i;
    memset(&p, 0, sizeof p); p.width = 1728; p.xres = 8031; p.yres = 3850;
    for (i = 0; i < sizeof d; i++) d[i] = (uint8_t)(i * 7u);
    if (!f || fax_page_begin(&s, f, &p)) return 0;
    for (; octets; octets -= i) { i = octets < sizeof d ? octets : sizeof d; if (fax_write(&s, f, d, i)) return 0; }
    fax_page_end(&s, f, 1, 100, 0);
    strcpy(f->from, "+1 (555)\r\n../x"); f->bitrate = 9600;
    fax_end(&s, f, 9, end);
    return f->id;
}
static int run_free;
static void post_wait(wake_t *w) { faxpost_wait(&s, run_free, w); }
/* the first step always: something has changed */
static void run(uint32_t ms, int is_free)
{
    static wake_t w; int first = 1;
    struct timespec nap = { 0, 1000000 };
    for (run_free = is_free; ms >= 10; ms -= 10, first = 0) {
        now += 10;
        if (wake_step(&w, post_wait, now) || first) faxpost_poll(&c, &s, now, is_free);
        if (s.busy) nanosleep(&nap, NULL);
    }
}
/* until nothing is under way; 0 when it never began */
static int settle(void)
{
    int i, began = 0;
    for (i = 0; i < 3000 && !(began && !s.busy); i++) { run(10, 1); began |= s.busy != 0; }
    CHECK(!began || i < 3000);
    return began;
}
static const char *state(uint32_t id) { static char b[200]; const fax_t *f = fax_by_id(&s, id); return f ? faxpost_state(f, now, b, sizeof b) : "gone"; }
static int starts(const char *a, const char *b) { return !strncmp(a, b, strlen(b)); }
static unsigned flags(uint32_t id) { return fax_by_id(&s, id)->flags; }

static void where(const char *url, const char *user, const char *secret)
{
    memset(c.fax_post_url, 0, sizeof c.fax_post_url); memset(c.fax_post_user, 0, sizeof c.fax_post_user); memset(c.fax_post_secret, 0, sizeof c.fax_post_secret);
    strcpy(c.fax_post_url, url); strcpy(c.fax_post_user, user); strcpy(c.fax_post_secret, secret);
}

int main(int argc, char **argv)
{
    static const uint32_t w[5] = { 50, 200, 400, 800, 1500 };
    static uint8_t tif[400000]; size_t n; uint32_t a, b; char *z;
    if (getenv("PLAY")) return play(argc, argv);
    (void)signal(SIGPIPE, SIG_IGN);
    CHECK(mkdtemp(dir) != NULL);
    snprintf(argsf, sizeof argsf, "%s/args", dir); snprintf(bodyf, sizeof bodyf, "%s/body", dir);
    setenv("ARGSF", argsf, 1); setenv("BODYF", bodyf, 1);
    faxpost_set_test("/proc/self/exe", "/proc/self/exe", w);
    cfg_default(&c);
    fax_init(&s, mem, sizeof mem, NULL);

    /* nowhere to send to: nothing is started, nothing is said */
    a = put(1767225599u, 200000, V90MFAX_DONE); setenv("PLAY", "0||", 1);
    run(2000, 1); CHECK(!s.busy && access(argsf, F_OK) && !state(a)[0]); CHECK_EQ_I(faxpost_again(&s, a), -1);

    /* FTP: the arguments, the name, the whole file; not while a line is in use */
    where("ftp://nas.example:2121/in/fax", "box", "hush hush");
    run(1000, 0); CHECK(!s.busy && access(argsf, F_OK)); CHECK_EQ_S(state(a), "Waiting to be sent");
    CHECK(settle());
    CHECK(slurp(argsf)); CHECK_EQ_S(got, "ftpput\n-P\n2121\n-u\nbox\n-p\nhush hush\n--\nnas.example\nin/fax/fax-20251231-235959-line1.tif\n-\n");
    n = fax_tiff_read(&s, fax_by_id(&s, a), 0, tif, sizeof tif);
    CHECK(slurp(bodyf) && n > 200000 && got_n == n && !memcmp(got, tif, n));
    CHECK_EQ_S(state(a), "Sent"); CHECK((flags(a) & (FAX_POSTED | FAX_FETCHED)) == (FAX_POSTED | FAX_FETCHED));
    CHECK(!strstr(logged, "hush"));
    run(3000, 1); CHECK(access(argsf, F_OK));                   /* once only */

    /* anonymous, the login's folder, no clock: another name, the same at each try */
    where("ftp://nas.example", "", "");
    b = put(0, 10, V90MFAX_DONE); setenv("PLAY", "1||ftpput: unexpected server response to STOR: 452 No space left\n", 1);
    CHECK(settle()); CHECK(slurp(argsf) && starts(got, "ftpput\n-P\n21\n--\nnas.example\nfax-")); z = strdup(got);
    CHECK(starts(state(b), "Waiting, again in 1 min: unexpected server response to STOR: 452 No space left")); CHECK(!(flags(b) & FAX_FETCHED));
    n = now; CHECK(settle()); CHECK(now - n >= 200 && now - n < 400); CHECK(slurp(argsf) && !strcmp(got, z)); free(z);
    n = now; CHECK(settle()); CHECK(now - n >= 400 && now - n < 700);
    n = now; CHECK(settle()); CHECK(now - n >= 800 && now - n < 1300);
    n = now; CHECK(settle()); CHECK(now - n >= 800 && now - n < 1300);
    setenv("PLAY", "1||ftpput: unexpected server response: 552 Quota\n", 1);
    CHECK(settle()); CHECK(starts(state(b), "Waiting, again in 1 min: "));
    run(2000, 0); CHECK_EQ_S(state(b), "Waiting: unexpected server response: 552 Quota");
    /* a refusal that stays: failed, and nothing more until asked */
    setenv("PLAY", "1||ftpput: unexpected server response to PASS: 530 Login incorrect.\n", 1);
    CHECK(settle()); CHECK_EQ_S(state(b), "Failed: unexpected server response to PASS: 530 Login incorrect.");
    unlink(argsf); run(5000, 1); CHECK(access(argsf, F_OK)); CHECK(!(flags(b) & FAX_FETCHED));
    CHECK_EQ_I(faxpost_again(&s, b), 0); CHECK_EQ_S(state(b), "Waiting to be sent"); setenv("PLAY", "0||", 1); CHECK(settle()); CHECK_EQ_S(state(b), "Sent");

    /* a call: stopped, not a failure, and the whole file again after it */
    setenv("PLAY", "slow", 1); CHECK_EQ_I(faxpost_again(&s, a), 0);
    run(300, 1); CHECK(s.busy == a); CHECK_EQ_S(state(a), "Sending"); CHECK_EQ_I(fax_delete(&s, a), -1); CHECK_EQ_I(faxpost_again(&s, a), -1);
    run(10, 0); CHECK(!s.busy); CHECK_EQ_S(state(a), "Waiting to be sent");
    unlink(bodyf); run(1000, 0); CHECK(access(bodyf, F_OK));
    setenv("PLAY", "0||", 1); CHECK(settle()); CHECK(slurp(bodyf) && got_n > 200000); CHECK_EQ_S(state(a), "Sent");

    /* a server that takes nothing, and one that never answers */
    setenv("PLAY", "hang", 1); CHECK_EQ_I(faxpost_again(&s, a), 0);
    n = now; CHECK(settle()); CHECK(now - n >= 1500 && now - n < 2500);
    CHECK_EQ_S(state(a), "Waiting, again in 1 min: the server stopped answering");
    setenv("PLAY", "slow", 1); CHECK(settle()); CHECK(starts(state(a), "Waiting, again in 1 min: the server stopped answering"));

    /* HTTP: new settings begin at once. The request */
    setenv("PLAY", "0|HTTP/1.1 201 Created\r\n\r\n|", 1);
    where("http://10.0.0.2/up?x=1", "box", "hush");
    CHECK(settle()); CHECK(slurp(argsf)); CHECK_EQ_S(got, "v90capup\n-p\n10.0.0.2\n80\n"); CHECK_EQ_S(state(a), "Sent");
    CHECK(slurp(bodyf) && starts(got, "POST /up?x=1 HTTP/1.1\r\nHost: 10.0.0.2:80\r\n") && strstr(got, "\r\nAuthorization: Basic Ym94Omh1c2g=\r\n"));
    z = strstr(got, "\r\n\r\n"); CHECK(z != NULL);
    if (z) CHECK(strtoul(strstr(got, "Content-Length: ") + 16, NULL, 10) == got_n - (size_t)(z + 4 - got));
    n = fax_tiff_read(&s, fax_by_id(&s, a), 0, tif, sizeof tif);
    z = memmem(got, got_n, "II*", 4); CHECK(z && !memcmp(z, tif, n) && !memcmp(z + n, "\r\n--", 4) && !memcmp(got + got_n - 4, "--\r\n", 4));
    CHECK(strstr(got, "name=\"time\"\r\n\r\n2025-12-31T23:59:59Z\r\n") && strstr(got, "name=\"from\"\r\n\r\n+1 (555)??../x\r\n"));
    CHECK(strstr(got, "name=\"result\"\r\n\r\ncomplete\r\n") && strstr(got, "filename=\"fax-20251231-235959-line1.tif\""));
    a = put(1767225599u, 5, V90MFAX_DONE); fax_by_id(&s, a)->flags |= FAX_NO_END;
    CHECK(settle()); CHECK(slurp(bodyf) && strstr(got, "\r\nincomplete\r\n"));
    where("https://a.example/", "", "tok"); a = put(1767225600u, 5, V90MFAX_LOST);
    CHECK(settle()); CHECK(slurp(argsf)); CHECK_EQ_S(got, "v90capup\na.example\n443\n");
    CHECK(slurp(bodyf) && strstr(got, "\r\nAuthorization: Bearer tok\r\n") && strstr(got, "\r\nincomplete\r\n"));
    CHECK(!strstr(logged, "hush") && !strstr(logged, "tok") && !strstr(logged, "555"));

    /* the answers */
    setenv("PLAY", "0|HTTP/1.1 503 Busy\r\n\r\n|", 1); faxpost_again(&s, a); CHECK(settle()); CHECK(starts(state(a), "Waiting, again in 1 min: the server answered 503"));
    setenv("PLAY", "0|HTTP/1.1 401 No\r\n\r\n|", 1); CHECK(settle()); CHECK_EQ_S(state(a), "Failed: the server answered 401");
    setenv("PLAY", "0|what|", 1); faxpost_again(&s, a); CHECK(settle()); CHECK(strstr(state(a), "the answer is not HTTP") != NULL);
    setenv("PLAY", "4||a.example's certificate: it is for another name\n", 1); CHECK(settle()); CHECK(strstr(state(a), "for another name") != NULL);
    setenv("PLAY", "0|HTTP/1.1 200 OK\r\n\r\n|", 1); CHECK(settle()); CHECK_EQ_S(state(a), "Sent");

    /* a program that is not there; the store that goes while one runs */
    faxpost_set_test("/nonexistent", "/nonexistent", w); where("ftp://nas.example", "", ""); faxpost_again(&s, a);
    CHECK(settle()); CHECK(strstr(state(a), "ftpput is not there") != NULL);
    faxpost_set_test("/proc/self/exe", "/proc/self/exe", w); setenv("PLAY", "hang", 1);
    faxpost_again(&s, a); run(200, 1); CHECK(s.busy == a); faxpost_stop(&s); CHECK(!s.busy);
    faxpost_poll(&c, NULL, now, 1);

    unlink(argsf); unlink(bodyf); CHECK_EQ_I(rmdir(dir), 0);
    T_REPORT("test_faxpost");
}
