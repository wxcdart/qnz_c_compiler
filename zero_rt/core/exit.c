/* zero_rt process termination: exit, atexit, abort, and the entry wrapper.
 *
 * `zeroc_main_wrapper` is the function the T2 linker's generated `_start`
 * stub calls INSTEAD of main when zero_rt is linked (the linker force-
 * extracts the archive member defining it and retargets the stub's call).
 * Routing main through exit() is what runs the atexit list on a plain
 * `return` from main.
 */
#include "rt_os.h"

typedef void (*RtAtexitFn)(void);

#ifndef __BAREMETAL__
/* Startup-array bounds defined by the own linker when foreign
 * .preinit_array/.init_array/.fini_array sections are present
 * (Sprint 1443); weak-undefined (0) when absent. */
extern RtAtexitFn __preinit_array_start[] __attribute__((weak));
extern RtAtexitFn __preinit_array_end[] __attribute__((weak));
extern RtAtexitFn __init_array_start[] __attribute__((weak));
extern RtAtexitFn __init_array_end[] __attribute__((weak));
extern RtAtexitFn __fini_array_start[] __attribute__((weak));
extern RtAtexitFn __fini_array_end[] __attribute__((weak));
/* Sprint 1484: own-linker local-exec TLS thread pointer, weak-undefined
 * when the program has no TLS block. */
extern void *__zc_tls_tp; /* own-linker TLS TP slot, 0 = no TLS */
#endif

#define RT_MAX_ATEXIT 32

static RtAtexitFn g_atexit_fns[RT_MAX_ATEXIT];
static int g_atexit_count = 0;

/* Exit-code override (Sprint 169): an atexit handler (the -fsanitize=leak
 * report) may request a different status; applied only when the program
 * itself would exit 0, so a real failure status is never masked. */
static int g_exit_override = -1;

void zeroc_rt_set_exit_override(int code) {
    g_exit_override = code;
}

int atexit(RtAtexitFn fn) {
    if (g_atexit_count >= RT_MAX_ATEXIT) return 1;
    g_atexit_fns[g_atexit_count++] = fn;
    return 0;
}

void exit(int code) {
    while (g_atexit_count > 0) {
        g_atexit_fns[--g_atexit_count]();
    }
#ifndef __BAREMETAL__
    /* .fini_array destructors run after atexit handlers, in reverse
     * array order (GNU order, Sprint 1443), at most once. */
    {
        static int fini_ran;
        uintptr_t p = (uintptr_t)__fini_array_start;
        uintptr_t end = (uintptr_t)__fini_array_end;
        if (!fini_ran) {
            fini_ran = 1;
            while (p && end > p) {
                end -= sizeof(RtAtexitFn);
                (*(RtAtexitFn *)end)();
            }
        }
    }
#endif
    if (g_exit_override >= 0 && code == 0) code = g_exit_override;
    zeroc_rt_exit_group(code);
    for (;;) { } /* unreachable */
}

/* Sprint 1483: _exit/_Exit terminate immediately: no atexit handlers,
 * no .fini_array destructors, no stdio flush (zero_rt stdio is
 * unbuffered, so nothing to flush).  Distinct from exit() above. */
void _exit(int code) {
    zeroc_rt_exit_group(code);
    for (;;) { } /* unreachable */
}

void _Exit(int code) {
    _exit(code);
}

void abort(void) {
    exit(134); /* SIGABRT status */
}

/* Stack smash protection symbols */
uintptr_t __stack_chk_guard = (uintptr_t)0x00000aff0a0d0a00ULL;

void __stack_chk_fail(void) {
    const char msg[] = "*** stack smashing detected ***: terminated\n";
    zeroc_rt_write(2, msg, sizeof(msg) - 1);
    zeroc_rt_exit_group(127);
    for (;;) { }
}

#if !RT_TARGET_AARCH64 && !RT_TARGET_AARCH32 && !RT_TARGET_RISCV
static uintptr_t g_x86_tls_block[8];
#endif

/* Shared entry prologue: the x86-64 stack-protector TLS setup. */
static void rt_entry_setup(void) {
#if !RT_TARGET_AARCH64 && !RT_TARGET_AARCH32 && !RT_TARGET_RISCV
    /* On x86-64, stack protector checks load canary from %fs:40.
     * Sprint 1484: when the own linker placed a local-exec TLS block,
     * __zc_tls_tp is its TP; FS points there (TLS vars at negative
     * offsets, canary at TP+40).  Otherwise use the private block. */
#ifndef __BAREMETAL__
    if (__zc_tls_tp) {
        char *tp = (char *)__zc_tls_tp;
        *(uintptr_t *)tp = (uintptr_t)tp; /* TCB self-pointer: %fs:0 */
        *(uintptr_t *)(tp + 40) = __stack_chk_guard;
        zeroc_rt_arch_prctl(RT_ARCH_SET_FS, (unsigned long)tp);
    } else
#endif
    {
        g_x86_tls_block[5] = __stack_chk_guard;
        zeroc_rt_arch_prctl(RT_ARCH_SET_FS, (unsigned long)g_x86_tls_block);
    }
#endif
}

static void rt_run_constructors(void) {
#ifndef __BAREMETAL__
    /* .preinit_array before .init_array, each forward in the
     * priority order the linker placed them (Sprint 1443). */
    uintptr_t p = (uintptr_t)__preinit_array_start;
    uintptr_t end = (uintptr_t)__preinit_array_end;
    for (; p && p < end; p += sizeof(RtAtexitFn)) (*(RtAtexitFn *)p)();
    p = (uintptr_t)__init_array_start;
    end = (uintptr_t)__init_array_end;
    for (; p && p < end; p += sizeof(RtAtexitFn)) (*(RtAtexitFn *)p)();
#endif
}

/* Sprint 978: the own-linker _start stub forwards argc and the initial
 * stack pointer; argv/envp follow argc on that stack. Previously main
 * was called with no arguments, so argc/argv were register garbage
 * (deterministically 0 on riscv32). */
static int rt_call_main(int argc, void *initial_stack) {
    extern int main(int, char **, char **);
    extern char **environ;
    char **argv = (char **)((char *)initial_stack + sizeof(void *));
    char **envp = argv + argc + 1;
    environ = envp;
    return main(argc, argv, envp);
}

void zeroc_main_wrapper(int argc, void *initial_stack) {
    rt_entry_setup();
    rt_run_constructors();
    exit(rt_call_main(argc, initial_stack));
}

/* --zerocc-link stub target when -fsanitize=leak (Sprint 169): enable the
 * freestanding atexit leak report, then take the normal entry path. The
 * own linker selects it over zeroc_main_wrapper when the driver passes it
 * as the requested entry wrapper. */
void zeroc_leak_main_wrapper(int argc, void *initial_stack) {
    zeroc_rt_leak_report_set(1);
    rt_entry_setup();
    rt_run_constructors();
    exit(rt_call_main(argc, initial_stack));
}

__attribute__((weak)) char **environ = 0;

char *getenv(const char *name) {
    if (!name || !environ) return 0;
    size_t len = 0;
    while (name[len]) len++;
    for (char **ep = environ; *ep; ep++) {
        size_t i = 0;
        while (i < len && (*ep)[i] == name[i]) i++;
        if (i == len && (*ep)[len] == '=') {
            return *ep + len + 1;
        }
    }
    return 0;
}
