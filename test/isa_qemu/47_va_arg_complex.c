/* Sprint 472: va_arg of _Complex. The caller marshals a floating complex
 * as one 8-byte slot per half ("model doubles") and an integer complex
 * into GP slots; the callee materializes the halves into a stack object
 * and returns its address (complex rvalues are address-form). On the
 * 32-bit targets (aarch32/riscv32) the va_list has 4-byte fields and no
 * FP stream: variadic floating halves travel in the GP stream - _Complex
 * float as one word per half, _Complex double as one even-aligned
 * register pair per half, matching the scalar double var-arg convention.
 * Shapes: double complex in and past the register save area, float
 * complex, int complex, and a complex after named + variadic scalars.
 * Output is identical on all five ISAs. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) double cd_re(int n, ...) {
    va_list ap; va_start(ap, n); double r = 0;
    for (int i = 0; i < n; i++) { _Complex double z = va_arg(ap, _Complex double); r += __real__ z; }
    va_end(ap); return r;
}
__attribute__((noinline)) double cd_im(int n, ...) {
    va_list ap; va_start(ap, n); double r = 0;
    for (int i = 0; i < n; i++) { _Complex double z = va_arg(ap, _Complex double); r += __imag__ z; }
    va_end(ap); return r;
}
__attribute__((noinline)) float cf_re(int n, ...) {
    va_list ap; va_start(ap, n); float r = 0;
    for (int i = 0; i < n; i++) { _Complex float z = va_arg(ap, _Complex float); r += __real__ z; }
    va_end(ap); return r;
}
__attribute__((noinline)) float cf_im(int n, ...) {
    va_list ap; va_start(ap, n); float r = 0;
    for (int i = 0; i < n; i++) { _Complex float z = va_arg(ap, _Complex float); r += __imag__ z; }
    va_end(ap); return r;
}
__attribute__((noinline)) long ci_sum(int n, ...) {
    va_list ap; va_start(ap, n); long r = 0;
    for (int i = 0; i < n; i++) { _Complex int z = va_arg(ap, _Complex int); r += __real__ z + __imag__ z; }
    va_end(ap); return r;
}
__attribute__((noinline)) double mixed(int i1, double d1, ...) {
    va_list ap; va_start(ap, d1);
    _Complex double z = va_arg(ap, _Complex double);
    int i2 = va_arg(ap, int);
    double d2 = va_arg(ap, double);
    va_end(ap);
    return i1 + d1 + __real__ z + __imag__ z + i2 + d2;
}
int main(void) {
    _Complex double a = 1.5 + 2.5i, b = 10.0 + 20.0i, c = 100.0 + 200.0i;
    _Complex double d = 1000.0 + 2000.0i, e = 0.25 + 0.5i;
    printf("%g %g\n", cd_re(3, a, b, c), cd_im(3, a, b, c));
    printf("%g %g\n", cd_re(5, a, b, c, d, e), cd_im(5, a, b, c, d, e));
    _Complex float f = 3.5f + 4.5fi, g = 30.0f + 40.0fi;
    printf("%g %g\n", (double)cf_re(2, f, g), (double)cf_im(2, f, g));
    _Complex int ci1 = 7 + 8i, ci2 = -3 + 5i;
    printf("%ld\n", ci_sum(2, ci1, ci2));
    printf("%g\n", mixed(1, 2.5, a, 4, 8.0));
    return 0;
}
