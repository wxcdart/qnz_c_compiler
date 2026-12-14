/* Sprint 561 follow-up: call-argument temps must not be hinted into
 * ABI argument registers. Emitters move argument temps into place
 * sequentially; a temp sitting in another argument's destination
 * register is clobbered before its own move. Shape from ilp32 fuzz
 * seed 1 (aarch32 varargs mismatch): mixed int/unsigned/long long
 * variadic arguments after a fixed parameter. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) void f(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int v0 = va_arg(ap, int);
    unsigned int v1 = va_arg(ap, unsigned int);
    long long v2 = va_arg(ap, long long);
    va_end(ap);
    printf("%d %llu %lld\n", v0, (unsigned long long)v1, v2);
}

__attribute__((noinline)) long g(long a, long b, long c, long d,
                                 long e, long h) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * h;
}

int main(void) {
    int a0 = -87;
    unsigned int a1 = (unsigned int)(-2147483648LL);
    long long a2 = 1000LL;
    f(3, a0, a1, a2);
    printf("%ld\n", g(1, 2, 3, 4, 5, 6));
    return 0;
}
