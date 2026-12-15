/* KOS shim (test only) */
#ifndef KOS_SHIM_DBGLOG_H
#define KOS_SHIM_DBGLOG_H
#define DBG_KDEBUG 7
void dbglog(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
