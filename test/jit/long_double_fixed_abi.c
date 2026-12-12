/* Sprint 526: fixed-argument long double uses the SysV memory-class
 * stack layout for internal callees too (cross-TU s29 covers the
 * external boundary). Internal shapes must not regress: direct,
 * function-pointer, mixed parameter lists, _Complex long double,
 * and a frameless-leaf candidate (single LD param, no calls). */
#include <stdio.h>
static long double leaf(long double a) { return a + 1; }
static long double three(long double a, long double b, long double c) {
    return a + b + c;
}
static long double mix(int i, double d, long double a, int j, double e,
                       long double b) {
    return i + d + a + j + e + b;
}
static _Complex long double cx(_Complex long double z, long double a) {
    return z + a;
}
static long double tailrec(int n, long double a) {
    if (n <= 0) return a;
    return tailrec(n - 1, a + 1);
}
static _Complex long double scalarret(long double a) { return a; }
int main(void) {
    volatile long double v = 1.5L;
    volatile _Complex long double z; __real__ z = 3.0L; __imag__ z = 4.0L;
    long double (*fp)(long double, long double, long double) = three;
    printf("leaf=%.1Lf\n", leaf(v + 2));
    printf("three=%.1Lf\n", three(v, v + 1, v + 4));
    printf("fp=%.1Lf\n", fp(v, v + 1, v + 4));
    printf("mix=%.1Lf\n", mix(10, 0.5, v, 20, 1.5, v + 1));
    _Complex long double r = cx(z, v - 0.5L);
    printf("cx=%.1Lf+%.1Lfi\n", __real__ r, __imag__ r);
    printf("tail=%.1Lf\n", tailrec(3, v));
    r = scalarret(v + 1);
    printf("scalarret=%.1Lf+%.1Lfi\n", __real__ r, __imag__ r);
    return 0;
}
