/* Sprint 573: named scalar long double, with live register arguments. */
// flags: -fsignaling-nans
#include <stdarg.h>
int zc_named(long double x, int guard, double tail, ...) {
    va_list ap;
    va_start(ap, tail);
    int a = va_arg(ap, int);
    double b = va_arg(ap, double);
    va_end(ap);
    if (guard != 17 || tail != 2.5 || a != 29 || b != 1.5) return 2;
    return __builtin_issignaling(x);
}
