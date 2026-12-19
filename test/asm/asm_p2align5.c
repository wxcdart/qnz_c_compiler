#if defined(__x86_64__)
#include <stdint.h>

__attribute__((noinline)) static uintptr_t default_address(void) {
    __asm__ goto("nop\n.p2align 5" : : : : aligned);
aligned:
    return (uintptr_t)&&aligned;
}

__attribute__((noinline, section(".text.zc_align")))
static uintptr_t named_predecessor(uintptr_t n) { return n + 1; }

__attribute__((noinline, section(".text.zc_align")))
static uintptr_t named_address(void) {
    __asm__ goto("nop; nop\n.p2align 5\n.p2align 5" : : : : aligned);
aligned:
    return (uintptr_t)&&aligned;
}

int zc_inline_align_check(void) {
    uintptr_t addr = default_address();
    if ((addr & 31) || named_predecessor(addr) != addr + 1) return 1;
    if (named_address() & 31) return 2;
    return 0;
}
#else
int zc_inline_align_check(void) { return 0; }
#endif

#ifndef ZC_ALIGN_PROVIDER
int main(void) { return zc_inline_align_check(); }
#endif
