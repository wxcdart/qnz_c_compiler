/* Sprint 1611: virtual ucontext.h record and declarations. */
#define _GNU_SOURCE 1
#include <ucontext.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(__x86_64__)
_Static_assert(sizeof(ucontext_t) == 936, "x86_64 ucontext size");
_Static_assert(sizeof(mcontext_t) == 256, "x86_64 mcontext size");
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 40, "uc_mcontext");
_Static_assert(offsetof(ucontext_t, uc_sigmask) == 296, "uc_sigmask");
_Static_assert(NGREG == 23 && REG_RIP == 16, "greg");
#elif defined(__aarch64__)
_Static_assert(sizeof(mcontext_t) == 4384, "aarch64 mcontext size");
_Static_assert(offsetof(ucontext_t, uc_sigmask) == 40, "uc_sigmask");
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 176, "uc_mcontext");
_Static_assert(NGREG == 34, "greg");
#elif defined(__arm__)
_Static_assert(sizeof(mcontext_t) == 84, "arm mcontext size");
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 20, "uc_mcontext");
_Static_assert(NGREG == 18, "greg");
#elif defined(__riscv) && __SIZEOF_POINTER__ == 8
_Static_assert(sizeof(mcontext_t) == 784, "riscv64 mcontext size");
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 176, "uc_mcontext");
_Static_assert(NGREG == 32 && REG_PC == 0, "greg");
#elif defined(__riscv)
_Static_assert(sizeof(mcontext_t) == 656, "riscv32 mcontext size");
_Static_assert(NGREG == 32, "greg");
#endif
_Static_assert(_Generic(&getcontext, int (*)(struct __ucontext *) : 1,
                        default : 0),
               "getcontext type");
_Static_assert(_Generic(&swapcontext,
                        int (*)(struct __ucontext *,
                                const struct __ucontext *) : 1,
                        default : 0),
               "swapcontext type");

int main(void) {
    /* Address-only: musl ships the header without an implementation, and
     * zero_rt/JIT have no context-call provider yet. AOT against glibc
     * was verified manually in Sprint 1611. */
    ucontext_t ctx;
    ctx.uc_flags = 0;
    ctx.uc_link = 0;
    ctx.uc_stack.ss_sp = 0;
    ctx.uc_stack.ss_size = 0;
    (void)&getcontext;
    (void)&makecontext;
    (void)&setcontext;
    (void)&swapcontext;
    puts("virtual_ucontext: ok");
    return 0;
}
