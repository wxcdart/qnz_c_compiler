/* Sprint 734: a constant _Complex long double expression as a variadic
 * argument read 0+0i on x86-64. 1.0iL was typed _Complex double and
 * 1.0L + _Complex double kept the complex operand's type, so the caller
 * marshalled FP-stream slots while va_arg(_Complex long double) reads
 * the SysV MEMORY-class stack object. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static double v(int n, ...) {
    va_list ap; va_start(ap, n);
    _Complex long double z = va_arg(ap, _Complex long double);
    int t = va_arg(ap, int);
    va_end(ap);
    return (double)(__real__ z + __imag__ z) + t;
}

int main(void) {
    _Complex double cd = 7.5 + 8.5i;
    _Complex long double a = 7.5L + 8.5iL;
    printf("%g %g %g %g %g\n",
           v(0, 7.5L + 8.5iL, 7),
           v(0, 7.5L + 8.5L * 1.0iL, 7),
           v(0, 1.0L + cd, 7),
           v(0, a, 7),
           (double)(__real__ a + __imag__ a));
    return 0;
}
