/* Fuzz target: the HTTP server of the pages (httpd.c) on one request from
 * the LAN, through its public entry: a connection adopted from one end of
 * a socketpair, the input written into the other, httpd_poll until it has
 * answered or its time is up. The request parser, the headers, the login
 * (cookie and Basic), the origin checks, the form decoding of every
 * settings page, the login and VPN posts and the query strings all see
 * the octets as a browser on the LAN could send them.
 *
 * The first octet sets up the server: bit 0 an admin password ("secret";
 * "Authorization: Basic YWRtaW46c2VjcmV0" passes), bit 1 a save callback,
 * bit 2 the VPN profile, the log, the boards and the firmware helpers,
 * bit 3 a second port and the dial-out line, bit 4 call recordings. The
 * rest is the request. Test side only. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "httpd.h"

static httpd_t H;
static cfg_t C, C0;
static status_t S, S2, F;
static int ready;

static int save(void *ctx, const cfg_t *c) { (void)ctx; return c->n_users == 3; }
static int vpn(void *ctx, const char *p, size_t len) { (void)ctx; (void)p; (void)len; return 0; }
static int diag(void *ctx, char *buf, size_t cap)
{
    (void)ctx;
    return snprintf(buf, cap, "Jan  1 00:00:01 v90d: port 1: <call> & 33600 bit/s\n");
}
static size_t bbs(void *ctx, const char *q, int skip, int max, char *buf, size_t cap, int *shown, int *left)
{
    int n;
    (void)ctx; (void)skip;
    n = snprintf(buf, cap, "<tr><td>%.20s</td></tr>", q ? q : "");
    *shown = max > 0 ? 1 : 0;
    *left = 3;
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
static int fw_text(void *ctx, int which, char *buf, size_t cap)
{
    (void)ctx;
    return snprintf(buf, cap, which == HTTPD_FW_WHERE ? "running=1\nupdate_avail=0.9.9\n" : "idle\n");
}
static const char *fw_take(void *ctx, int what, int fd, const char *early, size_t early_len, size_t cl, const char *ctype)
{
    (void)ctx; (void)what; (void)fd; (void)early; (void)early_len; (void)cl; (void)ctype;
    return "busy";
}
static const char *fw_install(void *ctx) { (void)ctx; return "busy"; }
static uint8_t audio[3000];
static const uint8_t *full_audio(int port, uint32_t number, size_t *len, int *truncated)
{
    if (port != 1 || number != 7) return NULL;
    *len = sizeof audio;
    *truncated = 0;
    return audio;
}
static const char *recording(int port, uint32_t number, const char *dest, size_t len, uint32_t now)
{
    (void)now; (void)len;
    if (port != 1 || number != 7) return NULL;
    return dest ? "Queued." : "https://example.org";
}

static void setup(void)
{
    st_call_t call;
    unsigned i;
    cfg_default(&C0);
    C0.n_users = 2;
    strcpy(C0.users[0].name, "alice"); strcpy(C0.users[0].secret, "wonderland");
    strcpy(C0.users[1].name, "bob");   strcpy(C0.users[1].secret, "hunter2");
    status_init(&S); status_init(&S2); status_init(&F);
    S.line = ST_LINE_CONNECTED; S.modulation = ST_MOD_V90;
    S.down_bps = 50666; S.up_bps = 28800;
    strcpy(S.peer_name, "alice");
    for (i = 0; i < 8; i++) {
        memset(&call, 0, sizeof call);
        call.start_time = 1700000000u + i;
        call.duration_s = 60;
        status_add_call(&S, &call);
        status_add_call(&F, &call);
    }
    ready = 1;
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static char resp[HTTPD_TX_MAX + 4096];
    uint32_t now = 1000;
    unsigned opt;
    int sv[2], i;
    size_t off = 0;

    if (!ready) setup();
    if (n < 1) return 0;
    opt = d[0];
    d++; n--;
    C = C0;
    if (opt & 1) strcpy(C.admin_password, "secret");
    httpd_init(&H, &C, &S);
    if (opt & 2) httpd_on_save(&H, save, NULL);
    if (opt & 4) {
        httpd_fw_t fw;
        memset(&fw, 0, sizeof fw);
        fw.version = "0.9.0"; fw.text = fw_text; fw.take = fw_take; fw.install = fw_install;
        httpd_on_vpn(&H, vpn, NULL);
        httpd_on_diag(&H, diag, NULL);
        httpd_on_bbs(&H, bbs, NULL);
        httpd_on_firmware(&H, &fw);
    }
    if (opt & 8) { httpd_status2(&H, &S2); httpd_status_fxo(&H, &F); }
    if (opt & 16) { H.full_audio = full_audio; H.recording = recording; C.diag_full = 1; }

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { perror("socketpair"); abort(); }
    fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
    if (httpd_adopt_from(&H, sv[1], 0xc0a80105u, now) < 0) { close(sv[0]); return 0; }
    /* the request, as far as the socket takes it, the server reading as it comes */
    for (i = 0; i < 400 && off < n; i++) {
        ssize_t w = send(sv[0], d + off, n - off, MSG_NOSIGNAL);
        if (w > 0) off += (size_t)w;
        httpd_poll(&H, now++);
        while (recv(sv[0], resp, sizeof resp, 0) > 0)
            ;
    }
    /* the answer, and a wait past the deadlines for a request left unfinished */
    for (i = 0; i < 40 && httpd_active(&H); i++) {
        httpd_poll(&H, now);
        while (recv(sv[0], resp, sizeof resp, 0) > 0)
            ;
        now += i < 20 ? 1 : HTTPD_RX_TIMEOUT_MS;
    }
    close(sv[0]);
    httpd_close(&H);
    return 0;
}
