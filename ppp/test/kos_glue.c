/* KallistiOS libppp (the PPP stack in a Dreamcast's openMenu) on the host,
 * for test/interop_kos.c. Compiled with test/kos_shim/prelude.h forced in
 * and test/kos_shim ahead of KOS's own headers; see kos_glue.h. Host only,
 * never shipped; nothing of KOS goes into the firmware. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <kos/thread.h>
#include <kos/net.h>
#include <kos/dbglog.h>
#include <arch/timer.h>
#include <ppp/ppp.h>
#include "net_ipv4.h"
#include "kos_glue.h"

/* ---- what the DC modem has received and libppp has not read yet ---- */
static uint8_t rxq[1 << 16];
static size_t rx_head, rx_tail;
static uint8_t rx_out[1024];
static int phase = KOS_PHASE_DEAD, running;

void kos_glue_rx_put(const uint8_t *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (((rx_tail + 1) & (sizeof rxq - 1)) == rx_head)
            return;             /* full: the rest is lost, as on a real FIFO */
        rxq[rx_tail] = b[i];
        rx_tail = (rx_tail + 1) & (sizeof rxq - 1);
    }
}

int kos_glue_phase(void) { return phase; }
int kos_glue_running(void) { return running; }

/* ---- the device: ppp_modem.c's, with the line in place of the modem ---- */
static int dev_ok(ppp_device_t *self) { (void)self; return 0; }

static int dev_tx(ppp_device_t *self, const uint8_t *data, size_t len, uint32_t flags)
{
    (void)self; (void)flags;
    kos_harness_tx(data, len);
    return 0;
}

static const uint8_t *dev_rx(ppp_device_t *self, ssize_t *out_len)
{
    size_t n = 0;

    (void)self;
    /* modem_read_data(rb, 1024): whatever is waiting, up to 1024 octets */
    while (rx_head != rx_tail && n < sizeof rx_out) {
        rx_out[n++] = rxq[rx_head];
        rx_head = (rx_head + 1) & (sizeof rxq - 1);
    }
    *out_len = (ssize_t)n;
    return n ? rx_out : NULL;
}

static ppp_device_t modem_dev = {
    "modem", "PPP over Dreamcast Modem (host simulation)", 0, 0, NULL,
    dev_ok, dev_ok, dev_ok, dev_tx, dev_rx
};

/* ---- a protocol of no code of its own: it only watches the phases ---- */
static int mon_input(ppp_protocol_t *self, const uint8_t *buf, size_t len)
{
    (void)self; (void)buf; (void)len;
    return 0;
}

static void mon_phase(ppp_protocol_t *self, int oldp, int newp)
{
    char m[64];

    (void)self;
    snprintf(m, sizeof m, "phase %d -> %d", oldp, newp);
    kos_harness_log(m);
    phase = newp;
}

static ppp_protocol_t monitor = {
    PPP_PROTO_ENTRY_INIT, "monitor", 0xffff, NULL, NULL, NULL,
    mon_input, mon_phase, NULL
};

void *ppp_main(void *arg);      /* libppp's thread function (not in its header) */

void kos_glue_run(const char *user, const char *pass)
{
    ppp_init();
    ppp_add_protocol(&monitor);
    ppp_set_device(&modem_dev);
    ppp_set_login(user, pass);
    running = 1;
    ppp_main(NULL);
    running = 0;
}

/* ---- the KOS services libppp calls ---- */
uint64_t timer_ms_gettime64(void) { return kos_harness_now(); }
void thd_pass(void) { kos_harness_step(); }
int irq_inside_int(void) { return 0; }
kthread_t *thd_create(int detach, void *(*fn)(void *), void *arg)
{
    (void)detach; (void)fn; (void)arg;
    return NULL;
}
kthread_t *thd_get_current(void) { return NULL; }
int net_reg_device(netif_t *device) { (void)device; return 0; }
int net_unreg_device(netif_t *device) { (void)device; return 0; }
void net_set_default(netif_t *n) { (void)n; }

uint32_t net_ipv4_address(const uint8_t a[4])
{
    return ((uint32_t)a[0] << 24) | ((uint32_t)a[1] << 16) | ((uint32_t)a[2] << 8) | a[3];
}

int net_ipv4_input(netif_t *src, const uint8_t *pkt, size_t pktsize, const void *hdr)
{
    (void)src; (void)pkt; (void)pktsize; (void)hdr;
    return 0;
}

void dbglog(int level, const char *fmt, ...)
{
    char m[256];
    size_t n;
    va_list ap;

    (void)level;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    n = strlen(m);
    while (n && m[n - 1] == '\n')
        m[--n] = 0;
    kos_harness_log(m);
}
