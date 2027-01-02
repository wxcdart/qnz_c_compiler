/* Sprint 1615: on 32-bit targets a nested function read a captured 64-bit
 * integer from the capture pointer slot, not from the enclosing variable. */
#include <stdio.h>

int main(void) {
    long long a = 100, b = 7;
    unsigned long long w = 0x100000001ULL;
    int i = 10;
    short s = 4;
    double d = 1.5;

    void update(void) {
        long long t = b;
        printf("%lld %llu\n", t, w);
        a += b; a -= b * 2; a *= b; a /= b; a %= 64 + b;
        printf("%lld\n", a);
        a = a + b; a += i; a <<= 2; a |= b; a ^= b + 1; a++; --a;
        printf("%lld\n", a);
        i += b; i += i * 3; s += b; w += b; w *= 3;
        printf("%d %d %llu\n", i, s, w);
        d += a; a += d; i += d;
        printf("%lld %d %.6f\n", a, i, d);
    }

    update();
    printf("%lld %llu %d %d %.6f\n", a, w, i, s, d);
    return 0;
}
