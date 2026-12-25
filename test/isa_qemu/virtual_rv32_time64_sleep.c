/* Sprint 1240: RV32 public timespec and the separate thrd_sleep boundary. */
#if defined(__linux__) && defined(__riscv) && __riscv_xlen == 32
#include <stddef.h>
#include <time.h>
#include <threads.h>

_Static_assert(_Generic((time_t)0, long long: 1, default: 0), "RV32 time_t is time64");
_Static_assert(sizeof(struct timespec) == 16 && _Alignof(struct timespec) == 8 &&
               offsetof(struct timespec, tv_nsec) == 8, "RV32 time64 timespec layout");
_Static_assert(_Generic(((struct timespec *)0)->tv_nsec, long: 1, default: 0),
               "public nsec is a long, not the kernel int64_t");
#endif

#if defined(ZEROCC_SLEEP_RUNTIME) && defined(__linux__) && defined(__riscv) && __riscv_xlen == 32
#include <errno.h>

/* A kernel timer interrupts both providers without relying on a standalone
 * libc signal API. The numbers and records here are from the RV32 UAPI. */
static volatile int got_alarm;
static void woke(int sig) { got_alarm = sig; }
struct rv32_sigaction { void (*func)(int); unsigned long flags; unsigned long mask[2]; };
struct rv32_kernel_time { long long sec, nsec; };
struct rv32_timer_spec { struct rv32_kernel_time interval, value; };

static int interrupted_sleep(void) {
    enum { SIGALRM_NUMBER = 14, CLOCK_MONOTONIC_NUMBER = 1 };
    enum { TIMER_CREATE = 107, TIMER_DELETE = 111, RT_SIGACTION = 134, TIMER_SETTIME64 = 409 };
    struct rv32_sigaction action = {woke, 0, {0, 0}};
    int timer = -1;
    struct rv32_timer_spec alarm = {{0, 0}, {0, 200000000}};
    struct timespec req = {3, 0}, rem = {99, 99};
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
    if (rem.tv_sec < 0 || rem.tv_sec >= 3 || rem.tv_nsec < 0 || rem.tv_nsec >= 1000000000L) return 10;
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
#else
int main(void) { return 0; }
#endif
