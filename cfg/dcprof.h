/* v90d/cfg - this box's profile at Dreamcast Now: the name and the Gravatar
 * picture that dreamcast.online/now shows for it (#119).
 *
 * The site keeps one profile per box at /now/configure/<box>/ (box: the
 * name the reports give it, srv/dcnow.h, dcnow_box). That page is a form
 * fragment meant for the site's own script, which turns the Gravatar email
 * into its hash before it posts; a browser sent to the fragment alone posts
 * the old hash. So the box does that work itself: it reads the fragment
 * (wget -S: the response head and the body on one pipe), takes the
 * csrftoken cookie, the form's csrfmiddlewaretoken and the current username
 * and email_hash, and posts csrfmiddlewaretoken, username and email_hash
 * back to the same address with that cookie. The email itself never leaves
 * the box and is never kept: only its hash goes (dcprof_email_hash).
 *
 * Pure functions, no I/O. The daemon runs the two requests in the
 * background (srv/dcnowsvc.h); the Dreamcast page has the form
 * (settings.h, settings_render_dcnow). */
#ifndef V90D_CFG_DCPROF_H
#define V90D_CFG_DCPROF_H
#include <stddef.h>

#define DCPROF_URL_PREFIX "http://dreamcast.online/now/configure/"
#define DCPROF_URL_MAX    (sizeof DCPROF_URL_PREFIX + 64 + 1)  /* box, '/', NUL */
#define DCPROF_USER_MAX   500   /* octets of a name (the site's form: maxlength 500) */
#define DCPROF_TOKEN_MAX  128   /* a csrf token or cookie longer than this is not taken */
#define DCPROF_HASH_MAX   64    /* the site's email_hash as it is kept */
#define DCPROF_EMAIL_MAX  254   /* octets of an email (RFC 5321 path) */
/* the post to the site: three names and the values percent-encoded */
#define DCPROF_BODY_MAX   (48 + DCPROF_TOKEN_MAX + 3 * (DCPROF_USER_MAX + DCPROF_HASH_MAX))
#define DCPROF_TIME_MS    10000u    /* the most one read or save may take, both requests */

/* the outcome of a read or a save (srv/dcnowsvc.h) */
enum {
    DCPROF_RUNNING = -1,
    DCPROF_OK = 0,
    DCPROF_UNREACHABLE,     /* no answer from the site */
    DCPROF_BADPAGE,         /* an answer, but not its form (or an error status) */
    DCPROF_REFUSED,         /* the save came back without the new name */
    DCPROF_TIMEOUT,         /* not done within DCPROF_TIME_MS */
    DCPROF_BUSY             /* another read or save is under way */
};

/* What a response says. Every string is NUL-terminated and "" when it
 * was not there, not acceptable, or did not fit. */
typedef struct {
    int  status;                        /* of the last response head, 0 if none */
    char cookie[DCPROF_TOKEN_MAX + 1];  /* Set-Cookie csrftoken (letters, digits, - and _ only) */
    char token[DCPROF_TOKEN_MAX + 1];   /* the form's csrfmiddlewaretoken (the same) */
    char user[DCPROF_USER_MAX + 1];     /* the username field, HTML references decoded */
    char hash[DCPROF_HASH_MAX + 1];     /* the email_hash field, the same */
} dcprof_page_t;

/* the profile's address for box (64 hex digits) into out, DCPROF_URL_MAX octets */
void dcprof_url(const char *box, char *out);
/* Gravatar's hash of an email: lowercase hex MD5 of email[0..len) without
 * ASCII white space at either end and ASCII letters lowercased. 1, or 0
 * (and out "") when nothing is left once trimmed. */
int dcprof_email_hash(const char *email, size_t len, char out[33]);
/* What wget -S -O - leaves on one pipe: each line of the response heads
 * indented by two spaces (and on its standard error, before the body), then
 * the body. The status is the last head's, the cookie the first
 * Set-Cookie of csrftoken; the fields are the first <input> of each name,
 * attributes in any order and quoted either way or not at all. */
void dcprof_parse(const char *text, size_t len, dcprof_page_t *p);
/* the form body csrfmiddlewaretoken=..&username=..&email_hash=.. into out:
 * its length, or -1 if it does not fit in cap octets with the NUL */
int dcprof_body(const char *token, const char *user, const char *hash, char *out, size_t cap);

#endif
