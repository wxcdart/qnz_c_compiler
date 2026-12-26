#include <stdarg.h>
#include "s42_packed_memory.h"
int printf(const char *, ...);
long gc_mix(SIG) {
    return x.a + (long)x.b * 2 + y * 3 + (long)z * 4 + q.h * 5 + q.l * 6 + q.i * 7 + t * 8 +
           s.a * 9 + (long)s.b * 10 + (long)u * 11;
}
P gc_ret(long n) {
    P p;
    p.a = (char)n;
    p.b = (double)(n * 2);
    return p;
}
long gc_var(int n, ...) {
    va_list ap;
    long sum = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        P p = va_arg(ap, P);
        long l = va_arg(ap, long);
        sum = sum * 7 + p.a + (long)p.b * 2 + l * 3;
    }
    va_end(ap);
    return sum;
}
void gc_call_zc(void) {
    P x = {1, 2}, s = {3, 4};
    Q q = {5, 6, 7};
    long (*volatile f)(SIG) = zc_mix;
    P (*volatile g)(long) = zc_ret;
    P r = zc_ret(5), w = g(9);
    printf("%ld %ld %d %d %d %d %ld\n", zc_mix(x, 8, 9, q, 10, s, 11),
           f(s, 1, 2, q, 3, x, 4), r.a, (int)r.b, w.a, (int)w.b,
           zc_var(4, x, 1L, s, 2L, x, 3L, s, 4L));
}
