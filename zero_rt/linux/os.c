/* zero_rt OS boundary: raw syscalls via __zerocc_syscall.
 *
 * Syscall argument registers are handled by the compiler backend
 * (x86-64: eax/rdi/rsi/rdx/r10/r8/r9, aarch64: x8/x0-x5, RISC-V:
 * a7/a0-a5); this file is pure C.
 */
#include "rt_os.h"

#include <sys/types.h>

#if RT_LINUX_32_TIME64
#include <errno.h>
#include <stddef.h>
#if RT_LINUX_ARM_TIME64
/* Keep public time64 declarations separate from the legacy definitions
 * in this TU. The struct token is also renamed by the macro. */
#define stat rt_arm_stat_record
#define fstat rt_arm_public_fstat
#include <sys/stat.h>
#undef fstat
#undef stat
typedef struct rt_arm_stat_record RtTime64Stat;
#else
#include <sys/stat.h>
typedef struct stat RtTime64Stat;
#endif
#endif

static long linux_read(int fd, void *buf, size_t count) {
    return __zerocc_syscall(RT_SYS_READ, (long)fd, (long)buf, (long)count, 0, 0, 0);
}

static long linux_write(int fd, const void *buf, size_t count) {
    return __zerocc_syscall(RT_SYS_WRITE, (long)fd, (long)buf, (long)count, 0, 0, 0);
}

int zeroc_rt_read(int fd, void *buf, uint64_t count) {
    return (int)linux_read(fd, buf, (size_t)count);
}

int zeroc_rt_write(int fd, const void *buf, uint64_t count) {
    return (int)linux_write(fd, buf, (size_t)count);
}

#if RT_HAS_BRK

/* The raw brk syscall returns the OLD break on success and -ENOMEM
 * (wrapped to a huge unsigned) on failure. The heap's contract is
 * "brk(end) returns end on success, the current break on failure", so
 * translate: query first, then compare the return against the query. */
uintptr_t zeroc_rt_brk(uintptr_t addr) {
    long cur = __zerocc_syscall(RT_SYS_BRK, 0, 0, 0, 0, 0, 0);
    if (addr == 0) return (uintptr_t)cur;
    long ret = __zerocc_syscall(RT_SYS_BRK, (long)addr, 0, 0, 0, 0, 0);
    if (ret < 0 && ret >= -4095) return (uintptr_t)cur;  /* -ENOMEM: failure */
    return addr;                          /* success: the requested break */
}

#else

/* aarch64 has no brk syscall: emulate the program break as a grow-only
 * cursor over a pre-mapped anonymous arena (64 MiB covers the test and
 * demo workloads; the heap's own 2^48 guard caps it long before). */
#define RT_ARENA_SIZE (64ULL * 1024 * 1024)

static uintptr_t arena_base = 0;
static uintptr_t arena_cur = 0;

uintptr_t zeroc_rt_brk(uintptr_t addr) {
    if (arena_base == 0) {
        long p = __zerocc_syscall(RT_SYS_MMAP, 0, RT_ARENA_SIZE,
                                  RT_PROT_READ | RT_PROT_WRITE,
                                  RT_MAP_PRIVATE | RT_MAP_ANONYMOUS,
                                  (long)-1, 0);
        if (p < 0 && p >= -4095) return 0;   /* mmap error */
        arena_base = (uintptr_t)p;
        arena_cur = (uintptr_t)p;
    }
    if (addr == 0) return arena_cur;
    if (addr < arena_cur || addr > arena_base + RT_ARENA_SIZE) return arena_cur;
    arena_cur = addr;
    return arena_cur;
}

#endif

int zeroc_rt_getpid(void) {
    return (int)__zerocc_syscall(RT_SYS_GETPID, 0, 0, 0, 0, 0, 0);
}

void zeroc_rt_exit_group(int code) {
    __zerocc_syscall(RT_SYS_EXIT_GROUP, (long)code, 0, 0, 0, 0, 0);
    for (;;) { } /* unreachable */
}

int zeroc_rt_arch_prctl(int code, unsigned long addr) {
#if !RT_TARGET_AARCH64 && !RT_TARGET_AARCH32 && !RT_TARGET_RISCV
    return (int)__zerocc_syscall(RT_SYS_ARCH_PRCTL, (long)code, (long)addr, 0, 0, 0, 0);
#else
    (void)code; (void)addr;
    return -1;
#endif
}

