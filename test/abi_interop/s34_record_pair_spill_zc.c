/* ABI interop s34: zerocc side. */
#include <stdarg.h>
#include "s34_record_pair_spill.h"

long zc_ll5(long a, long b, long c, long d, long e, LL s, long z) {
    return a + b + c + d + e + s.x * 100 + s.y * 1000 + z * 10000;
}
long zc_dd7(double a, double b, double c, double d, double e, double f, double g, DD s, double z) {
    return (long)(a + b + c + d + e + f + g + s.x * 100 + s.y * 1000 + z * 10000);
}
long zc_ld6(long a, long b, long c, long d, long e, long f, LD s, double z) {
    return (long)(a + b + c + d + e + f + s.x * 100 + s.y * 1000 + z * 10000);
}
long zc_va(int skip, ...) {
    va_list ap;
    long sum = 0;
    va_start(ap, skip);
    for (int i = 0; i < skip; i++) sum += va_arg(ap, long);
    LL s = va_arg(ap, LL);
    long z = va_arg(ap, long);
    va_end(ap);
    return sum + s.x * 100 + s.y * 1000 + z * 10000;
}
long zc_named(long a, long b, long c, long d, long e, LL s, ...) {
    va_list ap;
    va_start(ap, s);
    long z = va_arg(ap, long);
    long w = va_arg(ap, long);
    va_end(ap);
    return a + b + c + d + e + s.x * 100 + s.y * 1000 + z * 10000 + w * 100000;
}
static LL make_ll(long x, long y) { LL s; s.x = x; s.y = y; return s; }

void zc_call_gc(void) {
    LL ll = {6, 7};
    DD dd = {8, 9};
    LD ld = {7, 8.0};
    printf("%ld %ld\n", gc_ll5(1, 2, 3, 4, 5, ll, 8),
           gc_ll5(1, 2, 3, 4, 5, make_ll(6, 7), 8));
    printf("%ld %ld\n", gc_dd7(1, 2, 3, 4, 5, 6, 7, dd, 2),
           gc_ld6(1, 2, 3, 4, 5, 6, ld, 9));
    printf("%ld %ld %ld\n", gc_va(4, 1L, 2L, 3L, 4L, ll, 8L),
           gc_va(5, 1L, 2L, 3L, 4L, 5L, ll, 8L),
           gc_va(2, 1L, 2L, ll, 8L));
    printf("%ld\n", gc_named(1, 2, 3, 4, 5, ll, 8L, 9L));
}
