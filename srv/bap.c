/* Second lines that the client asks for: see bap.h. */
#include <stdio.h>
#include <string.h>
#include "daemon.h"
#include "bap.h"
#include "callback.h"
#include "callsvc.h"
#include "cfg_util.h"

static srv_t *line[CALLSVC_PORTS];
static int n_line;
static struct {
    int      kept;              /* the port waits for the client's second modem */
    uint32_t until;             /* loop_ms */
} port[CALLSVC_PORTS];
static void (*log_fn)(int port, const char *text);

void bap_on_log(void (*fn)(int port, const char *text)) { log_fn = fn; }

/* a request on port p and the answer to it */
static void say(int p, const char *what, const char *answer)
{
    char t[200], u[41];
    snprintf(t, sizeof t, "%s of \"%s\" for line %d: %s", what, cfg_safe(line[p]->dce.ppp.peer_name, u), 2 - p, answer);
    if (log_fn) log_fn(p, t);
}

static void keep(int p, int on)
{
    port[p].kept = on; port[p].until = loop_ms + BAP_KEEP_MS;
    callsvc_keep(p, on);
    loop_changed = 1;
}

/* the last n digits of number as the answer's, for a client that has dialled
 * dialed: 1 when port o answers with PPP what it then dials */
static int offer(int o, const char *dialed, const char *number, size_t n, ppp_bap_answer_t *a)
{
    char t[TEL_NUMBER_MAX + 1];
    size_t len = strlen(dialed), k = strlen(number);
    if (!n || n > k || n > len || n > PPP_BAP_NUMBER_MAX || strspn(number + k - n, "0123456789") != n) return 0;
    snprintf(t, sizeof t, "%.*s%s", (int)(len - n), dialed, number + k - n);
    if (!srv_takes_login(line[o], t)) return 0;
    a->unique = (uint8_t)n;
    snprintf(a->number, sizeof a->number, "%s", number + k - n);
    return 1;
}

/* where the client of port p reaches port o: 0 nowhere, 1 at the number it
 * has dialled, 2 at the port's own */
static int number_of(int p, int o, ppp_bap_answer_t *a)
{
    const srv_t *s = line[p];
    const char *own = srv_line_number(line[o]), *d;
    char dialed[TEL_NUMBER_MAX + 1];
    size_t n = 0;
    /* a client that we have called has dialled nothing: the whole number */
    if (s->originate) return offer(o, own, own, strlen(own), a) ? 2 : 0;
    for (d = s->tel.dialed; *d && n < TEL_NUMBER_MAX; d++) if (*d >= '0' && *d <= '9') dialed[n++] = *d;
    dialed[n] = 0;
    return offer(o, dialed, dialed, 1, a) ? 1 : offer(o, dialed, own, strlen(own), a) ? 2 : 0;
}

static int in_use(int o) { return line[o]->tel.state != TEL_ONHOOK || line[o]->episode; }

/* the client wants to dial */
static void call_request(int p, int o, const ppp_bap_request_t *q, ppp_bap_answer_t *a)
{
    char t[80];
    const char *no = NULL;
    int which = 0;
    /* somebody who must be called back cannot come in this way */
    if (callback_required(p)) { a->code = PPP_BAP_REJ; say(p, "Call-Request", "Reject, callback is required"); return; }
    if (in_use(o)) no = "Nak, the line is in use";
    else if (callsvc_called(o)) no = "Nak, the line is being called";
    else if (callback_waits(o)) no = "Nak, the line waits for a callback";
    else if (!(which = number_of(p, o, a)) && !q->no_number) no = "Nak, no number reaches PPP there";
    if (no) { say(p, "Call-Request", no); return; }
    a->code = PPP_BAP_ACK;
    keep(o, 1);
    if (q->no_number) snprintf(t, sizeof t, "Ack, a number of the client's");
    else if (which == 1) snprintf(t, sizeof t, "Ack, the number dialled on line %d", p + 1);
    else snprintf(t, sizeof t, "Ack, number %s", a->number);
    say(p, "Call-Request", t);
}

/* a request of the client whose connection began on s (ppp_config_t.bap_cb) */
static void asked(void *ctx, srv_t *s, const ppp_bap_request_t *q, ppp_bap_answer_t *a)
{
    const int p = s == line[0] ? 0 : 1;
    (void)ctx;
    if (q->type == PPP_BAP_CALL_STATUS && q->status && !q->action && port[!p].kept) keep(!p, 0);
    if (q->settled) return;
    if (q->type == PPP_BAP_CALL) call_request(p, !p, q, a);
    else a->code = PPP_BAP_REJ;
}

void bap_init(srv_t *const *ports, int n)
{
    int i;
    memset(port, 0, sizeof port);
    n_line = n == CALLSVC_PORTS ? n : 0;
    for (i = 0; i < n_line; i++) { line[i] = ports[i]; srv_set_bap(line[i], asked, NULL); }
}

/* nobody is awaited on port p any more */
static int over(int p) { return line[p]->tel.state != TEL_ONHOOK || !line[!p]->in_call; }

void bap_wait(wake_t *w)
{
    int p;
    for (p = 0; p < n_line; p++) {
        if (!port[p].kept) continue;
        if (over(p)) wake_in(w, 0);
        else wake_at(w, port[p].until);
    }
}

void bap_poll(uint32_t now_ms)
{
    int p;
    (void)now_ms;
    for (p = 0; p < n_line; p++) if (port[p].kept && (over(p) || (int32_t)(loop_ms - port[p].until) >= 0)) keep(p, 0);
}
