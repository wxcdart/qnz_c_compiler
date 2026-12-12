/* ABI interop s28: long-double vararg provider compiled by ZEROCC. */
/* flags: none */
#include <stdarg.h>
long double zc_ldsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, long double);
    va_end(ap);
    return s;
}
long double zc_ldmix(int n, ...) {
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
