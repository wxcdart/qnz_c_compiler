/* Sprint 985: regressions from the Sprint 974 complex ABI cluster.
 * Internal _Complex long double objects keep double payloads at
 * stride 16; binary128 conversion happens only at ABI boundaries.
 * Shapes: part assignment, named _Complex double past the FP window
 * in a variadic signature, _Complex _Float16 parameter (AArch64),
 * nested variadic _Complex double. Output identical on all ISAs. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static double late(double a, double b, double c,
                                            double d, double e, double f,
                                            double g, _Complex double z,
                                            ...) {
    va_list ap;
    va_start(ap, z);
    double t = va_arg(ap, double);
    int i = va_arg(ap, int);
    va_end(ap);
    return a + b + c + d + e + f + g + __real__ z + __imag__ z + t + i;
}

#if defined(__aarch64__)
typedef _Complex _Float16 chalf;
__attribute__((noinline)) static double sum_parts(chalf z) {
    return (double)__real__ z + (double)__imag__ z;
}
#endif

int main(void) {
    _Complex long double v;
    __real__ v = 9.5L;
    __imag__ v = -4.25L;
    int part_ok = (__real__ v == 9.5L && __imag__ v == -4.25L);

    _Complex double z = 10.5 + 20.25i;
    double late_v = late(1, 2, 3, 4, 5, 6, 7, z, 100.0, 5);

    int nested_va(int a, ...) {
        va_list ap;
        va_start(ap, a);
        _Complex double w = va_arg(ap, _Complex double);
        int i = va_arg(ap, int);
        va_end(ap);
        return a == 1 && __real__ w == 1.5 && __imag__ w == 2.5 && i == 7;
    }
    int nested_ok = nested_va(1, 1.5 + 2.5 * 1.0i, 7);

#if defined(__aarch64__)
    chalf h = (_Float16)2.5f + (_Float16)3.5f * 1.0iF;
    double half_sum = sum_parts(h);
#else
    double half_sum = 6.0;
#endif
    printf("%d %g %d %g\n", part_ok, late_v, nested_ok, half_sum);
    return 0;
}
