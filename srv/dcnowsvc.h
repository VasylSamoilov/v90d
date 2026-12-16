/* v90d/srv - the daemon's side of the Dreamcast Now profile (cfg/dcprof.h):
 * reading it from dreamcast.online, and saving a new name and Gravatar hash
 * there, by wget children run in the background (job.h), so that the web
 * server's loop never waits on the network. The server holds the browser's
 * request meanwhile (httpd_on_dcnow) and polls.
 *
 * A read is one GET of the profile's form. A save is that GET, for the
 * site's csrf cookie and token and the current email_hash, then the POST of
 * the form with the cookie and a Referer of the same address. Each child's
 * response head (-S, its standard error) and body (its standard output)
 * come on one pipe that is read as it comes. One read or save at a time:
 * a read asked while a read runs waits for that one, anything else is
 * refused. All of it is over within DCPROF_TIME_MS: a child still running
 * then is killed. Neither the tokens nor any email pass through the log;
 * the tokens are wiped once used. Daemon and tests. */
#ifndef V90D_SRV_DCNOWSVC_H
#define V90D_SRV_DCNOWSVC_H
#include <stddef.h>
#include <stdint.h>

/* run prog instead of the image's wget (tests): it gets wget's arguments */
void dcnowsvc_set_prog(const char *prog);
/* Start reading (user NULL) or saving the profile of box (64 hex digits):
 * user is the new name, hash the email_hash to send (32 hex digits) or ""
 * to keep the site's. 0 once under way, or joined to the read already
 * under way; -1 while another save or read runs. */
int dcnowsvc_start(void *ctx, const char *box, const char *user, const char *hash, uint32_t now_ms);
/* Without waiting: DCPROF_RUNNING, or how the last read or save ended
 * (DCPROF_OK ...), with the name read, or the name a save sent, in
 * user[cap] ("" when a read did not get one). */
int dcnowsvc_poll(void *ctx, char *user, size_t cap, uint32_t now_ms);

#endif
