#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_PTHREAD_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_PTHREAD_H

#include "zero_cc/core/virtual_headers_signal.h"
#include "zero_cc/core/virtual_headers_time.h"
#include "zero_cc/core/virtual_headers_alltypes.h"

/* Shared with sys/types.h, where musl declares them too.  One guard per type,
 * named as in musl's bits/alltypes.h, so a sysroot <pthread.h> and this
 * <sys/types.h> do not declare the same union twice. */
#define ZC_PTHREAD_SYNC_TYPES \
    ZC_TYPE("pthread_mutex_t", "typedef union { char __size[sizeof(long) == 8 ? 40 : 24]; long __align; } pthread_mutex_t;") \
    ZC_TYPE("pthread_mutexattr_t", "typedef union { char __size[4]; int __align; } pthread_mutexattr_t;") \
    ZC_TYPE("pthread_cond_t", "typedef union { char __size[48]; void *__align; } pthread_cond_t;") \
    ZC_TYPE("pthread_condattr_t", "typedef union { char __size[4]; int __align; } pthread_condattr_t;") \
    ZC_TYPE("pthread_rwlock_t", "typedef union { char __size[sizeof(long) == 8 ? 56 : 32]; long __align; } pthread_rwlock_t;") \
    ZC_TYPE("pthread_rwlockattr_t", "typedef union { char __size[8]; int __align; } pthread_rwlockattr_t;") \
    ZC_TYPE("pthread_barrier_t", "typedef union { char __size[sizeof(long) == 8 ? 32 : 20]; long __align; } pthread_barrier_t;") \
    ZC_TYPE("pthread_barrierattr_t", "typedef union { char __size[4]; int __align; } pthread_barrierattr_t;") \
    ZC_TYPE("pthread_spinlock_t", "typedef int pthread_spinlock_t;") \
    ZC_TYPE("pthread_key_t", "typedef unsigned int pthread_key_t;") \
    ZC_TYPE("pthread_once_t", "typedef int pthread_once_t;")

/* Owns the virtual pthread.h payload (Sprint 1445). Opaque object sizes
 * match musl on LP64 and ILP32; ARM time64 redirects match musl __REDIR. */
