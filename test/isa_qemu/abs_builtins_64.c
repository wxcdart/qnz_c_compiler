/* Sprint 1348: the integer abs built-ins keep all 64 bits on every target,
 * and labs follows the width of long. */
#include <stdio.h>

extern long long llabs(long long);
extern long labs(long);
extern int abs(int);

__attribute__((noinline)) static long long by_name(long long x) { return llabs(x); }
__attribute__((noinline)) static long long by_builtin(long long x) { return __builtin_llabs(x); }
__attribute__((noinline)) static long by_long(long x) { return labs(x); }
__attribute__((noinline)) static long long widened(int x) { return llabs(x); }
__attribute__((noinline)) static int narrowed(long long x) { return abs((int)x) + abs(x); }

int main(void) {
    volatile long long in[] = {0, -1, -5, 7000000000LL, -6000000000LL, -0x100000000LL,
                               -0x7fffffffffffffffLL};
    for (unsigned i = 0; i < sizeof in / sizeof in[0]; i++) {
        long long v = in[i];
        printf("%lld %lld %lld\n", by_name(v), by_builtin(v), llabs(v) - 1);
    }
    volatile long l = -2000000000L;
    volatile int k = -2147483647;
    volatile long long w = -3;
    printf("%ld %ld\n", by_long(l), labs(l) - 1);
    printf("%lld %lld\n", widened(k), llabs(-6000000000LL));
    printf("%d\n", narrowed(w));
    return 0;
}
