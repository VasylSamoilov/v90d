/* KOS shim (test only) */
#ifndef KOS_SHIM_SEM_H
#define KOS_SHIM_SEM_H
typedef struct { int count; } semaphore_t;
#define SEM_INITIALIZER(n) { (n) }
static inline int sem_signal(semaphore_t *s) { s->count++; return 0; }
static inline int sem_wait(semaphore_t *s) { s->count--; return 0; }
#endif