static inline const char *zc_builtin_pthread_h(void) {
    return
        "#ifndef _PTHREAD_H\n#define _PTHREAD_H 1\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        ZC_TIME_TIMESPEC
        ZC_TIME_T64_MACRO
        ZC_SIGNAL_PTHREAD_T
        "#ifndef __DEFINED_clockid_t\ntypedef int clockid_t;\n#define __DEFINED_clockid_t\n#endif\n"
        ZC_SIGNAL_PTHREAD_ATTR_T
        ZC_PTHREAD_SYNC_TYPES
        "#ifndef __DEFINED_struct_sched_param\n"
        "#ifndef _BITS_TYPES_STRUCT_SCHED_PARAM\n#define _BITS_TYPES_STRUCT_SCHED_PARAM 1\n"
        "#if defined(__arm__)\n"
        "struct sched_param { int sched_priority; int __reserved1; long __reserved2[4]; int __reserved3; };\n"
        "#else\n"
        "struct sched_param { int sched_priority; int __reserved1;"
        " struct { __INT64_TYPE__ __reserved1; long __reserved2; } __reserved2[2]; int __reserved3; };\n"
        "#endif\n"
        "#endif\n"
        "#define __DEFINED_struct_sched_param\n#endif\n"
        "#if defined(_GNU_SOURCE) && !defined(__DEFINED_cpu_set_t)\n#define __DEFINED_cpu_set_t\n"
        "typedef struct cpu_set_t { unsigned long __bits[128 / sizeof(long)]; } cpu_set_t;\n"
        "#define __ZC_CPU_W(i) ((i) / (8 * sizeof(long)))\n"
        "#define __ZC_CPU_B(i) (1UL << ((i) % (8 * sizeof(long))))\n"
        "#define CPU_ZERO(s) __builtin_memset((s), 0, sizeof(cpu_set_t))\n"
        "#define CPU_SET(i, s) ((s)->__bits[__ZC_CPU_W(i)] |= __ZC_CPU_B(i))\n"
        "#define CPU_CLR(i, s) ((s)->__bits[__ZC_CPU_W(i)] &= ~__ZC_CPU_B(i))\n"
        "#define CPU_ISSET(i, s) (((s)->__bits[__ZC_CPU_W(i)] & __ZC_CPU_B(i)) != 0)\n"
        "#endif\n"
        "#define PTHREAD_CREATE_JOINABLE 0\n#define PTHREAD_CREATE_DETACHED 1\n"
        "#define PTHREAD_MUTEX_NORMAL 0\n#define PTHREAD_MUTEX_DEFAULT 0\n"
        "#define PTHREAD_MUTEX_RECURSIVE 1\n#define PTHREAD_MUTEX_ERRORCHECK 2\n"
        "#define PTHREAD_MUTEX_STALLED 0\n#define PTHREAD_MUTEX_ROBUST 1\n"
        "#define PTHREAD_PRIO_NONE 0\n#define PTHREAD_PRIO_INHERIT 1\n#define PTHREAD_PRIO_PROTECT 2\n"
        "#define PTHREAD_INHERIT_SCHED 0\n#define PTHREAD_EXPLICIT_SCHED 1\n"
        "#define PTHREAD_SCOPE_SYSTEM 0\n#define PTHREAD_SCOPE_PROCESS 1\n"
        "#define PTHREAD_PROCESS_PRIVATE 0\n#define PTHREAD_PROCESS_SHARED 1\n"
        "#define PTHREAD_ONCE_INIT 0\n"
        "#define PTHREAD_MUTEX_INITIALIZER { 0 }\n"
        "#define PTHREAD_RWLOCK_INITIALIZER { 0 }\n"
        "#define PTHREAD_COND_INITIALIZER { { 0 } }\n"
        "#define PTHREAD_CANCEL_ENABLE 0\n#define PTHREAD_CANCEL_DISABLE 1\n#define PTHREAD_CANCEL_MASKED 2\n"
        "#define PTHREAD_CANCEL_DEFERRED 0\n#define PTHREAD_CANCEL_ASYNCHRONOUS 1\n"
        "#define PTHREAD_CANCELED ((void *)-1)\n"
        "#define PTHREAD_BARRIER_SERIAL_THREAD (-1)\n"
        "int pthread_create(pthread_t *restrict thread, const pthread_attr_t *restrict attr, void *(*start_routine)(void *), void *restrict arg);\n"
        "int pthread_detach(pthread_t thread);\n"
        "_Noreturn void pthread_exit(void *retval);\n"
        "int pthread_join(pthread_t thread, void **retval);\n"
        "pthread_t pthread_self(void);\n"
        "int pthread_equal(pthread_t a, pthread_t b);\n"
        "int pthread_setcancelstate(int state, int *oldstate);\n"
        "int pthread_setcanceltype(int type, int *oldtype);\n"
        "void pthread_testcancel(void);\n"
        "int pthread_cancel(pthread_t thread);\n"
        "int pthread_getschedparam(pthread_t thread, int *restrict policy, struct sched_param *restrict param);\n"
        "int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param *param);\n"
        "int pthread_setschedprio(pthread_t thread, int prio);\n"
        "int pthread_once(pthread_once_t *once_control, void (*init_routine)(void));\n"
        "int pthread_mutex_init(pthread_mutex_t *restrict mutex, const pthread_mutexattr_t *restrict attr);\n"
        "int pthread_mutex_lock(pthread_mutex_t *mutex);\n"
        "int pthread_mutex_unlock(pthread_mutex_t *mutex);\n"
        "int pthread_mutex_trylock(pthread_mutex_t *mutex);\n"
        "int pthread_mutex_timedlock(pthread_mutex_t *restrict mutex, const struct timespec *restrict abs_timeout) __ZC_T64(\"__pthread_mutex_timedlock_time64\");\n"
        "int pthread_mutex_destroy(pthread_mutex_t *mutex);\n"
        "int pthread_mutex_consistent(pthread_mutex_t *mutex);\n"
        "int pthread_mutex_getprioceiling(const pthread_mutex_t *restrict mutex, int *restrict prioceiling);\n"
        "int pthread_mutex_setprioceiling(pthread_mutex_t *restrict mutex, int prioceiling, int *restrict old_ceiling);\n"
        "int pthread_cond_init(pthread_cond_t *restrict cond, const pthread_condattr_t *restrict attr);\n"
        "int pthread_cond_destroy(pthread_cond_t *cond);\n"
        "int pthread_cond_wait(pthread_cond_t *restrict cond, pthread_mutex_t *restrict mutex);\n"
        "int pthread_cond_timedwait(pthread_cond_t *restrict cond, pthread_mutex_t *restrict mutex, const struct timespec *restrict abstime) __ZC_T64(\"__pthread_cond_timedwait_time64\");\n"
        "int pthread_cond_broadcast(pthread_cond_t *cond);\n"
        "int pthread_cond_signal(pthread_cond_t *cond);\n"
        "int pthread_rwlock_init(pthread_rwlock_t *restrict rwlock, const pthread_rwlockattr_t *restrict attr);\n"
        "int pthread_rwlock_destroy(pthread_rwlock_t *rwlock);\n"
        "int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock);\n"
        "int pthread_rwlock_tryrdlock(pthread_rwlock_t *rwlock);\n"
        "int pthread_rwlock_timedrdlock(pthread_rwlock_t *restrict rwlock, const struct timespec *restrict abs_timeout) __ZC_T64(\"__pthread_rwlock_timedrdlock_time64\");\n"
        "int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock);\n"
        "int pthread_rwlock_trywrlock(pthread_rwlock_t *rwlock);\n"
        "int pthread_rwlock_timedwrlock(pthread_rwlock_t *restrict rwlock, const struct timespec *restrict abs_timeout) __ZC_T64(\"__pthread_rwlock_timedwrlock_time64\");\n"
        "int pthread_rwlock_unlock(pthread_rwlock_t *rwlock);\n"
        "int pthread_spin_init(pthread_spinlock_t *lock, int pshared);\n"
        "int pthread_spin_destroy(pthread_spinlock_t *lock);\n"
        "int pthread_spin_lock(pthread_spinlock_t *lock);\n"
        "int pthread_spin_trylock(pthread_spinlock_t *lock);\n"
        "int pthread_spin_unlock(pthread_spinlock_t *lock);\n"
        "int pthread_barrier_init(pthread_barrier_t *restrict barrier, const pthread_barrierattr_t *restrict attr, unsigned count);\n"
        "int pthread_barrier_destroy(pthread_barrier_t *barrier);\n"
        "int pthread_barrier_wait(pthread_barrier_t *barrier);\n"
        "int pthread_key_create(pthread_key_t *key, void (*destructor)(void *));\n"
        "int pthread_key_delete(pthread_key_t key);\n"
        "void *pthread_getspecific(pthread_key_t key);\n"
        "int pthread_setspecific(pthread_key_t key, const void *value);\n"
        "int pthread_attr_init(pthread_attr_t *attr);\n"
        "int pthread_attr_destroy(pthread_attr_t *attr);\n"
        "int pthread_attr_getguardsize(const pthread_attr_t *restrict attr, size_t *restrict guardsize);\n"
        "int pthread_attr_setguardsize(pthread_attr_t *attr, size_t guardsize);\n"
        "int pthread_attr_getstacksize(const pthread_attr_t *restrict attr, size_t *restrict stacksize);\n"
        "int pthread_attr_setstacksize(pthread_attr_t *attr, size_t stacksize);\n"
        "int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *detachstate);\n"
        "int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate);\n"
        "int pthread_attr_getstack(const pthread_attr_t *restrict attr, void **restrict stackaddr, size_t *restrict stacksize);\n"
        "int pthread_attr_setstack(pthread_attr_t *attr, void *stackaddr, size_t stacksize);\n"
        "int pthread_attr_getscope(const pthread_attr_t *restrict attr, int *restrict contentionscope);\n"
        "int pthread_attr_setscope(pthread_attr_t *attr, int contentionscope);\n"
        "int pthread_attr_getschedpolicy(const pthread_attr_t *restrict attr, int *restrict policy);\n"
        "int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy);\n"
        "int pthread_attr_getschedparam(const pthread_attr_t *restrict attr, struct sched_param *restrict param);\n"
        "int pthread_attr_setschedparam(pthread_attr_t *restrict attr, const struct sched_param *restrict param);\n"
        "int pthread_attr_getinheritsched(const pthread_attr_t *restrict attr, int *restrict inheritsched);\n"
        "int pthread_attr_setinheritsched(pthread_attr_t *attr, int inheritsched);\n"
        "int pthread_mutexattr_destroy(pthread_mutexattr_t *attr);\n"
        "int pthread_mutexattr_getprioceiling(const pthread_mutexattr_t *restrict attr, int *restrict prioceiling);\n"
        "int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *restrict attr, int *restrict protocol);\n"
        "int pthread_mutexattr_getpshared(const pthread_mutexattr_t *restrict attr, int *restrict pshared);\n"
        "int pthread_mutexattr_getrobust(const pthread_mutexattr_t *restrict attr, int *restrict robust);\n"
        "int pthread_mutexattr_gettype(const pthread_mutexattr_t *restrict attr, int *restrict type);\n"
        "int pthread_mutexattr_init(pthread_mutexattr_t *attr);\n"
        "int pthread_mutexattr_setprioceiling(pthread_mutexattr_t *attr, int prioceiling);\n"
        "int pthread_mutexattr_setprotocol(pthread_mutexattr_t *attr, int protocol);\n"
        "int pthread_mutexattr_setpshared(pthread_mutexattr_t *attr, int pshared);\n"
        "int pthread_mutexattr_setrobust(pthread_mutexattr_t *attr, int robust);\n"
        "int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type);\n"
        "int pthread_condattr_init(pthread_condattr_t *attr);\n"
        "int pthread_condattr_destroy(pthread_condattr_t *attr);\n"
        "int pthread_condattr_setclock(pthread_condattr_t *attr, clockid_t clock_id);\n"
        "int pthread_condattr_setpshared(pthread_condattr_t *attr, int pshared);\n"
        "int pthread_condattr_getclock(const pthread_condattr_t *restrict attr, clockid_t *restrict clock_id);\n"
        "int pthread_condattr_getpshared(const pthread_condattr_t *restrict attr, int *restrict pshared);\n"
        "int pthread_rwlockattr_init(pthread_rwlockattr_t *attr);\n"
        "int pthread_rwlockattr_destroy(pthread_rwlockattr_t *attr);\n"
        "int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *attr, int pshared);\n"
        "int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *restrict attr, int *restrict pshared);\n"
        "int pthread_barrierattr_destroy(pthread_barrierattr_t *attr);\n"
        "int pthread_barrierattr_getpshared(const pthread_barrierattr_t *restrict attr, int *restrict pshared);\n"
        "int pthread_barrierattr_init(pthread_barrierattr_t *attr);\n"
        "int pthread_barrierattr_setpshared(pthread_barrierattr_t *attr, int pshared);\n"
        /* Four words: glibc's _pthread_cleanup_buffer; musl's __ptcb uses three.
         * Both libcs run these on pthread_exit and cancellation. */
        "struct __ptcb { void *__zc_cb[4]; };\n"
        "void _pthread_cleanup_push(struct __ptcb *, void (*)(void *), void *);\n"
        "void _pthread_cleanup_pop(struct __ptcb *, int);\n"
        "#define pthread_cleanup_push(f, x) do { struct __ptcb __zc_ptcb; _pthread_cleanup_push(&__zc_ptcb, (f), (x));\n"
        "#define pthread_cleanup_pop(r) _pthread_cleanup_pop(&__zc_ptcb, (r)); } while (0)\n"
        "int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void));\n"
        "int pthread_getconcurrency(void);\n"
        "int pthread_setconcurrency(int new_level);\n"
        "int pthread_getcpuclockid(pthread_t thread, clockid_t *clock_id);\n"
        "#endif\n";
}

#endif
