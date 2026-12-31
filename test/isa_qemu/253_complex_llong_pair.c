/* Sprint 1495: _Complex long long at the register/stack edge and through
 * va_arg, plus an align-8 one-byte record passed variadically. */
#include <stdarg.h>
#include <stdio.h>

#if __SIZEOF_LONG__ == 8
typedef _Complex long long cll;

static long long sum(cll v) { return __real__ v * 100 + __imag__ v; }

__attribute__((noinline)) static long long after5(long a, long b, long c,
                                                  long d, long e, cll v, long f) {
    return a + b + c + d + e + sum(v) * 10 + f;
}

__attribute__((noinline)) static long long after7(long a, long b, long c, long d,
                                                  long e, long g, long h, cll v, long f) {
    return a + b + c + d + e + g + h + sum(v) * 10 + f;
}

__attribute__((noinline)) static void va(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        long tag = va_arg(ap, long);
        cll v = va_arg(ap, cll);
        printf("va %ld %lld\n", tag, sum(v));
    }
    va_end(ap);
}

static void pairs(void) {
    cll v;
    __real__ v = 12;
    __imag__ v = 34;
    printf("%lld %lld\n", after5(1, 2, 3, 4, 5, v, 6), after7(1, 2, 3, 4, 5, 6, 7, v, 8));
    va(4, 1L, v, 2L, v, 3L, v, 4L, v);
}
#else
static void pairs(void) {}
#endif

struct __attribute__((aligned(8))) al8 { char a; };

__attribute__((noinline)) static void va8(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        struct al8 s = va_arg(ap, struct al8);
        int tag = va_arg(ap, int);
        printf("al8 %d %d\n", s.a, tag);
    }
    va_end(ap);
}

int main(void) {
    struct al8 x = {7}, y = {9};
    va8(4, x, 1, y, 2, x, 3, y, 4);
    pairs();
    return 0;
}
