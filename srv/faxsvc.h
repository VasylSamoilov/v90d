/* The daemon's side of the received faxes: the memory for the store
 * (faxstore.h) and for one fax machine a port (faxcall.h), and what the web
 * server shows of them (httpd_on_fax, settings_set_fax).
 *
 * The memory is mapped when a fax number is set, and given back when there
 * is none and no fax is left. Daemon and tests. */
#ifndef V90D_SRV_FAXSVC_H
#define V90D_SRV_FAXSVC_H
#include <stddef.h>
#include <stdint.h>
#include "httpd.h"
#include "wake.h"

/* With every line free, after a change: the memory as [fax] number wants it.
 * available() says how many KiB the box has to spare; asked only when the
 * memory is needed, and after a refusal not again for 30 s. An empty store is
 * made anew when full-call recording was switched on or off. */
void   faxsvc_apply(const cfg_t *c, unsigned long (*available)(void));
void   faxsvc_apply_wait(wake_t *w);
/* the limit for the pages, octets; 0: there is no store */
size_t faxsvc_size(void);
/* all the memory the store takes, octets; 0: there is none */
size_t faxsvc_taken(void);
/* a step of the store's row counting */
void   faxsvc_step(void);
void   faxsvc_step_wait(wake_t *w);
/* the faxes sent on ([fax] post_url), see faxpost.h; and once
 * a second those deleted that were sent (post_delete) or are too old
 * (keep_hours, counted in loop_ms from the end of the call: the box's clock may
 * not be set). One that is being sent or downloaded goes afterwards. */
void   faxsvc_send(const cfg_t *c, uint32_t now_ms, int lines_free);
void   faxsvc_send_wait(const cfg_t *c, int lines_free, wake_t *w);
/* what is being sent is stopped: at the end of the daemon */
void   faxsvc_stop(void);
/* faxes that nobody has downloaded, those still coming included */
int    faxsvc_unfetched(void);
/* the memory is needed for a firmware image: every fax is dropped. Only with
 * the lines free */
void   faxsvc_release(void);

extern const httpd_fax_t faxsvc_http;
int    faxsvc_kept(uint32_t id);                /* status_faxes */
size_t faxsvc_list(char *buf, size_t cap);      /* settings_set_fax */
#endif
