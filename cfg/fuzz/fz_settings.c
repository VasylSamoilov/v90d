/* Fuzz target: a posted settings form (settings_apply), the login form
 * (login_check) and the page names (settings_page_of): what a browser on
 * the LAN posts. The first octet picks the current config: the defaults,
 * or one with users, a second port and services. A form that is taken
 * must give a config that passes cfg_validate and survives cfg_write and
 * cfg_parse unchanged; one with a wrong value is drawn again with its
 * message, as httpd.c does. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "settings.h"

static cfg_t cur[2], out, back;
static int ready;

static void fail(const char *what, const char *err)
{
    fprintf(stderr, "fz_settings: %s%s%s\n", what, err ? ": " : "", err ? err : "");
    abort();
}

static void setup(void)
{
    static const char rich[] =
        "[ppp]\nuser = alice wonderland\nuser = bob \"hunter 2\"\n"
        "[status]\nport = 8080\n"
        "[services]\nservice = 5551234 telehack.com:23 telnet Telehack\n";
    char err[CFG_ERR_MAX];
    cfg_default(&cur[0]);
    if (cfg_parse(&cur[1], "rich", rich, sizeof rich - 1, err, sizeof err) != CFG_OK) fail("the seed config", err);
    ready = 1;
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static char text[CFG_TEXT_MAX + 1], html[SETTINGS_HTML_MAX];
    char err[SETTINGS_MSG_MAX], perr[CFG_ERR_MAX];
    const cfg_t *c;
    int r, len, page;

    if (!ready) setup();
    if (n < 1) return 0;
    c = &cur[d[0] & 1];
    page = (d[0] >> 1) % SETTINGS_PAGES;
    d++; n--;
    if (n > SETTINGS_BODY_MAX) return 0;
    r = settings_apply(c, (const char *)d, n, &out, err, sizeof err);
    if (r == SETTINGS_OK) {
        if (cfg_validate(&out, perr, sizeof perr)) fail("taken, but not valid", perr);
        len = cfg_write(&out, 1, text, sizeof text);
        if (len < 0) fail("cfg_write: no room", NULL);
        if (cfg_parse(&back, "saved", text, (size_t)len, perr, sizeof perr) != CFG_OK) fail("the saved text is refused", perr);
        if (memcmp(&out, &back, sizeof out) != 0) fail("the saved text reads back different", NULL);
        if (settings_render_page_add(&out, page, 1, settings_added(), NULL, html, sizeof html) < 0) fail("no room for the page", NULL);
    } else if (r == SETTINGS_INVALID) {
        if (settings_render_page(&out, page, 0, err, html, sizeof html) < 0) fail("no room for the page with the message", NULL);
    }
    (void)login_check((const char *)d, n, "secret");
    (void)settings_page_of((const char *)d, n < 32 ? n : 32);
    return 0;
}
