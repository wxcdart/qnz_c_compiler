/* zero_rt/baremetal/os.c - Baremetal OS boundary layer.
 *
 * Implements the zeroc_rt_* OS interface in a freestanding environment
 * without operating system kernel syscalls:
 * - zeroc_rt_write: directed to UART driver and in-memory trace buffer
 * - zeroc_rt_brk: bump-pointer heap allocator over RAM
 * - zeroc_rt_exit / zeroc_rt_exit_group: recording status and CPU halt
 * - Threading / futex stubs: safe single-core no-ops
 */
#include "rt_os.h"
#include "baremetal/uart.h"

extern unsigned char _ebss;
extern unsigned char _stack_top;

volatile int g_baremetal_exit_code = 0;
volatile int g_baremetal_has_exited = 0;
#ifdef __SEMIHOSTING__
volatile int g_baremetal_semihosting = 1;
#else
volatile int g_baremetal_semihosting = 0;
#endif

long __builtin_zerocc_semihosting(long op, void *arg);

static uintptr_t s_bm_brk_cur = 0;

/* A semihosting host only accepts handles it opened: ":tt" in write mode is
 * stdout and in append mode is stderr. A failed open keeps the raw fd. */
static long semihosting_console(int fd) {
    static long handle[2];
    static int opened[2];
    int err = fd == 2;
    if (!opened[err]) {
        long args[3];
        args[0] = (long)(uintptr_t)":tt";
        args[1] = err ? 8 : 4;
        args[2] = 3;
        long h = __builtin_zerocc_semihosting(0x01 /* SYS_OPEN */, args);
        handle[err] = h < 0 ? (err ? 2 : 1) : h;
        opened[err] = 1;
    }
    return handle[err];
}

int zeroc_rt_write(int fd, const void *buf, uint64_t count) {
    if (g_baremetal_semihosting) {
        long args[3];
        args[0] = semihosting_console(fd);
        args[1] = (long)(uintptr_t)buf;
        args[2] = (long)count;
        long not_written = __builtin_zerocc_semihosting(0x05 /* SYS_WRITE */, args);
        return (int)(count - (uint64_t)not_written);
    }
    (void)fd;
    const char *s = (const char *)buf;
    for (uint64_t i = 0; i < count; i++) {
        uart_putc(s[i]);
    }
    return (int)count;
}

int zeroc_rt_read(int fd, void *buf, uint64_t count) {
    (void)fd;
    char *p = (char *)buf;
    uint64_t n = 0;
    while (n < count) {
        int ch = uart_getc();
        if (ch < 0) break;
        p[n++] = (char)ch;
    }
    return (int)n;
}

uintptr_t zeroc_rt_brk(uintptr_t addr) {
    uintptr_t heap_start = ((uintptr_t)&_ebss + 15) & ~15UL;
    /* Reserve 4KB for stack below _stack_top */
    uintptr_t stack_guard = (uintptr_t)&_stack_top > 4096 ? ((uintptr_t)&_stack_top - 4096) : 0;

    if (s_bm_brk_cur == 0) {
        s_bm_brk_cur = heap_start;
    }
    if (addr == 0) {
        return s_bm_brk_cur;
    }
    if (addr < heap_start || (stack_guard && addr > stack_guard)) {
        return s_bm_brk_cur; /* out of bounds, return current break */
    }
    s_bm_brk_cur = addr;
    return s_bm_brk_cur;
}

int zeroc_rt_getpid(void) {
    return 1;
}

void zeroc_rt_exit_group(int code) {
    g_baremetal_exit_code = code;
    g_baremetal_has_exited = 1;

    if (g_baremetal_semihosting) {
        long args[2];
        args[0] = 0x20026; /* ADP_Stopped_ApplicationExit */
        args[1] = (long)code;
        /* On 32-bit, SYS_EXIT takes only a reason, so the status would be
         * lost; SYS_EXIT_EXTENDED takes the same block as 64-bit SYS_EXIT. */
        __builtin_zerocc_semihosting(sizeof(long) == 4 ? 0x20 : 0x18, args);
    }

    for (;;) { }
}

void zeroc_rt_exit(int status) {
    zeroc_rt_exit_group(status);
}

int zeroc_rt_arch_prctl(int code, unsigned long addr) {
    (void)code; (void)addr;
    return -1;
}

long zeroc_rt_clone(int (*fn)(void *), void *child_stack, unsigned long flags,
                    void *arg, int *ptid, void *tls, int *ctid) {
    (void)fn; (void)child_stack; (void)flags; (void)arg;
    (void)ptid; (void)tls; (void)ctid;
    return -1;
}

int zeroc_rt_futex_wait(int *uaddr, int val, const void *timeout) {
    (void)uaddr; (void)val; (void)timeout;
    return 0;
}

int zeroc_rt_futex_wake(int *uaddr, int count) {
    (void)uaddr; (void)count;
    return 0;
}

void *zeroc_rt_mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset) {
    (void)addr; (void)length; (void)prot; (void)flags; (void)fd; (void)offset;
    return (void *)-1;
}

int zeroc_rt_munmap(void *addr, size_t length) {
    (void)addr; (void)length;
    return -1;
}

int zeroc_rt_mprotect(void *addr, size_t length, int prot) {
    (void)addr; (void)length; (void)prot;
    return 0;
}

int zeroc_rt_sched_yield(void) {
    return 0;
}

int zeroc_rt_gettid(void) {
    return 1;
}

int zeroc_rt_nanosleep(const void *req, void *rem) {
    (void)req; (void)rem;
    return 0;
}
