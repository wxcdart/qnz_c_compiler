/* ABI interop s35: zerocc side. */
#include <stdarg.h>
#include "s35_int128_spill.h"

long zc_i5(long a, long b, long c, long d, long e, I x, long z) {
    return a + b + c + d + e + lo(x) * 100 + hi(x) * 1000 + z * 10000;
}
long zc_i7(long a, long b, long c, long d, long e, long f, long g, I x, long z) {
    return a + b + c + d + e + f + g + lo(x) * 100 + hi(x) * 1000 + z * 10000;
}
long zc_va(int skip, ...) {
    va_list ap;
    long sum = 0;
    va_start(ap, skip);
    for (int i = 0; i < skip; i++) sum += va_arg(ap, long);
    I x = va_arg(ap, I);
    long z = va_arg(ap, long);
    va_end(ap);
    return sum + lo(x) * 100 + hi(x) * 1000 + z * 10000;
}
long zc_named(long a, long b, long c, long d, long e, I x, ...) {
    va_list ap;
    va_start(ap, x);
    long z = va_arg(ap, long);
    long w = va_arg(ap, long);
    va_end(ap);
    return a + b + c + d + e + lo(x) * 100 + hi(x) * 1000 + z * 10000 + w * 100000;
}

void zc_call_gc(void) {
    I x = make(6, 7);
    long base = 0;
    long (*nested)(long, long, long, long, long, I, long);
    printf("%ld %ld\n", gc_i5(1, 2, 3, 4, 5, x, 8), gc_i7(1, 2, 3, 4, 5, 6, 7, x, 8));
    printf("%ld %ld %ld\n", gc_va(4, 1L, 2L, 3L, 4L, x, 8L),
           gc_va(5, 1L, 2L, 3L, 4L, 5L, x, 8L), gc_va(2, 1L, 2L, x, 8L));
    printf("%ld\n", gc_named(1, 2, 3, 4, 5, x, 8L, 9L));
    nested = gc_i5;
    printf("%ld %ld\n", nested(1, 2, 3, 4, 5, x, 8), base);
}
