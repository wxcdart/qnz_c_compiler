#include <stdarg.h>
#include "s40_cdouble_tail.h"
int printf(const char *, ...);
int gc_mix(SIG) {
    return (int)(a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 +
                 __real__ x * 8 + __imag__ x * 9 + y * 10);
}
int gc_var(int n, ...) {
    va_list ap;
    int r = 0;
    va_start(ap, n);
    for (int i = 1; i <= 7; i++) r += i * (int)va_arg(ap, double);
    C x = va_arg(ap, C);
    double y = va_arg(ap, double);
    va_end(ap);
    return r + (int)__real__ x * 8 + (int)__imag__ x * 9 + (int)y * 10;
}
void gc_call_zc(void) {
    C x;
    __real__ x = 8;
    __imag__ x = 9;
    int (*volatile p)(SIG) = zc_mix;
    printf("%d %d %d\n", zc_mix(1, 2, 3, 4, 5, 6, 7, x, 10), p(1, 2, 3, 4, 5, 6, 7, x, 11),
           zc_var(7, 1., 2., 3., 4., 5., 6., 7., x, 12.));
}
