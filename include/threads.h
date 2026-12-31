#ifndef _ZERO_CC_THREADS_H
#define _ZERO_CC_THREADS_H

struct timespec;
typedef unsigned long thrd_t;

typedef union {
    char __size[sizeof(long) == 8 ? 40 : 24];
    long __align;
} mtx_t;

typedef union {
    char __size[48];
    long __align;
} cnd_t;

typedef unsigned int tss_t;
typedef void (*tss_dtor_t)(void *);
typedef int once_flag;
#define ONCE_FLAG_INIT 0

enum {
    thrd_success  = 0,
    thrd_error    = 1,
    thrd_busy     = 2,
    thrd_nomem    = 3,
    thrd_timedout = 4
};

enum {
    mtx_plain     = 0,
    mtx_recursive = 1,
    mtx_timed     = 2
};

typedef int (*thrd_start_t)(void *);

int  thrd_create(thrd_t *thr, thrd_start_t func, void *arg);
int  thrd_join(thrd_t thr, int *res);
int  thrd_detach(thrd_t thr);
thrd_t thrd_current(void);
int  thrd_equal(thrd_t a, thrd_t b);
int  thrd_sleep(const struct timespec *duration, struct timespec *remaining);
void thrd_yield(void);
void thrd_exit(int res);

int  mtx_init(mtx_t *mutex, int type);
int  mtx_lock(mtx_t *mutex);
int  mtx_trylock(mtx_t *mutex);
int  mtx_unlock(mtx_t *mutex);
void mtx_destroy(mtx_t *mutex);

int  cnd_init(cnd_t *cond);
int  cnd_wait(cnd_t *cond, mtx_t *mutex);
int  cnd_timedwait(cnd_t *cond, mtx_t *mutex, const struct timespec *ts);
int  cnd_signal(cnd_t *cond);
int  cnd_broadcast(cnd_t *cond);
void cnd_destroy(cnd_t *cond);

void call_once(once_flag *flag, void (*func)(void));

#endif /* _ZERO_CC_THREADS_H */
