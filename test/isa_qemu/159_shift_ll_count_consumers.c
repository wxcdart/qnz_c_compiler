/* An ILP32 shift with a long long count still has the promoted type of
 * its left operand. Exercise consumers beyond the Sprint 964 FP fix. */
#include <stdarg.h>
#include <stdio.h>

__attribute__((noinline)) static int tail(int marker, ...) {
    va_list ap;
    va_start(ap, marker);
    int shifted = va_arg(ap, int);
    int sentinel = va_arg(ap, int);
    va_end(ap);
    return marker == 9 && shifted == 12 && sentinel == 17;
}

__attribute__((noinline)) static int fixed(int shifted, int sentinel) {
    return shifted == 12 && sentinel == 17;
}

__attribute__((noinline)) static unsigned long long widen(unsigned x, long long n) {
    return (unsigned long long)(x << n);
}

__attribute__((noinline)) static long long widen_signed(int x, long long n) {
    return (long long)(x >> n);
}

__attribute__((noinline)) static int check(int x, long long n, unsigned long long wide) {
    int result = 0;
    if (tail(9, x << n, 17)) result |= 1;
    if (fixed(x << n, 17)) result |= 2;
    if ((x << n) == 12.0) result |= 4;
    if ((wide << n) == 0x400000000ULL) result |= 8;
    return result;
}

int main(void) {
    volatile int x = 3;
    volatile int negative = -12;
    volatile unsigned wrap = 0x40000000u;
    volatile unsigned high = 0x20000000u;
    volatile long long n = 2;
    volatile unsigned long long wide = 0x100000000ULL;
    int result = check(x, n, wide);
    if (widen(wrap, n) == 0 && widen(high, n) == 0x80000000ULL) result |= 16;
    if (widen_signed(negative, n) == -3) result |= 32;
    printf("%d\n", result);
    return result == 63 ? 0 : 1;
}
