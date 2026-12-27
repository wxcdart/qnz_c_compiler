/* Provider compiled by GCC: the register check and a System V callee that
 * overwrites every xmm register. */
#define MS __attribute__((ms_abi))
double gc_scramble(double a) {
    __asm__ volatile(
        "pcmpeqd %%xmm6,%%xmm6\n\tpcmpeqd %%xmm7,%%xmm7\n\tpcmpeqd %%xmm8,%%xmm8\n\t"
        "pcmpeqd %%xmm9,%%xmm9\n\tpcmpeqd %%xmm10,%%xmm10\n\tpcmpeqd %%xmm11,%%xmm11\n\t"
        "pcmpeqd %%xmm12,%%xmm12\n\tpcmpeqd %%xmm13,%%xmm13\n\tpcmpeqd %%xmm14,%%xmm14\n\t"
        "pcmpeqd %%xmm15,%%xmm15" ::: "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11",
        "xmm12", "xmm13", "xmm14", "xmm15");
    return a + 5.5 - 0.0;
}
__attribute__((noinline))
int gc_keeps_xmm(MS double (*f)(double), double arg, double *out) {
#define R(n) register double r##n __asm__("xmm" #n) = n
    R(6); R(7); R(8); R(9); R(10); R(11); R(12); R(13); R(14); R(15);
#define HOLD __asm__ volatile("" : "+x"(r6), "+x"(r7), "+x"(r8), "+x"(r9), "+x"(r10), \
                              "+x"(r11), "+x"(r12), "+x"(r13), "+x"(r14), "+x"(r15))
    HOLD;
    *out = f(arg);
    HOLD;
    return r6 == 6 && r7 == 7 && r8 == 8 && r9 == 9 && r10 == 10 && r11 == 11 && r12 == 12 &&
           r13 == 13 && r14 == 14 && r15 == 15;
}
