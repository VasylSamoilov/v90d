/* Exercise the daemon's queue without starting the daemon or polling the network. */
#define main daemon_main
#include "../main.c"
#undef main
#include <assert.h>

int if_mac(const char *dev, uint8_t mac[6])
{
    (void)dev;
    memset(mac, 0, 6);
    return 0;
}

static time_t no_clock(void) { return 0; }
static uint8_t audio[DIAGCAP_BYTES];
static void begin(int consent)
{
    live.diag_auto = consent;
    assert(!diagcap_begin(&rec, S, 0xff));
    rec.automatic = consent;
    diagcap_put(&rec, 1, 2);
    diagcap_cut(&rec, DIAGCAP_CUT_EC);
}
static void finish_retrains(st_end_t reason, unsigned retrains, int reached)
{
    st_call_t call = {0};
    call.end = reason;
    call.neg.valid = 1;
    call.neg.data_reached = reached;
    call.neg.retrains = retrains;
    strcpy(call.dialed, "5551234");
    status_add_call(&S[0].status, &call);
    rec_save(0, 200);
}

static void finish_call(st_end_t reason)
{
    finish_retrains(reason, 0, 0);
}

/* Stand in for the TLS program. No socket or real credential involved. */
static int check_request(int argc, char **argv)
{
    char b[65536] = {0}, *body, *cl, *cursor;
    const char *fields[] = {"serial", "fw", "call", "ended", "diag", "cap"};
    size_t i, len = fread(b, 1, sizeof b - 1, stdin);
    assert(argc == 3 && !strcmp(argv[1], "netstalgia.online") && !strcmp(argv[2], "443"));
    assert(strstr(b, "POST /debug/full-call HTTP/1.1\r\n") == b);
    assert(strstr(b, "\r\nX-Capture-Token: synthetic-full\r\n"));
    assert(strstr(b, "\r\nX-Full-Call-Consent: 1\r\n"));
    body = strstr(b, "\r\n\r\n"); cl = strstr(b, "Content-Length: ");
    assert(body && cl && strtoul(cl + 16, NULL, 10) == len - (size_t)(body + 4 - b));
    cursor = body;
    for (i = 0; i < 6; ++i) {
        char part[48];
        snprintf(part, sizeof part, "name=\"%s\"", fields[i]);
        cursor = strstr(cursor, part);
        assert(cursor);
    }
    assert(strstr(cursor, "filename=\"full-call.cap\"") && strstr(cursor, "\r\n\r\nV90DLIN1"));
    assert(len > 4 && !memcmp(b + len - 4, "--\r\n", 4));
    puts(getenv("REPORT_503") ? "HTTP/1.1 503 Disabled\r\n\r\n" :
         "HTTP/1.1 201 Created\r\n\r\n{\"stored\":\"test.cap\"}");
    return 0;
}

