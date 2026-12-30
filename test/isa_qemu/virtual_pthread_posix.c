/* Sprint 1445: pthread.h names, musl signatures and layouts. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>

#define SIG(name, ret, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name)

SIG(pthread_atfork, int, (void (*)(void), void (*)(void), void (*)(void)));
SIG(pthread_attr_init, int, (pthread_attr_t *));
SIG(pthread_attr_destroy, int, (pthread_attr_t *));
SIG(pthread_attr_getdetachstate, int, (const pthread_attr_t *, int *));
SIG(pthread_attr_setdetachstate, int, (pthread_attr_t *, int));
SIG(pthread_attr_getguardsize, int, (const pthread_attr_t *, size_t *));
SIG(pthread_attr_setguardsize, int, (pthread_attr_t *, size_t));
SIG(pthread_attr_getstacksize, int, (const pthread_attr_t *, size_t *));
SIG(pthread_attr_setstacksize, int, (pthread_attr_t *, size_t));
SIG(pthread_attr_getstack, int, (const pthread_attr_t *, void **, size_t *));
SIG(pthread_attr_setstack, int, (pthread_attr_t *, void *, size_t));
SIG(pthread_attr_getscope, int, (const pthread_attr_t *, int *));
SIG(pthread_attr_setscope, int, (pthread_attr_t *, int));
SIG(pthread_attr_getschedpolicy, int, (const pthread_attr_t *, int *));
SIG(pthread_attr_setschedpolicy, int, (pthread_attr_t *, int));
SIG(pthread_attr_getschedparam, int, (const pthread_attr_t *, struct sched_param *));
SIG(pthread_attr_setschedparam, int, (pthread_attr_t *, const struct sched_param *));
SIG(pthread_attr_getinheritsched, int, (const pthread_attr_t *, int *));
SIG(pthread_attr_setinheritsched, int, (pthread_attr_t *, int));
SIG(pthread_barrier_init, int, (pthread_barrier_t *, const pthread_barrierattr_t *, unsigned));
SIG(pthread_barrier_destroy, int, (pthread_barrier_t *));
SIG(pthread_barrier_wait, int, (pthread_barrier_t *));
SIG(pthread_barrierattr_init, int, (pthread_barrierattr_t *));
SIG(pthread_barrierattr_destroy, int, (pthread_barrierattr_t *));
SIG(pthread_barrierattr_getpshared, int, (const pthread_barrierattr_t *, int *));
SIG(pthread_barrierattr_setpshared, int, (pthread_barrierattr_t *, int));
SIG(pthread_cancel, int, (pthread_t));
SIG(pthread_setcancelstate, int, (int, int *));
SIG(pthread_setcanceltype, int, (int, int *));
SIG(pthread_testcancel, void, (void));
SIG(pthread_cond_timedwait, int, (pthread_cond_t *, pthread_mutex_t *, const struct timespec *));
SIG(pthread_condattr_getclock, int, (const pthread_condattr_t *, clockid_t *));
SIG(pthread_condattr_setclock, int, (pthread_condattr_t *, clockid_t));
SIG(pthread_condattr_getpshared, int, (const pthread_condattr_t *, int *));
SIG(pthread_condattr_setpshared, int, (pthread_condattr_t *, int));
SIG(pthread_getconcurrency, int, (void));
SIG(pthread_setconcurrency, int, (int));
SIG(pthread_getcpuclockid, int, (pthread_t, clockid_t *));
SIG(pthread_getschedparam, int, (pthread_t, int *, struct sched_param *));
SIG(pthread_setschedparam, int, (pthread_t, int, const struct sched_param *));
SIG(pthread_setschedprio, int, (pthread_t, int));
SIG(pthread_key_create, int, (pthread_key_t *, void (*)(void *)));
SIG(pthread_key_delete, int, (pthread_key_t));
SIG(pthread_getspecific, void *, (pthread_key_t));
SIG(pthread_setspecific, int, (pthread_key_t, const void *));
SIG(pthread_mutex_consistent, int, (pthread_mutex_t *));
SIG(pthread_mutex_getprioceiling, int, (const pthread_mutex_t *, int *));
SIG(pthread_mutex_setprioceiling, int, (pthread_mutex_t *, int, int *));
SIG(pthread_mutex_timedlock, int, (pthread_mutex_t *, const struct timespec *));
SIG(pthread_mutexattr_getprioceiling, int, (const pthread_mutexattr_t *, int *));
SIG(pthread_mutexattr_setprioceiling, int, (pthread_mutexattr_t *, int));
SIG(pthread_mutexattr_getprotocol, int, (const pthread_mutexattr_t *, int *));
SIG(pthread_mutexattr_setprotocol, int, (pthread_mutexattr_t *, int));
SIG(pthread_mutexattr_getpshared, int, (const pthread_mutexattr_t *, int *));
SIG(pthread_mutexattr_setpshared, int, (pthread_mutexattr_t *, int));
SIG(pthread_mutexattr_getrobust, int, (const pthread_mutexattr_t *, int *));
SIG(pthread_mutexattr_setrobust, int, (pthread_mutexattr_t *, int));
SIG(pthread_mutexattr_gettype, int, (const pthread_mutexattr_t *, int *));
SIG(pthread_rwlock_init, int, (pthread_rwlock_t *, const pthread_rwlockattr_t *));
SIG(pthread_rwlock_destroy, int, (pthread_rwlock_t *));
SIG(pthread_rwlock_rdlock, int, (pthread_rwlock_t *));
SIG(pthread_rwlock_tryrdlock, int, (pthread_rwlock_t *));
SIG(pthread_rwlock_timedrdlock, int, (pthread_rwlock_t *, const struct timespec *));
SIG(pthread_rwlock_wrlock, int, (pthread_rwlock_t *));
SIG(pthread_rwlock_trywrlock, int, (pthread_rwlock_t *));
SIG(pthread_rwlock_timedwrlock, int, (pthread_rwlock_t *, const struct timespec *));
SIG(pthread_rwlock_unlock, int, (pthread_rwlock_t *));
SIG(pthread_rwlockattr_init, int, (pthread_rwlockattr_t *));
SIG(pthread_rwlockattr_destroy, int, (pthread_rwlockattr_t *));
SIG(pthread_rwlockattr_getpshared, int, (const pthread_rwlockattr_t *, int *));
SIG(pthread_rwlockattr_setpshared, int, (pthread_rwlockattr_t *, int));
SIG(pthread_spin_init, int, (pthread_spinlock_t *, int));
SIG(pthread_spin_destroy, int, (pthread_spinlock_t *));
SIG(pthread_spin_lock, int, (pthread_spinlock_t *));
SIG(pthread_spin_trylock, int, (pthread_spinlock_t *));
SIG(pthread_spin_unlock, int, (pthread_spinlock_t *));

_Static_assert(sizeof(pthread_cond_t) == 48, "pthread_cond_t size");
_Static_assert(sizeof(pthread_mutex_t) == (sizeof(long) == 8 ? 40 : 24), "pthread_mutex_t size");
_Static_assert(sizeof(pthread_attr_t) == (sizeof(long) == 8 ? 56 : 36), "pthread_attr_t size");
_Static_assert(sizeof(pthread_rwlock_t) == (sizeof(long) == 8 ? 56 : 32), "pthread_rwlock_t size");
_Static_assert(sizeof(pthread_barrier_t) == (sizeof(long) == 8 ? 32 : 20), "pthread_barrier_t size");

int main(void) {
#ifdef __x86_64__
    pthread_mutexattr_t ma;
    pthread_mutex_t m;
    pthread_rwlock_t rw;
    pthread_key_t k;
    int t = -1;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutexattr_gettype(&ma, &t);
    pthread_mutex_init(&m, &ma);
    pthread_mutex_lock(&m);
    pthread_mutex_unlock(&m);
    pthread_mutex_destroy(&m);
    pthread_mutexattr_destroy(&ma);
    pthread_rwlock_init(&rw, 0);
    pthread_rwlock_rdlock(&rw);
    pthread_rwlock_unlock(&rw);
    pthread_rwlock_destroy(&rw);
    pthread_key_create(&k, 0);
    pthread_setspecific(k, (void *)42);
    long v = (long)pthread_getspecific(k);
    pthread_key_delete(k);
    printf("%d %ld\n", t == PTHREAD_MUTEX_RECURSIVE, v);
#endif
    return 0;
}
