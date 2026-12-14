/* Sprint 538 (S-D part 2): single-use constants fold into immediate
 * forms on non-x86 targets too (aarch64 imm12/logical, riscv imm12,
 * aarch32 modified imm). Shapes cover each op, negative constants,
 * shifted imm12, logical bitmask patterns, out-of-range constants
 * that must stay materialized, and compare immediates. */
#include <stdio.h>

__attribute__((noinline)) long f(long x) {
    long a = x + 100;
    long b = a & 255;
    long c = b | 4096;
    long d = c ^ 0xff00;
    long e = d << 3;
    long g = e >> 2;
    long h = g - 7;
    long i = h + -13;
    long j = i - -5;
    if (j < 1000) j += 1;
    if (j >= 50) j += 2;
    if (j == 12345) j += 4;
    return j;
}

__attribute__((noinline)) long big(long x) {
    long a = x + 8192;          /* imm12 shifted (aarch64) */
    long b = a & 0x5555555555555555L;  /* logical bitmask */
    long c = b | 0x00ff00ff00ff00ffL;
    long d = c + 123456789;     /* out of imm range everywhere */
    long e = d >> 13;
    unsigned long u = (unsigned long)e >> 5;
    return (long)u - 2048;
}

/* Sprint 539: unsigned compare against 0 (cmp #0 carry flag). */
__attribute__((noinline)) long cmp0(unsigned long x) {
    long r = 0;
    if (x > 0) r += 1;
    if (x <= 0) r += 2;
    if (x >= 0) r += 4;
    if (x < 0) r += 8;
    if (x == 0) r += 16;
    if (x != 0) r += 32;
    return r;
}

int main(void) {
    long r = f(3) + f(-100) + big(7) + big(-1) + cmp0(0) + cmp0(5);
    printf("%ld\n", r);
    return 0;
}
