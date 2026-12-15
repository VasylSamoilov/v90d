/* KOS shim (test only): one thread, so locks are no-ops */
#ifndef KOS_SHIM_MUTEX_H
#define KOS_SHIM_MUTEX_H
typedef struct { int unused; } mutex_t;
#define RECURSIVE_MUTEX_INITIALIZER { 0 }
static inline int mutex_lock(mutex_t *m) { (void)m; return 0; }
static inline int mutex_trylock(mutex_t *m) { (void)m; return 0; }
static inline int mutex_unlock(mutex_t *m) { (void)m; return 0; }
#endif
