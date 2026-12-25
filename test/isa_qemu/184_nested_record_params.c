/* Two-word records passed to a nested function through a pointer, including
 * one that starts at the last argument register. */
#include <stdio.h>
typedef struct { long a, b; } LL;
typedef struct { int a, b, c, d; } I4;
typedef struct { long long a; int b; } QI;

int main(void)
{
    volatile int base = 1000;
    LL l = {6, 7};
    I4 q = {1, 2, 3, 4};
    QI m = {8, 9};
    long ll(LL s, LL t) { return base + s.a * 1000 + s.b * 100 + t.a * 10 + t.b; }
    long i4(I4 s, int k) { return base + s.a * 10000 + s.b * 1000 + s.c * 100 + s.d * 10 + k; }
    long qi(int k, QI s) { return base + k * 100 + (long)s.a * 10 + s.b; }
    long at5(long a, long b, long c, long d, long e, LL s, long z) { return base + a + b + c + d + e + s.a * 1000 + s.b * 100 + z; }
    long at6(long a, long b, long c, long d, long e, long f, LL s, long z) { return base + a + b + c + d + e + f + s.a * 1000 + s.b * 100 + z; }
    long at7(long a, long b, long c, long d, long e, long f, long g, LL s, long z) { return base + a + b + c + d + e + f + g + s.a * 1000 + s.b * 100 + z; }
    long (*p1)(LL, LL) = ll;
    long (*p2)(I4, int) = i4;
    long (*p3)(int, QI) = qi;
    long (*p5)(long, long, long, long, long, LL, long) = at5;
    long (*p6)(long, long, long, long, long, long, LL, long) = at6;
    long (*p7)(long, long, long, long, long, long, long, LL, long) = at7;
    printf("%ld %ld %ld\n", p1(l, l), p2(q, 5), p3(2, m));
    printf("%ld %ld %ld\n", p5(1, 2, 3, 4, 5, l, 9), p6(1, 2, 3, 4, 5, 6, l, 9), p7(1, 2, 3, 4, 5, 6, 7, l, 9));
    printf("%ld %ld %ld\n", at5(1, 2, 3, 4, 5, l, 9), at6(1, 2, 3, 4, 5, 6, l, 9), at7(1, 2, 3, 4, 5, 6, 7, l, 9));
    return 0;
}
