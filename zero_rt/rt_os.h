/* zero_rt internal OS-boundary layer.
 *
 * Every OS operation goes through the __zerocc_syscall builtin (the only
 * machine-code surface of the runtime; everything above this layer is
 * plain C compiled by ZeroCC itself).
 *
 * Per-ISA syscall tables: the Makefile defines RT_TARGET_AARCH64 or
 * RT_TARGET_RISCV when cross-building zero_rt.a for those targets; the
 * default (no define) is the x86-64 table.
 */
#ifndef ZERO_RT_OS_H
#define ZERO_RT_OS_H

#include <stdint.h>

#ifndef RT_TARGET_AARCH64
#if defined(__aarch64__)
#define RT_TARGET_AARCH64 1
#else
#define RT_TARGET_AARCH64 0
#endif
#endif
#ifndef RT_TARGET_AARCH32
#if defined(__arm__)
#define RT_TARGET_AARCH32 1
#else
#define RT_TARGET_AARCH32 0
#endif
#endif
#ifndef RT_TARGET_RISCV
#if defined(__riscv)
#define RT_TARGET_RISCV 1
#else
#define RT_TARGET_RISCV 0
#endif
#endif

/* Only the Linux user ABI consumes this public time64 boundary. */
#if RT_TARGET_AARCH32 && defined(__linux__)
#define RT_LINUX_ARM_TIME64 1
#else
#define RT_LINUX_ARM_TIME64 0
#endif
#define RT_LINUX_32_TIME64 (RT_LINUX_ARM_TIME64 || (RT_TARGET_RISCV && __riscv_xlen == 32))

#if RT_TARGET_AARCH64
/* Linux aarch64 syscall numbers. */
#define RT_SYS_FACCESSAT   48
#define RT_SYS_OPENAT      56
#define RT_SYS_CLOSE       57
#define RT_SYS_LSEEK       62
#define RT_SYS_TRUNCATE    45
#define RT_SYS_FTRUNCATE   46
#define RT_SYS_READ        63
#define RT_SYS_WRITE       64
#define RT_SYS_READLINKAT  78
#define RT_SYS_NEWFSTATAT  79
#define RT_SYS_EXIT        93
#define RT_SYS_EXIT_GROUP  94
#define RT_SYS_FUTEX       98
#define RT_SYS_NANOSLEEP   101
#define RT_SYS_SCHED_YIELD 124
#define RT_SYS_GETPID      172
#define RT_SYS_GETTID      178
#define RT_SYS_BRK         214
#define RT_SYS_MUNMAP      215
#define RT_SYS_CLONE       220
#define RT_SYS_MMAP        222
#define RT_SYS_MPROTECT    226
#define RT_HAS_BRK         1
#elif RT_TARGET_AARCH32
/* Linux ARM 32-bit (EABI) syscall numbers. */
#define RT_SYS_EXIT        1
#define RT_SYS_READ        3
#define RT_SYS_WRITE       4
#define RT_SYS_OPEN        5
#define RT_SYS_CLOSE       6
#define RT_SYS_LSEEK       19
#define RT_SYS_TRUNCATE    193  /* truncate64 */
#define RT_SYS_FTRUNCATE   194  /* ftruncate64 */
#define RT_SYS_LLSEEK      140  /* _llseek */
#define RT_SYS_GETPID      20
#define RT_SYS_ACCESS      33
#define RT_SYS_BRK         45
#define RT_SYS_READLINK    85
#define RT_SYS_MUNMAP      91
#define RT_SYS_STAT        106
#define RT_SYS_LSTAT       107
#define RT_SYS_FSTAT       108
#define RT_SYS_CLONE       120
#define RT_SYS_MPROTECT    125
#define RT_SYS_SCHED_YIELD 158
#define RT_SYS_NANOSLEEP   162
#define RT_SYS_MMAP        192   /* mmap2 */
#define RT_SYS_GETTID      224
#define RT_SYS_FUTEX       240
#define RT_SYS_EXIT_GROUP  248
#define RT_SYS_STATX        397
#define RT_SYS_CLOCK_NANOSLEEP_TIME64 407
#define RT_SYS_FUTEX_TIME64 422
#define RT_HAS_BRK         1
#elif RT_TARGET_RISCV
/* Linux RISC-V (rv32 and rv64 share the syscall table). */
#define RT_SYS_FACCESSAT   48
#define RT_SYS_OPENAT      56
#define RT_SYS_CLOSE       57
#define RT_SYS_LSEEK       62
#define RT_SYS_TRUNCATE    45
#define RT_SYS_FTRUNCATE   46
#define RT_SYS_READ        63
#define RT_SYS_WRITE       64
#define RT_SYS_READLINKAT  78
#define RT_SYS_NEWFSTATAT  79
#define RT_SYS_EXIT        93
#define RT_SYS_EXIT_GROUP  94
#define RT_SYS_FUTEX       98
#define RT_SYS_NANOSLEEP   101
#define RT_SYS_SCHED_YIELD 124
#define RT_SYS_GETPID      172
#define RT_SYS_GETTID      178
#define RT_SYS_BRK         214
#define RT_SYS_MUNMAP      215
#define RT_SYS_CLONE       220
#define RT_SYS_MMAP        222
#define RT_SYS_MPROTECT    226
#if __riscv_xlen == 32
#define RT_SYS_LLSEEK       62
#define RT_SYS_STATX        291
#define RT_SYS_CLOCK_NANOSLEEP_TIME64 407
#endif
#define RT_SYS_FUTEX_TIME64 422
#define RT_HAS_BRK         1
#else
/* Linux x86-64 syscall numbers. */
#define RT_SYS_READ        0
#define RT_SYS_WRITE       1
#define RT_SYS_OPEN        2
#define RT_SYS_CLOSE       3
#define RT_SYS_STAT        4
#define RT_SYS_FSTAT       5
#define RT_SYS_LSEEK       8
#define RT_SYS_TRUNCATE    76
#define RT_SYS_FTRUNCATE   77
#define RT_SYS_MMAP        9
#define RT_SYS_MPROTECT    10
#define RT_SYS_MUNMAP      11
#define RT_SYS_BRK         12
#define RT_SYS_ACCESS      21
#define RT_SYS_SCHED_YIELD 24
#define RT_SYS_NANOSLEEP   35
#define RT_SYS_GETPID      39
#define RT_SYS_CLONE       56
#define RT_SYS_EXIT        60
#define RT_SYS_READLINK    89
#define RT_SYS_ARCH_PRCTL  158
#define RT_ARCH_SET_FS     0x1002
#define RT_SYS_GETTID      186
#define RT_SYS_FUTEX       202
#define RT_SYS_EXIT_GROUP  231
#define RT_HAS_BRK         1
#endif

