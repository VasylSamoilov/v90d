/* Received faxes sent on to a server of the owner's ([fax] post_url in
 * config.h), one at a time, the oldest first, each as one TIFF file:
 *
 *   https://  POST, multipart/form-data, through v90capup (capup.h), which
 *             checks the server's certificate. Parts: time (UTC), line, from,
 *             pages, speed, ecm, result (complete, incomplete), and the file
 *             as fax. With post_user a basic login, else post_secret as a
 *             bearer token
 *   http://   the same, not encrypted
 *   ftp://    busybox's ftpput. Neither the login nor the fax is encrypted,
 *             and the password is on ftpput's command line, where every
 *             process of the box could read it in /proc. ftpput
 *             cannot rename: a file that was cut short has its final name
 *             until the next try writes it anew
 *
 * The file is fax-YYYYMMDD-HHMMSS-lineN.tif, the time of the answer in UTC;
 * nothing the sending machine said is in the name.
 *
 * Only while every line is free: when one is picked up the sending stops,
 * and begins again after the call. A fax that was taken (HTTP 2xx, or
 * ftpput's success) counts as fetched. A failure is tried again after 1 and
 * 2 minutes and then every 15; an answer that will not change by itself (HTTP
 * 4xx, FTP 5xx) fails that fax until it is asked for again or the settings
 * change. */
#ifndef V90D_SRV_FAXPOST_H
#define V90D_SRV_FAXPOST_H
#include <stddef.h>
#include <stdint.h>
#include "config.h"
#include "faxstore.h"
#include "wake.h"

#define FAXPOST_FIRST_MS  5000u
#define FAXPOST_STALL_MS  90000u        /* nothing taken and nothing said for so long: given up */

/* s NULL: there is no store */
void faxpost_poll(const cfg_t *c, faxstore_t *s, uint32_t now_ms, int lines_free);
void faxpost_wait(const faxstore_t *s, int lines_free, wake_t *w);
/* what the list says of a fax: "Sent", ... into buf; "" while nothing is
 * sent anywhere */
const char *faxpost_state(const fax_t *f, uint32_t now_ms, char *buf, size_t cap);
/* a fax that failed, or was sent already, once more; 0, or -1: not possible */
int  faxpost_again(faxstore_t *s, uint32_t id);
/* what is under way is stopped: before the store goes, and at the end */
void faxpost_stop(faxstore_t *s);

/* tests: the programs (NULL: the box's), and the waits before the first try
 * and after the first, second and later failures and the stall, ms */
void faxpost_set_test(const char *client, const char *ftpput, const uint32_t waits[5]);
#endif
