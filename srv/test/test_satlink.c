/* Tests for the match server's side of a Saturn call (srv/satlink.c): asked
 * again and again while a player waits, and told when it waits no more. A
 * shell command stands in for the server (satlink_set_match). */
#define _GNU_SOURCE
#include "../satlink.c"
#include <stdarg.h>
#include <time.h>
#include "test.h"

srv_t S[PORTS];
int n_ports = 1;
const char *lan_if = "lo", *spec_dir = "/tmp";
int tun_fd[PORTS] = { -1, -1 }, net_dirty;
char tun_name[PORTS][16];
static char last[256];
void logf_(int level, const char *fmt, ...)
{
    va_list a;
    (void)level;
    va_start(a, fmt); vsnprintf(last, sizeof last, fmt, a); va_end(a);
}
static void nap(void) { struct timespec t = { 0, 5 * 1000000L }; nanosleep(&t, NULL); }

int main(void)
{
    char log[] = "/tmp/v90d-match-XXXXXX", cmd[96], b[64];
    int fd = mkstemp(log), i, asked = 0, bye = 0;
    struct sat_link *l = &sl[0];
    uint32_t now;
    cfg_t c;
    FILE *f;

    CHECK(fd >= 0); if (fd >= 0) close(fd);
    snprintf(cmd, sizeof cmd, "echo $1 $2 >> %s", log);
    cfg_default(&c); srv_init(&S[0], &c, 1, 0, 0);
    satlink_init(); satlink_set_match(cmd);

    /* a player waiting, its public address known */
    l->st = SL_MM_QUERY; l->mm_wait = 1; strcpy(l->game, "DR");
    l->pub = 0x08080808u; l->pub_port = 5000;
    l->udp = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    for (now = 1000; now < SL_WAIT_MS + 10000u && l->st == SL_MM_QUERY; now += 1000) { sl_mm_query(0, now); nap(); }
    CHECK_EQ_I(l->st, SL_OVER);
    CHECK(strstr(last, "nobody was paired") != NULL);
    for (i = 0; i < 200 && job_poll(&bye_job[0]) == JOB_RUNNING; i++) nap();
    job_reap();
    f = fopen(log, "r");
    while (f && fgets(b, sizeof b, f)) { asked++; if (strcmp(b, "timeout DR\n") == 0) bye++; }
    if (f) fclose(f);
    CHECK(asked > 10);
    CHECK_EQ_I(bye, 1);
    unlink(log);

    /* only a player on the internet is a player */
    CHECK(sl_peer_ok(0x08080404u, l->pub) && !sl_peer_ok(l->pub, l->pub));
    CHECK(!sl_peer_ok(0xC0A80102u, l->pub) && !sl_peer_ok(0x7F000001u, l->pub) && !sl_peer_ok(0xC6336407u, l->pub) && !sl_peer_ok(0, l->pub));
    T_REPORT("satlink");
}
