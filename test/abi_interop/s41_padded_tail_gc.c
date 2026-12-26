#include <stdarg.h>
#include "s41_padded_tail.h"
int printf(const char *, ...);
long gc_mix(SIG) {
    return x.a + x.b * 2 + y * 3 + (long)q.d * 4 + (long)z * 5 + r1 * 6 + r2 * 7 +
           r3 * 8 + r4 * 9 + r5 * 10 + s.a * 11 + s.b * 12 + t * 13;
}
long gc_var(int n, ...) {
    va_list ap;
    long sum = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        P p = va_arg(ap, P);
        Q q = va_arg(ap, Q);
        long l = va_arg(ap, long);
        sum = sum * 7 + p.a + p.b * 2 + (long)q.d * 3 + l * 4;
    }
    va_end(ap);
    return sum;
}
void gc_call_zc(void) {
    P x = {1, 2}, s = {3, 4};
    Q q = {5};
    long (*volatile f)(SIG) = zc_mix;
    printf("%ld %ld %ld\n", zc_mix(x, 6, q, 7, 8, 9, 10, 11, 12, s, 13),
           f(s, 1, q, 2, 3, 4, 5, 6, 7, x, 8),
           zc_var(4, x, q, 1L, s, q, 2L, x, q, 3L, s, q, 4L));
}
