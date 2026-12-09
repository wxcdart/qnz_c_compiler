/* Sprint 448: on aarch32 a 64-bit shift is a helper call (zc_shl64 /
 * zc_shr64 / zc_sar64) returning its pair in r0:r1. The lvalue address
 * temp for `w |= w << 8` is live across that call; if register
 * allocation places it in a caller-saved register (r1 in the original
 * memset crash) the helper clobbers it and the store faults. This is
 * the shape zero_rt's memset uses to build its fill word, which made
 * memset(b, 0, n) segfault for n >= 8 under --zerocc-link. */
#include <stdio.h>
#include <string.h>

__attribute__((noinline)) static unsigned long long shl_or(unsigned x) {
    unsigned long long w = x;
    w |= (w << 8);
    w |= (w << 16);
    w |= (w << 32);
    return w;
}

__attribute__((noinline)) static unsigned long long shr_store(unsigned long long x) {
    unsigned long long w = x;
    w = w | (w >> 8);
    return w;
}

__attribute__((noinline)) static long long sar_store(long long x) {
    long long w = x;
    w = w | (w >> 8);
    return w;
}

int main(void) {
    char b[20];
    for (int i = 0; i < 20; i++) b[i] = 7;
    memset(b, 0, 20);
    int sum = 0;
    for (int i = 0; i < 20; i++) sum += b[i];
    printf("memset sum=%d\n", sum);
    printf("shl %llx\n", shl_or(0x5a));
    printf("shr %llx\n", shr_store(0x5a5a5a5a5a5a5a5aULL));
    printf("sar %llx\n", (unsigned long long)sar_store((long long)0xff5a5a5a5a5a5a5aULL));
    return 0;
}