/* mmap(2) and mprotect(2) constants */
#define RT_PROT_NONE      0
#define RT_PROT_READ      1
#define RT_PROT_WRITE     2
#define RT_PROT_EXEC      4
#define RT_MAP_SHARED     0x01
#define RT_MAP_PRIVATE    0x02
#define RT_MAP_ANONYMOUS  0x20
#define RT_MAP_FAILED     ((void *)-1)

/* Linux clone(2) flags */
#define RT_CLONE_VM             0x00000100UL
#define RT_CLONE_FS             0x00000200UL
#define RT_CLONE_FILES          0x00000400UL
#define RT_CLONE_SIGHAND        0x00000800UL
#define RT_CLONE_THREAD         0x00010000UL
#define RT_CLONE_SYSVSEM        0x00040000UL
#define RT_CLONE_SETTLS         0x00080000UL
#define RT_CLONE_PARENT_SETTID  0x00100000UL
#define RT_CLONE_CHILD_CLEARTID 0x00200000UL

/* Linux futex(2) operations */
#define RT_FUTEX_WAIT           0
#define RT_FUTEX_WAKE           1
#define RT_FUTEX_PRIVATE_FLAG   128
#define RT_FUTEX_WAIT_PRIVATE   (RT_FUTEX_WAIT | RT_FUTEX_PRIVATE_FLAG)
#define RT_FUTEX_WAKE_PRIVATE   (RT_FUTEX_WAKE | RT_FUTEX_PRIVATE_FLAG)

int       zeroc_rt_read(int fd, void *buf, uint64_t count);
int       zeroc_rt_write(int fd, const void *buf, uint64_t count);
uintptr_t zeroc_rt_brk(uintptr_t addr);      /* 0 = query current break */
int       zeroc_rt_getpid(void);
void      zeroc_rt_exit_group(int code);    /* does not return */
int       zeroc_rt_arch_prctl(int code, unsigned long addr);

/* Threading and memory management OS boundary */
long      zeroc_rt_clone(int (*fn)(void *), void *child_stack, unsigned long flags,
                         void *arg, int *ptid, void *tls, int *ctid);
int       zeroc_rt_futex_wait(int *uaddr, int val, const void *timeout);
int       zeroc_rt_futex_wake(int *uaddr, int count);
void     *zeroc_rt_mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset);
int       zeroc_rt_munmap(void *addr, size_t length);
int       zeroc_rt_mprotect(void *addr, size_t length, int prot);
int       zeroc_rt_sched_yield(void);
int       zeroc_rt_gettid(void);
void      zeroc_rt_exit(int status);        /* does not return */
int       zeroc_rt_nanosleep(const void *req, void *rem);
#if RT_LINUX_ARM_TIME64
int       zeroc_rt_nanosleep_time64(const void *req, void *rem);
#endif

/* -fsanitize=leak (Sprint 169): freestanding atexit leak report.
 * zeroc_rt_leak_report_set(1) enables the "still allocated at exit" report
 * from the zero_rt heap (called by zeroc_leak_main_wrapper, the --zerocc-link
 * stub target when -fsanitize=leak is passed); zeroc_rt_leak_ignore marks an
 * intentionally-resident block so the report skips it. The report prints to
 * fd 2 and requests exit code 23 (LSan's convention) when the program would
 * otherwise exit 0. Freestanding-only: host-linked builds never pull the
 * zero_rt heap in, so these are inactive there. */
void      zeroc_rt_leak_report_set(int on);
void      zeroc_rt_leak_ignore(void *ptr);
/* exit() substitutes `code` for a 0 exit (set from an atexit handler, e.g.
 * the leak report). A non-zero exit the program already chose is kept. */
void      zeroc_rt_set_exit_override(int code);

#endif /* ZERO_RT_OS_H */