int main(int argc, char **argv)
{
    int i;
    if (!strcmp(argv[0], DIAGSVC_CAPUP_NAME)) return check_request(argc, argv);
    cfg_default(&live);
    S[0].cfg = live;
    status_init(&S[0].status);
    S[0].rec = &rec;
    S[0].rec_call = S[1].rec_call = 1;
    diagcap_init(&rec, audio);
    begin(1);
    finish_call(ST_END_CALLER_HANGUP);
    assert(!saved.port && !diagsvc_pending());
    begin(0);
    live.diag_auto = 1; /* No retroactive consent. */
    finish_call(ST_END_TRAIN_FAILED);
    assert(saved.port == 1 && !diagsvc_pending());
    assert(!rec_request(1, 1, NULL, 0, 220));
    assert(!rec_request(2, 2, NULL, 0, 220));
    assert(!strcmp(rec_request(1, 2, NULL, 0, 220), DIAG_ISP));
    strcpy(live.diag_url, "https://example.org");
    assert(!strncmp(rec_request(1, 2, NULL, 0, 220), "Configure", 9));
    begin(1);
    rec_consent(0);
    rec_consent(1);
    finish_call(ST_END_AUTH_FAILED);
    assert(!diagsvc_pending());
    begin(1);
    for (i = 0; i < DIAGCAP_LOG_LINES + 1; i++)
        modem_event(0, CFG_LOG_DEBUG, "decision %d", i);
    modem_event(1, CFG_LOG_DEBUG, "other line");
    logf_(CFG_LOG_DEBUG, "unrelated credentials");
    finish_call(ST_END_RETRAIN_FAILED);
    assert(saved.automatic && diagsvc_pending());
    assert(strstr(rec_json, "\"submission_mode\":\"automatic\""));
    assert(strstr(rec_json, "\"system_log_truncated\":true"));
    assert(strstr(rec_json, "decision 10") && !strstr(rec_json, "decision 0"));
    assert(!strstr(rec_json, "5551234") && !strstr(rec_json, "other line") && !strstr(rec_json, "credentials"));
    assert(!strncmp(rec_request(1, 4, NULL, 0, 250), "Queued", 6));
    rec_consent(0);
    assert(!diagsvc_pending());
    live.diag_url[0] = 0;
    assert(!rec_request(1, 4, "https://example.org", 19, 250));
    assert(!diagsvc_pending());
    assert(!strncmp(rec_request(1, 4, DIAG_ISP, strlen(DIAG_ISP), 260), "Queued", 6));
    assert(strstr(rec_json, "\"submission_mode\":\"manual\""));
    rec_consent(0);
    assert(diagsvc_pending()); /* A separate manual request. */
    diagsvc_drop();
    begin(0);
    assert(!rec_request(1, 4, DIAG_ISP, strlen(DIAG_ISP), 270));
    finish_call(ST_END_ERROR);
    assert(!strstr(rec_json, "decision 10") && !diagsvc_pending());
    begin(1);
    finish_retrains(ST_END_PPP_CLOSED, 2, 0);
    assert(!saved.port && !diagsvc_pending());
    begin(1);
    finish_retrains(ST_END_LOCAL, 3, 1);
    assert(!saved.port && !diagsvc_pending());
    begin(1);
    finish_retrains(ST_END_PPP_CLOSED, 1, 1);
    assert(!saved.port && !diagsvc_pending());
    begin(1);
    finish_retrains(ST_END_PPP_CLOSED, 5, 1);
    assert(saved.port == 1 && !saved.automatic && !diagsvc_pending());
    assert(!strcmp(rec_request(1, saved.number, NULL, 0, 220), DIAG_ISP));
    assert(!strncmp(rec_request(1, saved.number, DIAG_ISP, strlen(DIAG_ISP), 260), "Queued", 6));
    assert(strstr(rec_json, "\"submission_mode\":\"manual\""));
    diagsvc_drop();
    begin(0);
    finish_retrains(ST_END_CALLER_HANGUP, 2, 1);
    assert(saved.port == 1 && !saved.automatic && !diagsvc_pending());
    assert(strstr(rec_json, "\"retrains\":2") && !strstr(rec_json, "5551234"));
    assert(!rec_request(1, saved.number, "https://example.org", 19, 260));
    assert(!diagsvc_pending());
    S[0].cfg.opts &= ~CFG_OPT(CFG_OPT_STARTUP_REC);
    assert(!rec_request(1, saved.number, DIAG_ISP, strlen(DIAG_ISP), 270));
    assert(!diagsvc_pending());
    assert(!diagcap_budget(8192) && !diagcap_budget(8200));
    assert(diagcap_budget(12288) <= 4096u * 1024);
    assert(diagcap_budget(32768) <= 16384u * 1024);
    assert(diagcap_budget(999999) <= DIAGCAP_FULL_MAX);
    assert((diagcap_budget(999999) - DIAGCAP_HDR) % 24000 == 0);
    live.diag_full = 1;
    strcpy(live.admin_password, "pw");
    S[0].cfg = live;
    rec.full_limit = DIAGCAP_BLOCK;
    assert(!diagcap_begin(&rec, S, 0xff));
    diagcap_mark_data(&rec);
    for (i = 0; i < 2 * (int)DIAGCAP_BLOCK; i++) diagcap_put(&rec, 42, 2);
    assert(rec.n == DIAGCAP_BLOCK && rec.cut == DIAGCAP_CUT_CAP);
    rec.automatic = live.diag_auto = 1; /* Even a stale opt-in cannot send full audio. */
    finish_call(ST_END_TRAIN_FAILED);
    assert(!saved.automatic && !diagsvc_pending());
    assert(strstr(rec_json, "\"submission_mode\":\"manual\""));
    assert(strstr(rec_json, "\"full_call\":true") && strstr(rec_json, "\"truncated\":true"));
    {
        size_t len;
        int truncated;
        uint32_t n = saved.number;
        assert(full_audio(1, n, &len, &truncated) == audio && truncated && len == DIAGCAP_HDR + 3 * DIAGCAP_BLOCK);
        assert(!full_audio(2, n, &len, &truncated) && !full_audio(1, n-1, &len, &truncated));
        assert(!rec_request(1, n, DIAG_ISP, strlen(DIAG_ISP), 260));
        assert(!strcmp(rec_request(1, n, NULL, 0, 260), DIAGSVC_FULL_URL));
        assert(!strncmp(rec_request(1, n, DIAGSVC_FULL_URL, strlen(DIAGSVC_FULL_URL), 260), "Queued", 6));
        diagsvc_set_clock(no_clock);
        diagsvc_poll(260 + DIAGSVC_FIRST_MS, 1, rec.seq);
        assert(!diagsvc_pending() && !diagsvc_delivered());
        assert(!diagcap_begin(&rec, S, 0xff));
        assert(!full_audio(1, n, &len, &truncated));
        diagcap_put(&rec, 1, 2);
        diagcap_cut(&rec, DIAGCAP_CUT_END);
        finish_call(ST_END_CALLER_HANGUP);
        assert(full_audio(1, saved.number, &len, &truncated) == audio && !truncated);
        diagsvc_set_clock(NULL);
        for (i = 0; i < 2; i++) {
            int j;
            if (!i) setenv("REPORT_503", "1", 1);
            else unsetenv("REPORT_503");
            assert(!strncmp(rec_request(1, saved.number, DIAGSVC_FULL_URL, strlen(DIAGSVC_FULL_URL), 260), "Queued", 6));
            for (j = 0; j < 1000 && diagsvc_pending(); j++) {
                struct timespec nap = {0, 2000000};
                diagsvc_poll(260 + DIAGSVC_FIRST_MS + j, 1, rec.seq);
                nanosleep(&nap, NULL);
            }
            assert(!diagsvc_pending() && !!diagsvc_delivered() == i);
            if (!i) assert(strstr(diagsvc_result(), "503"));
        }
        live.diag_full = 0;
        assert(!full_audio(1, saved.number, &len, &truncated));
    }
    puts("reports: consent, failure filter, log isolation, cancellation and manual retry passed");
    return 0;
}
