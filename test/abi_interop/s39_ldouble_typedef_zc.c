#include "s39_ldouble_typedef.h"
int printf(const char *, ...);
T zc_mix(T a, long z, double y, U b, int w) {
    return a * 100000 + (T)z * 10000 + (T)y * 1000 + b * 10 + w;
}
void zc_call_gc(void) {
    T (*volatile fp)(T, long, double, U, int) = gc_mix;
    printf("%.0Lf %.0Lf\n", gc_mix(1, 2, 3, 4, 5), fp(6, 7, 8, 9, 1));
}
