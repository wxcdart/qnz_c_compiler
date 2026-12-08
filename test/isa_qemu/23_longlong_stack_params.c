#include <stdio.h>
/* Sprint 429: on aarch32 a long long parameter that lands on the caller stack
 * was read from the riscv32 frame offset (16) instead of the AArch32 one (8),
 * so the callee saw garbage. Also covers a 16-byte struct of long longs. */
typedef struct { long long r, i; } P;
__attribute__((noinline)) long long f(int a, int b, int c, long long x, long long y, int d) {
    return a + b * 10 + c * 100 + x * 1000 + y * 100000 + d * 10000000LL;
}
__attribute__((noinline)) P mk(long long a, long long b) { P z; z.r = a; z.i = b; return z; }
__attribute__((noinline)) long long sum(P z) { return z.r * 10 + z.i; }
__attribute__((noinline)) long long sum2(int a, int b, int c, P z, int d) {
    return a + b + c + z.r * 10 + z.i * 100 + d * 1000;
}
int main(void) {
    printf("f %lld\n", f(1, 2, 3, 4, 5, 6));
    P z = mk(0x100000007LL, 0x200000008LL);
    printf("mk %llx %llx\n", (unsigned long long)z.r, (unsigned long long)z.i);
    printf("sum %lld\n", sum(z));
    printf("sum2 %lld\n", sum2(1, 2, 3, z, 4));
    return 0;
}
