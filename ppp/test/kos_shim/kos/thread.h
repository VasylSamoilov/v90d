/* KOS shim (test only): no threads. thd_pass(), which ppp_main calls once
 * a loop, is where the test harness advances its simulated clock. */
#ifndef KOS_SHIM_THREAD_H
#define KOS_SHIM_THREAD_H
typedef struct kthread kthread_t;
kthread_t *thd_create(int detach, void *(*fn)(void *), void *arg);
kthread_t *thd_get_current(void);
void thd_pass(void);
int irq_inside_int(void);
#endif
