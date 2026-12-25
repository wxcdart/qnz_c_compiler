/* Sprint 1241: AArch32 public timespec and the separate thrd_sleep boundary. */
#if defined(__linux__) && defined(__arm__)
#include <stddef.h>
#include <time.h>
#if defined(ZEROCC_PTHREAD_TIMED_RUNTIME) && defined(ZEROCC_PHYSICAL_PTHREAD)
#include <pthread.h>
#elif !defined(_THREADS_H)
#include <threads.h>
#endif

_Static_assert(_Generic((time_t)0, long long: 1, default: 0), "AArch32 time_t is time64");
_Static_assert(sizeof(struct timespec) == 16 && _Alignof(struct timespec) == 8 &&
               offsetof(struct timespec, tv_nsec) == 8, "AArch32 time64 timespec layout");
_Static_assert(_Generic(((struct timespec *)0)->tv_nsec, long: 1, default: 0),
               "public nsec is a long, not the kernel int64_t");
#endif

#if defined(ZEROCC_SLEEP_RUNTIME) && defined(__linux__) && defined(__arm__)
#include <errno.h>

/* A kernel timer interrupts both providers without relying on a standalone
 * libc signal API. The numbers and records here are from the AArch32 UAPI. */
static volatile int got_alarm;
static void woke(int sig) { got_alarm = sig; }
struct arm_sigaction { void (*func)(int); unsigned long flags; void (*restorer)(void); unsigned long mask[2]; };
struct arm_kernel_time { long long sec, nsec; };
struct arm_timer_spec { struct arm_kernel_time interval, value; };

static int interrupted_sleep(void) {
    enum { SIGALRM_NUMBER = 14, CLOCK_MONOTONIC_NUMBER = 1 };
    enum { TIMER_CREATE = 257, TIMER_DELETE = 261, RT_SIGACTION = 174, TIMER_SETTIME64 = 409 };
    struct arm_sigaction action = {woke, 0, 0, {0, 0}};
    int timer = -1;
    struct arm_timer_spec alarm = {{0, 0}, {0, 200000000}};
    struct timespec req = {4294967299LL, 0}, rem = {99, 99};
    if (__zerocc_syscall(RT_SIGACTION, SIGALRM_NUMBER, (long)&action, 0, 8, 0, 0)) return 4;
    if (__zerocc_syscall(TIMER_CREATE, CLOCK_MONOTONIC_NUMBER, 0, (long)&timer, 0, 0, 0)) return 5;
    if (__zerocc_syscall(TIMER_SETTIME64, timer, 0, (long)&alarm, 0, 0, 0)) return 6;
    int rc = thrd_sleep(&req, &rem);
    if (__zerocc_syscall(TIMER_DELETE, timer, 0, 0, 0, 0, 0)) return 7;
    if (got_alarm != SIGALRM_NUMBER) return 8;
#ifdef ZEROCC_SLEEP_RAW
    if (rc != -EINTR) return 9;
#else
    if (rc != -1) return 9;
#endif
    if (rem.tv_sec < 4294967296LL || rem.tv_sec >= req.tv_sec ||
        rem.tv_nsec < 0 || rem.tv_nsec >= 1000000000L) return 10;
    return 0;
}

int main(void) {
    struct timespec duration = {0, 20000000};
    struct timespec remaining = {42, 7};
    /* Deliberately dirty the public padding, which neither provider may
     * interpret as the upper part of the kernel's nsec argument. */
    unsigned char *repr = (unsigned char *)&duration;
    for (unsigned i = 12; i < 16; i++) repr[i] = 0xff;
    if (thrd_sleep(&duration, &remaining) || remaining.tv_sec != 42 || remaining.tv_nsec != 7) return 1;
    duration.tv_nsec = 1000000000L;
#ifdef ZEROCC_SLEEP_RAW
    if (thrd_sleep(&duration, &remaining) != -EINVAL) return 2;
#else
    if (thrd_sleep(&duration, &remaining) != -2) return 2;
#endif
    if (remaining.tv_sec != 42 || remaining.tv_nsec != 7) return 3;
    return interrupted_sleep();
}
#elif defined(ZEROCC_CALENDAR_RUNTIME) && defined(__linux__) && defined(__arm__)
int main(void) {
    const time_t future = 2210000000LL; /* 2040-01-12 UTC */
    /* The existing virtual struct tm coverage gap is separate. Give musl
     * a full-size destination here to test the redirected call boundary. */
    union { struct tm value; unsigned char reserve[64]; } calendar;
    struct timespec clock, duration = {0, 20000000};
    time_t now;
    if (time(&now) != now || now <= 0) return 11;
    if (clock_gettime(CLOCK_MONOTONIC, &clock) || nanosleep(&duration, 0)) return 12;
    struct tm *u = gmtime(&future);
    if (!u || u->tm_year != 140) return 13;
    struct tm *l = localtime(&future);
    if (!l || l->tm_year != 140 || !ctime(&future)) return 14;
    if (gmtime_r(&future, &calendar.value) != &calendar.value || calendar.value.tm_year != 140) return 15;
    if (localtime_r(&future, &calendar.value) != &calendar.value || calendar.value.tm_year != 140) return 16;
    return 0;
}
#elif defined(ZEROCC_DIFFTIME_SYMBOL) && defined(__linux__) && defined(__arm__)
/* Kept separate: the no-libgcc AArch32 musl archive's __difftime64
 * requires the existing, unprovided __aeabi_l2d helper. */
int main(void) {
    return difftime(2210000000LL, 2209999999LL) != 1.0;
}
#elif defined(ZEROCC_CND_TIMED_RUNTIME) && defined(__linux__) && defined(__arm__)
int main(void) {
    cnd_t cond;
    mtx_t mutex;
    const struct timespec past = {1, 0};
    if (cnd_init(&cond) != thrd_success || mtx_init(&mutex, mtx_plain) != thrd_success) return 17;
    if (mtx_lock(&mutex) != thrd_success) return 18;
    int ret = cnd_timedwait(&cond, &mutex, &past);
    if (mtx_unlock(&mutex) != thrd_success) return 19;
    mtx_destroy(&mutex);
    cnd_destroy(&cond);
    return ret != thrd_timedout;
}
#elif defined(ZEROCC_PTHREAD_TIMED_RUNTIME) && defined(__linux__) && defined(__arm__)
#include <errno.h>
int main(void) {
#ifdef ZEROCC_PHYSICAL_PTHREAD
    pthread_cond_t cond;
    pthread_mutex_t mutex;
#else
    cnd_t cond;
    mtx_t mutex;
#endif
    const struct timespec past = {1, 0};
    if (pthread_cond_init(&cond, 0) || pthread_mutex_init(&mutex, 0)) return 20;
    if (pthread_mutex_lock(&mutex)) return 21;
    int ret = pthread_cond_timedwait(&cond, &mutex, &past);
    if (pthread_mutex_unlock(&mutex)) return 22;
    pthread_mutex_destroy(&mutex);
    pthread_cond_destroy(&cond);
    return ret != ETIMEDOUT;
}
#else
int main(void) { return 0; }
#endif
