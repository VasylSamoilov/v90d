/* The daemon's side of the received faxes (srv/faxsvc.c): when its memory is
 * there, and what the web server gets: the JSON, the list, a page's octets,
 * the file, delete. The faxes are written into the store as a call does. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "daemon.h"
#include "faxsvc.h"

srv_t S[PORTS];
int   n_ports = 2;
static int warned;
void logf_(int level, const char *fmt, ...) { (void)fmt; if (level <= CFG_LOG_WARN) warned++; }

static unsigned long spare_kib = 65536;
static int asked;
static unsigned long available(void) { asked++; return spare_kib; }

static char buf[HTTPD_BODY_MAX];
static int has(const char *z) { return strstr(buf, z) != NULL; }
static int json(void) { return faxsvc_http.json(NULL, buf, sizeof buf); }
static size_t list(size_t cap)
{
    size_t n;
    memset(buf, 1, sizeof buf);
    n = faxsvc_list(buf, cap);
    CHECK(n < cap);
    if (cap < sizeof buf) CHECK(buf[cap] == 1);
    buf[n] = 0;
    return n;
}

/* a fax of n pages, octets each, as srv/faxcall.c writes one */
static uint32_t put(int port, const char *from, int n, size_t octets, v90mfax_end why)
{
    static uint8_t d[70000];
    v90mfax_page p;
    faxstore_t *s = S[0].fax->store;
    fax_t *f = fax_begin(s, port, 1767225599u);     /* 2025-12-31 23:59:59 */
    size_t i;
    if (!f) return 0;
    for (i = 0; i < sizeof d; i++) d[i] = (uint8_t)(i * 5u + 1u);
    memset(&p, 0, sizeof p);
    p.width = 1728; p.xres = 8040; p.yres = 3850; p.coding = V90MFAX_MH;
    while (n--) {
        if (fax_page_begin(s, f, &p) || fax_write(s, f, d, octets)) return 0;
        fax_page_end(s, f, 1, 1143, 2);
    }
    snprintf(f->from, sizeof f->from, "%s", from);
    f->bitrate = 9600;
    if (why != V90MFAX_RUNNING) fax_end(s, f, 61, why);
    return f->id;
}

