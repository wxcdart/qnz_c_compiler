/* Regression (Sprint 712, zstd cpu.h): a fixed-register asm operand temp
 * (here "=a") must not share a recycled temp id with a later unrelated value
 * such as the second asm's output address, or the allocator double-books rax
 * and the post-asm store goes through a clobbered pointer. */
typedef unsigned U32;

int main(void) {
#if defined(__x86_64__)
    U32 f1c = 0, f1d = 0, n = 0;
    U32 f1a;
    __asm__("cpuid" : "=a"(n) : "a"(0) : "ebx", "ecx", "edx");
    if (n >= 1) {
        __asm__("cpuid" : "=a"(f1a), "=c"(f1c), "=d"(f1d) : "a"(1) : "ebx");
        (void)f1a;
        /* The FPU feature bit (edx bit 0) is set on every x86-64 CPU. */
        if ((f1d & 1u) == 0) return 1;
    }
    return 0;
#else
    return 0;
#endif
}
