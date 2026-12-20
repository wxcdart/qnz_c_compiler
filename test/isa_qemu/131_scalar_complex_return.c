/* Sprint 859: scalar real -> complex float/double return on non-x86.
 * Build the default same-compiler test, or split the GCC/ZeroCC TUs via
 * -DSCALAR_CX_CALLER_ONLY and -DSCALAR_CX_CALLEE_ONLY.
 * isa-skip: x86_64 */
_Complex float cf(float);
_Complex double cd(double);
_Complex float ci(int);
_Complex double cu(unsigned);
_Complex double cl(long long);
_Complex float cul(unsigned long long);
_Complex float pair(float);

#ifndef SCALAR_CX_CALLER_ONLY
__attribute__((noinline)) _Complex float cf(float x) { return x; }
__attribute__((noinline)) _Complex double cd(double x) { return x; }
__attribute__((noinline)) _Complex float ci(int x) { return x; }
__attribute__((noinline)) _Complex double cu(unsigned x) { return x; }
__attribute__((noinline)) _Complex double cl(long long x) { return x; }
__attribute__((noinline)) _Complex float cul(unsigned long long x) { return x; }
__attribute__((noinline)) _Complex float pair(float x) {
    _Complex float z;
    __real__ z = x;
    __imag__ z = x + 1;
    return z;
}
#endif

#ifndef SCALAR_CX_CALLEE_ONLY
int main(void) {
    _Complex float f = cf(1.25f);
    if (__real__ f != 1.25f || __imag__ f != 0.0f) return 1;
    _Complex double d = cd(-1.25);
    if (__real__ d != -1.25 || __imag__ d != 0.0) return 2;
    _Complex float i = ci(-3);
    if (__real__ i != -3.0f || __imag__ i != 0.0f) return 3;
    _Complex double u = cu(0x80000001u);
    if (__real__ u != 2147483649.0 || __imag__ u != 0.0) return 4;
    _Complex double l = cl(0x100000003LL);
    if (__real__ l != 4294967299.0 || __imag__ l != 0.0) return 5;
    _Complex float ul = cul(0x8000000000000000ULL);
    if (__real__ ul != 0x1p63f || __imag__ ul != 0.0f) return 6;
    _Complex float p = pair(0.25f);
    if (__real__ p != 0.25f || __imag__ p != 1.25f) return 7;
    return 0;
}
#endif
