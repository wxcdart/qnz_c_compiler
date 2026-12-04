/* ABI interop: s24 _Float64 spelling + f64 suffix.
 * _Float64 is the double ABI; the test pins the spelling and the
 * f64-suffixed literals (incl. in variadic calls, where a literal
 * typed as plain double vs _Float64 must agree - both are double,
 * but a literal misread as float would break the va_arg stream).
 * flags: none
 * expect: 3.75
 * expect: 3.75
 * expect: 6.00
 * expect: 10.00
 * expect: 40.00
 */
#include <stdio.h>
_Float64 zc_add64(_Float64, _Float64);
_Float64 gc_add64(_Float64, _Float64);
_Float64 zc_three64(_Float64, _Float64, _Float64);
double gc_vsum64(int, ...);
double zc_vmix64(int, ...);
int main(void) {
    printf("%.2f\n", (double)zc_add64(1.5f64, 2.25f64));
    printf("%.2f\n", (double)gc_add64(1.5f64, 2.25f64));
    printf("%.2f\n", (double)zc_three64(1.0f64, 2.0f64, 3.0f64));
    printf("%.2f\n", gc_vsum64(4, 1.0f64, 2.0f64, 3.0f64, 4.0f64));
    printf("%.2f\n", zc_vmix64(6, 1.0f64, 2.0, 10, 3.0f64, 4.0, 20));
    return 0;
}
