/* Provider compiled by GCC: the register check and the two adapters. */
long double zc_from_long(long);
long double zc_from_uchar(unsigned char);
long double gc_long(int s) { return zc_from_long(s); }
long double gc_uchar(int s) { return zc_from_uchar((unsigned char)s); }
__attribute__((noinline))
int gc_preserves(long double (*f)(int), int arg, long double *out) {
    register long rb __asm__("rbx") = 11;
    register long r12 __asm__("r12") = 12;
    register long r13 __asm__("r13") = 13;
    register long r14 __asm__("r14") = 14;
    register long r15 __asm__("r15") = 15;
    __asm__ volatile("" : "+r"(rb), "+r"(r12), "+r"(r13), "+r"(r14), "+r"(r15));
    *out = f(arg);
    __asm__ volatile("" : "+r"(rb), "+r"(r12), "+r"(r13), "+r"(r14), "+r"(r15));
    return rb == 11 && r12 == 12 && r13 == 13 && r14 == 14 && r15 == 15;
}
