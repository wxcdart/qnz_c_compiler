#include "s39_ldouble_typedef.h"
int printf(const char *, ...);
T gc_mix(T a, long z, double y, U b, int w) {
    return a * 100000 + (T)z * 10000 + (T)y * 1000 + b * 10 + w;
}
void gc_call_zc(void) {
    T (*volatile fp)(T, long, double, U, int) = zc_mix;
    printf("%.0Lf %.0Lf\n", zc_mix(1, 2, 3, 4, 5), fp(6, 7, 8, 9, 1));
}
