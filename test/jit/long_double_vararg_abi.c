/* Sprint 524: long-double variadic arguments use the SysV x87 stack
 * layout (16-byte slots) in both directions. Expression arguments
 * (v + 1) must keep their long-double type through the usual
 * arithmetic conversions, and va_arg(ap, long double) must read the
 * overflow (stack) area, not the FP register save area. */
#include <stdarg.h>
#include <complex.h>
#include <stdio.h>

static long double vsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, long double);
    va_end(ap);
    return s;
}

static long double vmix(int n, ...) {
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) {
        s += va_arg(ap, long double);
        s += va_arg(ap, double);
        s += va_arg(ap, int);
    }
    va_end(ap);
    return s;
}

static _Complex long double csum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    _Complex long double s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, _Complex long double);
    va_end(ap);
    return s;
}

struct S { long double x; int k; };
static long double ssum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) {
        struct S v = va_arg(ap, struct S);
        s += v.x + v.k;
    }
    va_end(ap);
    return s;
}

int main(void) {
    volatile long double v = 1.5L;
    printf("%.1Lf %.1Lf\n", v, v + 1);
    printf("%.1Lf %.1Lf %.1Lf\n", v, v + 1, v + 2);
    printf("sum=%.1Lf\n", vsum(3, v, v + 1, v + 2));
    printf("sum10=%.1Lf\n",
           vsum(10, v, v + 1, v + 2, v + 3, v + 4,
                v + 5, v + 6, v + 7, v + 8, v + 9));
    printf("mix=%.1Lf\n", vmix(2, v, 0.5, 10, v + 1, 1.5, 20));
    printf("one=%.1Lf two=%.1Lf\n", v, (long double)(v * 2));
    _Complex long double ca = v + 2.0L * I, cb = (v + 1) + 3.0L * I;
    _Complex long double cr = csum(2, ca, cb);
    printf("cx=%.1Lf+%.1Lfi\n", creall(cr), cimagl(cr));
    struct S s1 = {v, 10}, s2 = {v + 1, 20};
    printf("st=%.1Lf\n", ssum(2, s1, s2));
    return 0;
}
