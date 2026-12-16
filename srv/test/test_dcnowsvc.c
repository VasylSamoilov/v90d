/* Tests for the Dreamcast Now profile's runner (srv/dcnowsvc.c): a read, a
 * save with a new Gravatar hash and one that keeps the site's, a save the
 * site does not take, an error page, no answer, a site too slow, a second
 * request while one runs. The site is a shell script standing in for wget:
 * it writes the response head on its standard error, indented as wget -S
 * does, and the body on its standard output, and keeps its arguments for
 * the test to read. Synthetic tokens only. Needs /bin/sh, sleep. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include "test.h"
#include "dcnowsvc.h"
#include "dcprof.h"

#define BOX "9941796663f052add3a4db47214b091ff28d4a5eff04494417f9ee32a1cacc3c"
#define URL "http://dreamcast.online/now/configure/" BOX "/"
#define OLDHASH "e746cb70e62e314711a4ecc2a3ca1a98"
#define NEWHASH "0bc83cb571cd1c50ba6f3e8a78ef1346"

static char dir[64], fake[96];

static const char script[] =
    "#!/bin/sh\n"
    "post=0\n"
    "for a; do [ \"$a\" = --post-data ] && post=1; done\n"
    "for a; do printf '%s\\n' \"$a\"; done > \"$DCF_DIR/args$post\"\n"
    "case \"$DCF_MODE\" in\n"
    " none) exit 1 ;;\n"
    " slow) sleep 30; exit 0 ;;\n"
    " e403) printf '  HTTP/1.1 403 Forbidden\\n  Content-Type: text/html\\n' >&2;\n"
    "       echo 'wget: server returned error: HTTP/1.1 403 Forbidden' >&2; exit 1 ;;\n"
    "esac\n"
    "name='Old &amp; Name'\n"
    "[ $post = 1 ] && [ \"$DCF_MODE\" = ok ] && name=\"$DCF_NEW\"\n"
    "printf '  HTTP/1.1 200 OK\\n  set-cookie: csrftoken=CK0123abc; Max-Age=31449600; Path=/; SameSite=Lax\\n  Content-Length: 400\\n' >&2\n"
    "printf '<form method=\"POST\" id=\"configure-form\">\\n'\n"
    "printf '<input type=\"hidden\" name=\"csrfmiddlewaretoken\" value=\"TK-_9z\">\\n'\n"
    "printf '<input type=\"text\" name=\"username\" value=\"%s\" maxlength=\"500\" required id=\"id_username\">\\n' \"$name\"\n"
    "printf '<input type=\"hidden\" name=\"email_hash\" value=\"" OLDHASH "\" id=\"id_email_hash\">\\n'\n"
    "printf '<input type=\"text\" id=\"gravatar-email\" />\\n</form>\\n'\n";

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}
static void nap_ms(long ms) { struct timespec ts = { 0, ms * 1000000L }; nanosleep(&ts, NULL); }

/* polled until it ends (8 s at most), the clock moved on by skew ms */
static int settle(char *user, size_t cap, uint32_t skew)
{
    int i, r = DCPROF_RUNNING;
    for (i = 0; i < 800 && (r = dcnowsvc_poll(NULL, user, cap, now_ms() + skew)) == DCPROF_RUNNING; i++) nap_ms(10);
    return r;
}

/* the arguments the fake wget got for the GET (0) or the POST (1), one a line */
static int args(int post, char *buf, size_t cap)
{
    char path[128];
    FILE *f;
    size_t n;
    snprintf(path, sizeof path, "%s/args%d", dir, post);
    f = fopen(path, "r");
    buf[0] = 0;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

static void forget(void)
{
    char path[128];
    snprintf(path, sizeof path, "%s/args0", dir); unlink(path);
    snprintf(path, sizeof path, "%s/args1", dir); unlink(path);
}

static void test_read(void)
{
    char user[DCPROF_USER_MAX + 1], a[2048];
    forget();
    setenv("DCF_MODE", "ok", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_OK);
    CHECK(strcmp(user, "Old & Name") == 0);
    /* a GET of the profile: head and body on the pipe, a timeout, no post */
    CHECK(args(0, a, sizeof a));
    CHECK(strncmp(a, "-q\n-S\n-T\n5\n-O\n-\n-U\n", 19) == 0);
    CHECK(strstr(a, "\n" URL "\n") != NULL);
    CHECK(strstr(a, "--post-data") == NULL && strstr(a, "Cookie") == NULL);
    CHECK(!args(1, a, sizeof a));
    /* asked again once done: a fresh read, the same answer; a short buffer gets the start */
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, now_ms()), 0);
    CHECK_EQ_I(settle(user, 4, 0), DCPROF_OK);
    CHECK(strcmp(user, "Old") == 0);
}

