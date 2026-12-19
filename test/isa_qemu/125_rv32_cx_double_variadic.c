/* Sprint 813: anonymous _Complex double on RISC-V32 is passed by
 * reference (psABI aggregate larger than 2*XLEN): one GP word
 * holding a pointer to a caller copy. zerocc marshalled the halves
 * as even-aligned GP pairs (the AAPCS32 shape), so it agreed with
 * itself but a GCC callee dereferenced the real half's low word
 * (segfault) and a zerocc callee read a GCC caller's pointer as
 * value bits. Named _Complex double still rides fa register pairs
 * and _Complex float still rides two GP words in the tail. The
 * nested case also covers the capture-shifted named-parameter
 * count that treated the first variadic argument as named and
 * scalar-converted it. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static int va_cx(int a, ...) {
    va_list ap;
    va_start(ap, a);
    _Complex double z = va_arg(ap, _Complex double);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a == 1 && __real__ z == 1.5 && __imag__ z == 2.5 && i == 7);
}
__attribute__((noinline)) static int va_cxf(int a, ...) {
    va_list ap;
    va_start(ap, a);
    _Complex float z = va_arg(ap, _Complex float);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a == 1 && __real__ z == 1.5f && __imag__ z == 2.5f && i == 7);
}
__attribute__((noinline)) static int va_two(int a, ...) {
    va_list ap;
    va_start(ap, a);
    _Complex double z = va_arg(ap, _Complex double);
    _Complex double w = va_arg(ap, _Complex double);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a == 1 && __real__ z == 1.5 && __imag__ z == 2.5 &&
             __real__ w == 3.5 && __imag__ w == 4.5 && i == 7);
}
__attribute__((noinline)) static int va_many(int a, int b, int c, int d,
        int e, int f, int g, ...) {
    va_list ap;
    va_start(ap, g);
    _Complex double z = va_arg(ap, _Complex double);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a + b + c + d + e + f + g == 28 &&
             __real__ z == 1.5 && __imag__ z == 2.5 && i == 9);
}
__attribute__((noinline)) static int va_many8(int a, int b, int c, int d,
        int e, int f, int g, int h, ...) {
    va_list ap;
    va_start(ap, h);
    _Complex double z = va_arg(ap, _Complex double);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a + b + c + d + e + f + g + h == 36 &&
             __real__ z == 1.5 && __imag__ z == 2.5 && i == 9);
}
__attribute__((noinline)) static int va_mix(int a, ...) {
    va_list ap;
    va_start(ap, a);
    double d = va_arg(ap, double);
    _Complex double z = va_arg(ap, _Complex double);
    long long t = va_arg(ap, long long);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a == 1 && d == 0.5 && __real__ z == 1.5 && __imag__ z == 2.5 &&
             t == 0x1122334455667788LL && i == 7);
}
__attribute__((noinline)) static int named_cx(_Complex double z, int i) {
    return !(__real__ z == 1.5 && __imag__ z == 2.5 && i == 7);
}

int main(void) {
    _Complex double z = 1.5 + 2.5 * 1.0i;
    _Complex float zf = 1.5f + 2.5f * 1.0iF;
    int (*volatile fp)(int, ...) = va_cx;
    int fails = 0;
    int nested_va(int a, ...) {
        va_list ap;
        va_start(ap, a);
        _Complex double z = va_arg(ap, _Complex double);
        int i = va_arg(ap, int);
        va_end(ap);
        return !(a == 1 && __real__ z == 1.5 && __imag__ z == 2.5 && i == 7);
    }
    if (nested_va(1, 1.5 + 2.5 * 1.0i, 7)) fails++;
    printf("%d %d %d %d %d %d %d %d %d %d\n",
           va_cx(1, z, 7),
           va_cx(1, 1.5 + 2.5 * 1.0i, 7),
           va_cxf(1, zf, 7),
           va_two(1, 1.5 + 2.5 * 1.0i, 3.5 + 4.5 * 1.0i, 7),
           va_many(1, 2, 3, 4, 5, 6, 7, 1.5 + 2.5 * 1.0i, 9),
           va_many8(1, 2, 3, 4, 5, 6, 7, 8, 1.5 + 2.5 * 1.0i, 9),
           va_mix(1, 0.5, 1.5 + 2.5 * 1.0i, 0x1122334455667788LL, 7),
           fp(1, 1.5 + 2.5 * 1.0i, 7),
           named_cx(1.5 + 2.5 * 1.0i, 7),
           fails);
    return 0;
}