long zeroc_rt_clone(int (*fn)(void *), void *child_stack, unsigned long flags,
                    void *arg, int *ptid, void *tls, int *ctid) {
    /* Align stack to 16 bytes */
    uintptr_t sp = ((uintptr_t)child_stack) & ~15UL;
#if (defined(__riscv) && __riscv_xlen == 32) || defined(__arm__) || RT_TARGET_AARCH32
    uint32_t *p = (uint32_t *)sp;
    *--p = 0; /* padding to maintain 16-byte alignment */
    *--p = 0;
    *--p = (uint32_t)(uintptr_t)arg;
    *--p = (uint32_t)(uintptr_t)fn;
    sp = (uintptr_t)p;
#else
    uint64_t *p = (uint64_t *)sp;
    *--p = (uint64_t)(uintptr_t)arg;
    *--p = (uint64_t)(uintptr_t)fn;
    sp = (uintptr_t)p;
#endif
    return __zerocc_clone(flags, (void *)sp, ptid, tls, ctid);
}

int zeroc_rt_futex_wait(int *uaddr, int val, const void *timeout) {
    long ret = __zerocc_syscall(RT_SYS_FUTEX, (long)uaddr, (long)RT_FUTEX_WAIT,
                                (long)val, (long)timeout, 0, 0);
#ifdef RT_SYS_FUTEX_TIME64
    if (ret == -38 /* -ENOSYS */) {
        ret = __zerocc_syscall(RT_SYS_FUTEX_TIME64, (long)uaddr, (long)RT_FUTEX_WAIT,
                               (long)val, (long)timeout, 0, 0);
    }
#endif
    return (int)ret;
}

int zeroc_rt_futex_wake(int *uaddr, int count) {
    long ret = __zerocc_syscall(RT_SYS_FUTEX, (long)uaddr, (long)RT_FUTEX_WAKE,
                                (long)count, 0, 0, 0);
#ifdef RT_SYS_FUTEX_TIME64
    if (ret == -38 /* -ENOSYS */) {
        ret = __zerocc_syscall(RT_SYS_FUTEX_TIME64, (long)uaddr, (long)RT_FUTEX_WAKE,
                               (long)count, 0, 0, 0);
    }
#endif
    return (int)ret;
}

void *zeroc_rt_mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset) {
#if RT_TARGET_AARCH32 || (RT_TARGET_RISCV && __riscv_xlen == 32)
    /* mmap2 takes the offset in 4096-byte units, held in one register. */
    if (offset < 0 || (offset & 4095) != 0 || (offset >> 12) > (int64_t)UINT32_MAX) {
        return RT_MAP_FAILED;
    }
    long ret = __zerocc_syscall(RT_SYS_MMAP, (long)addr, (long)length,
                                (long)prot, (long)flags, (long)fd, (long)(offset >> 12));
#else
    long ret = __zerocc_syscall(RT_SYS_MMAP, (long)addr, (long)length,
                                (long)prot, (long)flags, (long)fd, (long)offset);
#endif
    if (ret < 0 && ret >= -4095) {
        return RT_MAP_FAILED;
    }
    return (void *)ret;
}

int zeroc_rt_munmap(void *addr, size_t length) {
    return (int)__zerocc_syscall(RT_SYS_MUNMAP, (long)addr, (long)length, 0, 0, 0, 0);
}

int zeroc_rt_mprotect(void *addr, size_t length, int prot) {
    return (int)__zerocc_syscall(RT_SYS_MPROTECT, (long)addr, (long)length, (long)prot, 0, 0, 0);
}

int zeroc_rt_sched_yield(void) {
    return (int)__zerocc_syscall(RT_SYS_SCHED_YIELD, 0, 0, 0, 0, 0, 0);
}

int zeroc_rt_gettid(void) {
    return (int)__zerocc_syscall(RT_SYS_GETTID, 0, 0, 0, 0, 0, 0);
}

void zeroc_rt_exit(int status) {
    __zerocc_syscall(RT_SYS_EXIT, (long)status, 0, 0, 0, 0, 0);
    for (;;) { } /* unreachable */
}

#if RT_LINUX_ARM_TIME64
/* Keep the pre-existing raw runtime entry available to old objects. */
int zeroc_rt_nanosleep(const void *req, void *rem) {
    return (int)__zerocc_syscall(RT_SYS_NANOSLEEP, (long)req, (long)rem, 0, 0, 0, 0);
}