static void test_save(void)
{
    char user[DCPROF_USER_MAX + 1], a[2048];

    /* a new name and picture: the GET for the tokens, then the POST */
    forget();
    setenv("DCF_MODE", "ok", 1);
    setenv("DCF_NEW", "Sonic &amp; Tails", 1);       /* the site sends it back escaped */
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Sonic & Tails", NEWHASH, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_OK);
    CHECK(strcmp(user, "Sonic & Tails") == 0);
    CHECK(args(0, a, sizeof a) && strstr(a, "--post-data") == NULL);
    CHECK(args(1, a, sizeof a));
    CHECK(strstr(a, "\n--header\nCookie: csrftoken=CK0123abc\n") != NULL);
    CHECK(strstr(a, "\n--header\nReferer: " URL "\n") != NULL);
    CHECK(strstr(a, "\n--post-data\ncsrfmiddlewaretoken=TK-_9z&username=Sonic+%26+Tails&email_hash=" NEWHASH "\n" URL "\n") != NULL);

    /* no new email: the site's own hash goes back */
    forget();
    setenv("DCF_NEW", "Amy", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Amy", "", now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_OK);
    CHECK(args(1, a, sizeof a) && strstr(a, "&username=Amy&email_hash=" OLDHASH "\n") != NULL);

    /* the site answers with the old name: not taken; the name sent is given back */
    forget();
    setenv("DCF_MODE", "refuse", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Knuckles", NEWHASH, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_REFUSED);
    CHECK(strcmp(user, "Knuckles") == 0);
}

static void test_failures(void)
{
    char user[DCPROF_USER_MAX + 1];
    uint32_t t;

    /* an error page: an answer, not the form; a save stops there */
    forget();
    setenv("DCF_MODE", "e403", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_BADPAGE);
    CHECK(user[0] == 0);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Amy", "", now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_BADPAGE);
    {
        char a[64];
        CHECK(!args(1, a, sizeof a));
    }

    /* nothing at all (no name, no route) */
    setenv("DCF_MODE", "none", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_UNREACHABLE);

    /* too slow: running until the time is up, then stopped; while it runs
     * a read joins it and a save is refused */
    setenv("DCF_MODE", "slow", 1);
    t = now_ms();
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, t), 0);
    nap_ms(50);
    CHECK_EQ_I(dcnowsvc_poll(NULL, user, sizeof user, t + DCPROF_TIME_MS - 1), DCPROF_RUNNING);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, t + 100), 0);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Amy", "", t + 100), -1);
    CHECK_EQ_I(dcnowsvc_poll(NULL, user, sizeof user, t + DCPROF_TIME_MS), DCPROF_TIMEOUT);
    CHECK(now_ms() - t < 3000);            /* killed, not waited for */

    /* a save under way refuses a read too */
    t = now_ms();
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Amy", "", t), 0);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, t), -1);
    CHECK_EQ_I(dcnowsvc_poll(NULL, user, sizeof user, t + DCPROF_TIME_MS), DCPROF_TIMEOUT);
    CHECK(strcmp(user, "Amy") == 0);
    /* a stale run is ended by the next start, which then goes ahead */
    t = now_ms();
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, t), 0);
    setenv("DCF_MODE", "ok", 1);
    setenv("DCF_NEW", "Amy", 1);
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, "Amy", "", t + DCPROF_TIME_MS), 0);
    CHECK_EQ_I(settle(user, sizeof user, DCPROF_TIME_MS), DCPROF_OK);

    /* no program to run */
    dcnowsvc_set_prog("/nonexistent/wget");
    CHECK_EQ_I(dcnowsvc_start(NULL, BOX, NULL, NULL, now_ms()), 0);
    CHECK_EQ_I(settle(user, sizeof user, 0), DCPROF_UNREACHABLE);
    dcnowsvc_set_prog(fake);
}

int main(void)
{
    FILE *f;
    strcpy(dir, "/tmp/v90d-dcnowsvc-XXXXXX");
    if (!mkdtemp(dir)) { printf("mkdtemp failed\n"); return 1; }
    snprintf(fake, sizeof fake, "%s/wget", dir);
    f = fopen(fake, "w");
    if (!f) return 1;
    fputs(script, f);
    fclose(f);
    chmod(fake, 0700);
    setenv("DCF_DIR", dir, 1);
    dcnowsvc_set_prog(fake);

    test_read();
    test_save();
    test_failures();

    forget();
    unlink(fake);
    rmdir(dir);
    T_REPORT("test_dcnowsvc");
}
