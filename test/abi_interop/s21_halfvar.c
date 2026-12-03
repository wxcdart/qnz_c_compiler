/* ABI interop: s21 _Float16 variadic literals (shared main, compiled by BOTH compilers)
 * A _Float16 literal passed through `...` must travel as _Float16 in the
 * FP register stream (no float->double default promotion); the callee
 * reads it with va_arg(ap, _Float16). Exercises both link directions:
 * this main compiled by zerocc calls the gcc provider and vice versa.
 * expect: 4.00
 * expect: 4.00
 * expect: 4.25
 * expect: 4.25
 * expect: 5.00
 * expect: 5.00
 * expect: 4.00
 * expect: 4.00
 * expect: 8.00
 */
#include <stdio.h>
double zc_hvsum(int, ...); double gc_hvsum(int, ...);
double zc_hvmix(_Float16, int, ...); double gc_hvmix(_Float16, int, ...);
int main(void) {
    printf("%.2f\n", zc_hvsum(2, 1.5f16, 2.5f16));
    printf("%.2f\n", gc_hvsum(2, 1.5f16, 2.5f16));
    printf("%.2f\n", zc_hvsum(3, 1.5f16, (_Float16)2.5, 0.25f16));
    printf("%.2f\n", gc_hvsum(3, 1.5f16, (_Float16)2.5, 0.25f16));
    printf("%.2f\n", zc_hvsum(10, 0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16,
                                 0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16));
    printf("%.2f\n", gc_hvsum(10, 0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16,
                                 0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16));
    printf("%.2f\n", zc_hvmix(1.0f16, 2, 2.5f16, 0.5f16));
    printf("%.2f\n", gc_hvmix(1.0f16, 2, 2.5f16, 0.5f16));
    printf("%.2f\n", zc_hvsum(2, 1.5f16, 2.5f16) + gc_hvsum(2, 1.5f16, 2.5f16));
    return 0;
}
