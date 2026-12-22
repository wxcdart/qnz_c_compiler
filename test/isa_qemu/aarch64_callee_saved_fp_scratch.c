/* Sprint 1011: AAPCS64 requires callees to preserve the low half of v8-v15.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Split GCC caller and ZeroCC callee with A64_FP_CALLER / A64_FP_PROVIDER.
 */

int fp_work(volatile const double *values);

#ifndef A64_FP_CALLER
__attribute__((noinline)) int fp_work(volatile const double *values) {
    double a = values[0], b = values[1], c = values[2], d = values[3];
    double e = values[4], f = values[5], g = values[6], h = values[7];
    double i = values[8], j = values[9];
    return (int)((long double)(a + j) * (b + i) + (c + h) * (d + g) + (e + f));
}
#endif

#ifndef A64_FP_PROVIDER
static int (*volatile indirect_fp_work)(volatile const double *) = fp_work;
int main(void) {
    volatile double values[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__ZEROCC__) && !defined(__zerocc__)
    register double r8 __asm__("d8") = 18.5;
    register double r9 __asm__("d9") = 19.5;
    register double r10 __asm__("d10") = 20.5;
    register double r11 __asm__("d11") = 21.5;
    register double r12 __asm__("d12") = 22.5;
    register double r13 __asm__("d13") = 23.5;
    register double r14 __asm__("d14") = 24.5;
    register double r15 __asm__("d15") = 25.5;
    __asm__ volatile ("" : "+w"(r8), "+w"(r9), "+w"(r10), "+w"(r11),
                           "+w"(r12), "+w"(r13), "+w"(r14), "+w"(r15));
#endif
    int result = indirect_fp_work(values);
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__ZEROCC__) && !defined(__zerocc__)
    __asm__ volatile ("" : "+w"(r8), "+w"(r9), "+w"(r10), "+w"(r11),
                           "+w"(r12), "+w"(r13), "+w"(r14), "+w"(r15));
    if (r8 != 18.5 || r9 != 19.5 || r10 != 20.5 || r11 != 21.5) return 2;
    if (r12 != 22.5 || r13 != 23.5 || r14 != 24.5 || r15 != 25.5) return 3;
#endif
    return result != 253;
}
#endif