int zeroc_rt_nanosleep_time64(const void *req, void *rem) {
#else
int zeroc_rt_nanosleep(const void *req, void *rem) {
#endif
#if RT_LINUX_32_TIME64
    /* Linux time64 takes two full words. The public nsec is a signed long
     * followed by padding, which must not become part of the input value. */
    struct kernel_time64 { int64_t sec; int64_t nsec; };
    _Static_assert(sizeof(struct kernel_time64) == 16, "Linux time64 syscall layout");
    if (!req) return -EFAULT;
    const struct timespec *duration = req;
    struct kernel_time64 in = {duration->tv_sec, duration->tv_nsec};
    struct kernel_time64 out;
    int ret = (int)__zerocc_syscall(RT_SYS_CLOCK_NANOSLEEP_TIME64,
                                  0 /* CLOCK_REALTIME */, 0, (long)&in,
                                  rem ? (long)&out : 0, 0, 0);
    if (ret == -EINTR && rem) {
        struct timespec *remaining = rem;
        remaining->tv_sec = out.sec;
        remaining->tv_nsec = (long)out.nsec;
    }
    return ret;
#else
    return (int)__zerocc_syscall(RT_SYS_NANOSLEEP, (long)req, (long)rem, 0, 0, 0, 0);
#endif
}

/* Public signatures match musl; standalone calls still return raw -errno. */
ssize_t read(int fd, void *buf, size_t count) {
    return (ssize_t)linux_read(fd, buf, count);
}

ssize_t write(int fd, const void *buf, size_t count) {
    return (ssize_t)linux_write(fd, buf, count);
}

int close(int fd) {
    return (int)__zerocc_syscall(RT_SYS_CLOSE, (long)fd, 0, 0, 0, 0, 0);
}

/* off_t is 64-bit on every target, so this is not long on ILP32. */
int64_t lseek(int fd, int64_t offset, int whence) {
#if RT_TARGET_AARCH32 || (RT_TARGET_RISCV && __riscv_xlen == 32)
    int64_t result = -1;
    long ret = __zerocc_syscall(RT_SYS_LLSEEK, (long)fd, (long)(offset >> 32),
                                (long)offset, (long)&result, (long)whence, 0);
    return ret < 0 ? (int64_t)ret : result;
#else
    return __zerocc_syscall(RT_SYS_LSEEK, (long)fd, (long)offset, (long)whence, 0, 0, 0);
#endif
}

/* length is off_t (64-bit). 32-bit kernels take it as two registers, and ARM
 * EABI wants the pair to start on an even one. */
static int linux_truncate(long nr, long target, int64_t length) {
#if RT_TARGET_AARCH32
    return (int)__zerocc_syscall(nr, target, 0, (long)length, (long)(length >> 32), 0, 0);
#elif RT_TARGET_RISCV && __riscv_xlen == 32
    return (int)__zerocc_syscall(nr, target, (long)length, (long)(length >> 32), 0, 0, 0);
#else
    return (int)__zerocc_syscall(nr, target, (long)length, 0, 0, 0, 0);
#endif
}

int ftruncate(int fd, int64_t length) {
    return linux_truncate(RT_SYS_FTRUNCATE, (long)fd, length);
}

int truncate(const char *path, int64_t length) {
    return linux_truncate(RT_SYS_TRUNCATE, (long)path, length);
}

int open(const char *pathname, int flags, ...) {
    long mode = 0;
#if RT_TARGET_AARCH64 || RT_TARGET_RISCV
    return (int)__zerocc_syscall(RT_SYS_OPENAT, (long)-100 /* AT_FDCWD */, (long)pathname, (long)flags, mode, 0, 0);
#else
    return (int)__zerocc_syscall(RT_SYS_OPEN, (long)pathname, (long)flags, mode, 0, 0, 0);
#endif
}

int access(const char *pathname, int mode) {
#if RT_TARGET_AARCH64 || RT_TARGET_RISCV
    return (int)__zerocc_syscall(RT_SYS_FACCESSAT, (long)-100 /* AT_FDCWD */, (long)pathname, (long)mode, 0, 0, 0);
#else
    return (int)__zerocc_syscall(RT_SYS_ACCESS, (long)pathname, (long)mode, 0, 0, 0, 0);
#endif
}

#if RT_LINUX_32_TIME64
/* Linux statx UAPI (not the userspace struct stat). Keep room for the full
 * kernel output, even though fields at and after offset 144 are unused. */
struct rt_statx_timestamp { int64_t sec; uint32_t nsec; int32_t reserved; };
struct rt_statx {
    uint32_t mask, blksize;
    uint64_t attributes;
    uint32_t nlink, uid, gid;
    uint16_t mode, spare;
    uint64_t ino, size, blocks, attributes_mask;
    struct rt_statx_timestamp atime, btime, ctime, mtime;
    uint32_t rdev_major, rdev_minor, dev_major, dev_minor;
    uint64_t tail[14];
};
_Static_assert(sizeof(struct rt_statx) == 256 &&
               offsetof(struct rt_statx, atime) == 64 &&
               offsetof(struct rt_statx, mtime) == 112 &&
               offsetof(struct rt_statx, dev_major) == 136, "Linux statx layout");

static struct timespec statx_time(struct rt_statx_timestamp t) {
    return (struct timespec){t.sec, (long)t.nsec};
}

static int linux_time64_stat(int dirfd, const char *path, int flags, RtTime64Stat *buf) {
    struct rt_statx rec;
    /* stat/fstat do not trigger a terminal automount; statx needs the flag. */
    flags |= 0x800; /* AT_NO_AUTOMOUNT */
    int ret = (int)__zerocc_syscall(RT_SYS_STATX, (long)dirfd, (long)path, (long)flags,
                                  0x7ff /* STATX_BASIC_STATS */, (long)&rec, 0);
    if (ret) return ret;
    if (!buf) return -EFAULT;
    *buf = (RtTime64Stat){
        .st_dev = makedev(rec.dev_major, rec.dev_minor),
        .st_ino = rec.ino, .st_mode = rec.mode, .st_nlink = rec.nlink,
        .st_uid = rec.uid, .st_gid = rec.gid,
        .st_rdev = makedev(rec.rdev_major, rec.rdev_minor),
        .st_size = (off_t)rec.size, .st_blksize = (blksize_t)rec.blksize,
        .st_blocks = (blkcnt_t)rec.blocks,
        .st_atim = statx_time(rec.atime), .st_mtim = statx_time(rec.mtime),
        .st_ctim = statx_time(rec.ctime),
#if RT_LINUX_ARM_TIME64
        /* musl's AArch32 record retains truncated secondary time slots. */
        .__st_atim32 = {(long)rec.atime.sec, (long)rec.atime.nsec},
        .__st_mtim32 = {(long)rec.mtime.sec, (long)rec.mtime.nsec},
        .__st_ctim32 = {(long)rec.ctime.sec, (long)rec.ctime.nsec},
#endif
    };
    return 0;
}

#if RT_LINUX_ARM_TIME64
#define RT_TIME64_FSTAT __fstat_time64
#define RT_TIME64_STAT __stat_time64
#else
#define RT_TIME64_FSTAT fstat
#define RT_TIME64_STAT stat
#endif

int RT_TIME64_FSTAT(int fd, RtTime64Stat *buf) {
    /* AT_FDCWD has meaning to statx, but is not a valid fstat descriptor. */
    if (fd < 0) return -EBADF;
    return linux_time64_stat(fd, "", 0x1000 /* AT_EMPTY_PATH */, buf);
}

int RT_TIME64_STAT(const char *pathname, RtTime64Stat *buf) {
    return linux_time64_stat(-100 /* AT_FDCWD */, pathname, 0, buf);
}

#undef RT_TIME64_FSTAT
#undef RT_TIME64_STAT
#endif

/* AArch32 also keeps the old raw symbols for callers already compiled
 * against the legacy standalone runtime. */
#if !RT_LINUX_32_TIME64 || RT_LINUX_ARM_TIME64
int fstat(int fd, void *buf) {
#if RT_TARGET_AARCH64 || RT_TARGET_RISCV
    return (int)__zerocc_syscall(RT_SYS_NEWFSTATAT, (long)fd, (long)"", (long)buf, 0x1000 /* AT_EMPTY_PATH */, 0, 0);
#else
    return (int)__zerocc_syscall(RT_SYS_FSTAT, (long)fd, (long)buf, 0, 0, 0, 0);
#endif
}

int stat(const char *pathname, void *buf) {
#if RT_TARGET_AARCH64 || RT_TARGET_RISCV
    return (int)__zerocc_syscall(RT_SYS_NEWFSTATAT, (long)-100 /* AT_FDCWD */, (long)pathname, (long)buf, 0, 0, 0);
#else
    return (int)__zerocc_syscall(RT_SYS_STAT, (long)pathname, (long)buf, 0, 0, 0, 0);
#endif
}
#endif

void *mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset) {
    return zeroc_rt_mmap(addr, length, prot, flags, fd, offset);
}

int munmap(void *addr, size_t length) {
    return zeroc_rt_munmap(addr, length);
}

int mprotect(void *addr, size_t length, int prot) {
    return zeroc_rt_mprotect(addr, length, prot);
}

long readlink(const char *path, char *buf, size_t bufsiz) {
#if RT_TARGET_AARCH64 || RT_TARGET_RISCV
    return __zerocc_syscall(RT_SYS_READLINKAT, (long)-100 /* AT_FDCWD */, (long)path, (long)buf, (long)bufsiz, 0, 0);
#else
    return __zerocc_syscall(RT_SYS_READLINK, (long)path, (long)buf, (long)bufsiz, 0, 0, 0);
#endif
}

long sysconf(int name) {
    (void)name;
    return 4096;
}

