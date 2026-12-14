/* Fuzz target: the config file parser (cfg_parse) and what is built on a
 * config it takes. A file the parser accepts must pass cfg_validate, must
 * come out of cfg_write (with and without the secrets) whole, and must
 * read back from that canonical text as the very same config (memcmp:
 * cfg_default zeroes the struct first). Every settings page and the status
 * page's config text are drawn from it too, and the routes are asked for a
 * number. Test side only. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "settings.h"

static cfg_t A, B, P;

static void fail(const char *what, const char *err)
{
    fprintf(stderr, "fz_config: %s%s%s\n", what, err ? ": " : "", err ? err : "");
    abort();
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static char text[CFG_TEXT_MAX + 1], red[CFG_TEXT_MAX + 1], html[SETTINGS_HTML_MAX];
    char err[CFG_ERR_MAX];
    int len, page, progress = 0;

    if (n > CFG_FILE_MAX) return 0;
    if (cfg_parse(&A, "fuzz", (const char *)d, n, err, sizeof err) != CFG_OK) return 0;
    if (cfg_validate(&A, err, sizeof err)) fail("parsed, but not valid", err);
    len = cfg_write(&A, 1, text, sizeof text);
    if (len < 0) fail("cfg_write: no room", NULL);
    if (cfg_write(&A, 0, red, sizeof red) < 0) fail("cfg_write redacted: no room", NULL);
    if (cfg_parse(&B, "canonical", text, (size_t)len, err, sizeof err) != CFG_OK) fail("canonical text refused", err);
    if (memcmp(&A, &B, sizeof A) != 0) fail("canonical text reads back different", NULL);
    for (page = 0; page < SETTINGS_PAGES; page++)
        if (settings_render_page(&A, page, 0, NULL, html, sizeof html) < 0) fail("a settings page has no room", NULL);
    if (settings_render_html(&A, 1, "fuzz <&>", html, sizeof html) < 0) fail("the settings page has no room", NULL);
    cfg_for_port(&A, 1, &P);
    (void)cfg_route(&A, "2273534", &progress);
    (void)cfg_route(&A, "18002273425", &progress);
    return 0;
}
