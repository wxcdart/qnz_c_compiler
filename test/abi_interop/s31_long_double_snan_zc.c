/* Sprint 573/588: long-double signaling NaN boundary provider. */
// flags: -fsignaling-nans
#include <stdarg.h>
struct one_ld { long double x; };
int zc_named(long double x, int guard, double tail, ...) {
    va_list ap;
    va_start(ap, tail);
    int a = va_arg(ap, int);
    double b = va_arg(ap, double);
    va_end(ap);
    if (guard != 17 || tail != 2.5 || a != 29 || b != 1.5) return 2;
    return __builtin_issignaling(x);
}
int zc_unnamed(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int mask = 0;
    for (int i = 0; i < n; i++)
        mask = mask * 2 + __builtin_issignaling(va_arg(ap, long double));
    va_end(ap);
    return mask;
}
long double zc_ret(long double x) { return x; }
_Complex long double zc_ret_cx(_Complex long double x) { return x; }
struct one_ld zc_ret_struct(struct one_ld x) { return x; }