int main(void)
{
    static cfg_t c;
    static uint8_t got[200000];
    uint32_t a, b, open;
    size_t n, k;
    int end, i;

    cfg_default(&c);
    /* no number: no memory, and nothing to show but that */
    faxsvc_apply(&c, available); faxsvc_step();
    CHECK(!S[0].fax && !S[1].fax && !asked);
    CHECK(json() > 0 && has("\"size\":0"));
    CHECK(list(sizeof buf) > 0 && has("id=faxes") && has("off"));
    CHECK_EQ_I(faxsvc_http.data(NULL, 1, 1, 0, got, sizeof got, &end), -1);
    CHECK(faxsvc_http.tiff(NULL, 1, 0, NULL, 0) == 0 && faxsvc_http.act(NULL, 1, HTTPD_FAX_DELETE) == -1);
    CHECK_EQ_I(faxsvc_unfetched(), 0);

    /* a number, and too little memory: said once, asked again after a while */
    strcpy(c.fax_number, "329");
    spare_kib = 6000;
    for (i = 0; i < 100; i++) faxsvc_apply(&c, available);
    CHECK(!S[0].fax && asked == 1 && warned == 1);
    CHECK(list(sizeof buf) > 0 && has("memory"));
    spare_kib = 65536;
    for (i = 0; i < 3001; i++) faxsvc_apply(&c, available);
    CHECK(S[0].fax && S[1].fax && S[0].fax != S[1].fax && S[0].fax->store == S[1].fax->store);
    if (!S[0].fax) T_REPORT("test_faxsvc");
    CHECK(S[0].fax->port == 1 && S[1].fax->port == 2 && asked == 2);
    CHECK(json() > 0 && has("\"size\":3145728") && has("\"faxes\":[]") && has("\"calls\":[]"));
    CHECK(list(sizeof buf) > 0 && has("No faxes"));

    a = put(1, "+1 555 <b>\"\\", 2, 70000, V90MFAX_DONE);
    b = put(2, "", 1, 10, V90MFAX_LOST);
    CHECK(a && b && a != b);
    CHECK_EQ_I(faxsvc_unfetched(), 2);
    CHECK(json() > 0);
    CHECK(has("\"from\":\"+1 555 \\u003cb\\u003e\\\"\\\\\""));
    CHECK(has("\"pages\":[[0,1728,8040,3850,1143,2,2,70000],[0,1728,8040,3850,1143,2,2,70000]]"));
    CHECK(list(sizeof buf) > 0);
    CHECK(has("2025-12-31 23:59:59") && has("+1 555 &lt;b&gt;&quot;\\") && !has("<b>\""));
    CHECK(has("Line 1") && has("Line 2") && has("The line was lost") && has("9600"));
    CHECK(has("/fax/tiff?id=1") && has("action=/fax/delete"));
    CHECK(strstr(buf, "Line 2") < strstr(buf, "Line 1"));       /* the newest first */

    /* a page's octets in pieces, its end told with the last */
    for (n = 0, end = 0, i = 0; !end && i < 10; i++, n += k)
        k = (size_t)faxsvc_http.data(NULL, a, 2, (uint32_t)n, got + n, 30000, &end);
    CHECK(end && n == 70000 && got[0] == 1 && got[69999] == (uint8_t)(69999u * 5u + 1u));
    CHECK_EQ_I(faxsvc_http.data(NULL, a, 3, 0, got, sizeof got, &end), -1);
    CHECK_EQ_I(faxsvc_http.data(NULL, a, 0, 0, got, sizeof got, &end), -1);
    CHECK_EQ_I(faxsvc_http.data(NULL, 99, 1, 0, got, sizeof got, &end), -1);

    n = faxsvc_http.tiff(NULL, a, 0, NULL, 0);
    CHECK(n > 140000 && n < 141000);
    CHECK(faxsvc_http.tiff(NULL, a, 0, got, sizeof got) == n && !memcmp(got, "II*", 4));
    CHECK_EQ_I(faxsvc_http.act(NULL, a, HTTPD_FAX_DONE), 0);
    CHECK_EQ_I(faxsvc_unfetched(), 1);
    CHECK(list(sizeof buf) > 0 && has("Downloaded"));

    /* sent on: nothing is said of it without an address; what failed can be sent again */
    CHECK(!has("Waiting") && !has("Send again"));
    CHECK_EQ_I(faxsvc_http.act(NULL, a, HTTPD_FAX_POST), -1);
    strcpy(c.fax_post_url, "ftp://127.0.0.1:1/in");
    faxsvc_send(&c, 1000, 0);
    CHECK(list(sizeof buf) > 0 && has("Waiting to be sent") && !has("Send again"));
    fax_flag(S[0].fax->store, a, FAX_FAILED);
    CHECK(list(sizeof buf) > 0 && has("<small>Failed</small>") && has("formaction=/fax/post>Send again<"));
    CHECK_EQ_I(faxsvc_http.act(NULL, a, HTTPD_FAX_POST), 0);
    CHECK(list(sizeof buf) > 0 && !has("Send again"));
    fax_flag(S[0].fax->store, a, FAX_FAILED | FAX_POSTED);
    c.fax_post_url[0] = 0;
    faxsvc_send(&c, 1010, 0);
    CHECK(list(sizeof buf) > 0 && has("<small>Sent</small>") && !has("Send again"));

    /* one that is still coming can be looked at, not deleted */
    open = put(1, "", 1, 100, V90MFAX_RUNNING);
    CHECK(open && faxsvc_http.data(NULL, open, 1, 0, got, sizeof got, &end) == 100);
    CHECK(faxsvc_http.act(NULL, open, HTTPD_FAX_DELETE) == -1 && faxsvc_http.tiff(NULL, open, 0, NULL, 0) == 0);
    CHECK_EQ_I(faxsvc_unfetched(), 2);
    CHECK(list(sizeof buf) > 0 && has("Receiving"));
    fax_end(S[0].fax->store, fax_by_id(S[0].fax->store, open), 1, V90MFAX_DONE);
    CHECK_EQ_I(faxsvc_http.act(NULL, open, HTTPD_FAX_DELETE), 0);

    /* a call that is taken shows before its first page does */
    CHECK_EQ_I(faxcall_begin(S[1].fax, "329", 14400, 1000, 0), 0);
    CHECK(json() > 0 && has("\"calls\":[{\"port\":2,") && has("\"page\":0"));
    CHECK_EQ_I(faxsvc_http.live(NULL, 1, S[1].fax->view, 0, got, sizeof got), -1);
    CHECK_EQ_I(faxsvc_http.live(NULL, 2, S[1].fax->view + 1, 0, got, sizeof got), -1);
    CHECK_EQ_I(faxsvc_http.live(NULL, 3, S[1].fax->view, 0, got, sizeof got), -1);
    CHECK_EQ_I(faxsvc_http.live(NULL, 2, S[1].fax->view, 0, got, sizeof got), 0);
    strcpy(S[1].fax->st.far_id, "1\n2\x80");
    S[1].fax->f = fax_begin(S[1].fax->store, 2, 1);
    { v90mfax_page p; memset(&p, 0, sizeof p); p.width = 1728; p.xres = 8031; p.yres = 7700; p.coding = V90MFAX_MR; CHECK_EQ_I(fax_page_begin(S[1].fax->store, S[1].fax->f, &p), 0); }
    CHECK_EQ_I(fax_write(S[1].fax->store, S[1].fax->f, (const uint8_t *)"coded", 5), 0);
    CHECK(json() > 0 && has("\"page\":1,\"form\":[1,1728,8031,7700],\"from\":\"1?2?\"}"));
    CHECK_EQ_I(faxsvc_http.live(NULL, 2, S[1].fax->view, 1, got, sizeof got), 4); CHECK(!memcmp(got, "oded", 4));
    { uint32_t id = S[1].fax->f->id; faxcall_gone(S[1].fax); CHECK_EQ_I(faxsvc_http.act(NULL, id, HTTPD_FAX_DELETE), 0); }

    /* no number any more: the faxes stay until they are deleted */
    c.fax_number[0] = 0;
    faxsvc_apply(&c, available);
    CHECK(S[0].fax && json() > 0 && has("\"id\":2,"));
    CHECK_EQ_I(faxsvc_http.act(NULL, a, HTTPD_FAX_DELETE), 0);
    CHECK_EQ_I(faxsvc_http.act(NULL, b, HTTPD_FAX_DELETE), 0);
    faxsvc_apply(&c, available);
    CHECK(!S[0].fax && !S[1].fax);

    /* as many faxes, and as many pages, as are kept: all of it fits */
    strcpy(c.fax_number, "329");
    faxsvc_apply(&c, available);
    CHECK(S[0].fax != NULL);
    for (i = 0; i < FAX_FAXES; i++) CHECK(put(1, "<<<<<<<<<<<<<<<<<<<<", i < FAX_FAXES - 1 ? 8 : 8, 9, V90MFAX_PAGE_REJECTED));
    CHECK(json() > 0 && has("]}\n") && has("\"id\":32,") && has("\"id\":1,"));
    printf("  the largest JSON: %d of %d octets\n", (int)strlen(buf), HTTPD_BODY_MAX);
    n = list(sizeof buf - 6000);
    CHECK(has("id=1>") && has("</section>"));
    printf("  the longest list: %d of %d octets\n", (int)n, HTTPD_BODY_MAX - 6000);
    /* less room: whole rows only, and how many are missing */
    CHECK(list(5000) > 0 && has("</section>") && has("more"));
    for (i = 0; i < 2000; i += 7) list((size_t)i + 1);

    faxsvc_release();
    CHECK(!S[0].fax && !S[1].fax && faxsvc_unfetched() == 0);
    T_REPORT("test_faxsvc");
}
