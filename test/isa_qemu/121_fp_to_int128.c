/* Sprint 769: FP -> __int128 conversion beyond signed-64 range.
 * Every conversion site (cast, initializer, assignment, compound
 * assignment, argument, return) used to convert through signed 64-bit
 * first, so |d| >= 2^63 saturated or garbaged on all targets.
 * isa-skip: aarch32 riscv32 (reference gcc has no __int128 on 32-bit
 * targets; zerocc side verified under QEMU directly, 64-bit ISAs run
 * the differential here). */
#include <stdio.h>

static int fails;
static void chk(__int128 x, unsigned long long hi, unsigned long long lo) {
    if ((unsigned long long)(x >> 64) != hi || (unsigned long long)x != lo) {
        printf("FAIL hi=%llx lo=%llx want %llx %llx\n",
               (unsigned long long)(x >> 64), (unsigned long long)x, hi, lo);
        fails++;
    }
}
__attribute__((noinline)) static __int128 ret128(double d) { return d; }
__attribute__((noinline)) static unsigned __int128 retu128(double d) { return d; }
__attribute__((noinline)) static long long arg128(__int128 v) {
    return (long long)(v >> 64);
}

int main(void) {
    volatile double big = 1180591620717411303424.0;   /* 2^70 */
    volatile double nbig = -1180591620717411303424.0;
    volatile double e30 = 1e30;
    volatile double ne30 = -1e30;
    volatile double e38 = 3.0e38;
    volatile float fbig = 1.0e30f;

    chk((__int128)1e30, 0xc9f2c9cd0ULL, 0x4675000000000000ULL); /* literal */
    chk((__int128)big, 0x40ULL, 0);
    chk((__int128)nbig, 0xffffffffffffffc0ULL, 0);
    chk((unsigned __int128)big, 0x40ULL, 0);
    chk((__int128)e30, 0xc9f2c9cd0ULL, 0x4675000000000000ULL);
    chk((__int128)ne30, 0xfffffff360d3632fULL, 0xb98b000000000000ULL);
    chk((unsigned __int128)e38, 0xe1b1e5f90f945000ULL, 0);
    volatile double two63 = 9223372036854775808.0;
    chk((__int128)two63, 0, 0x8000000000000000ULL); /* 2^63 */
    chk((__int128)123456789.75, 0, 0x75bcd15ULL);
    chk((__int128)-0.75, 0, 0);
    chk((__int128)fbig, 0xc9f2ca000ULL, 0);

    __int128 init = big;
    chk(init, 0x40ULL, 0);
    unsigned __int128 uinit = e38;
    chk((__int128)uinit, 0xe1b1e5f90f945000ULL, 0);
    __int128 asg;
    asg = nbig;
    chk(asg, 0xffffffffffffffc0ULL, 0);
    __int128 comp = 1;
    comp += big;
    chk(comp, 0x40ULL, 0); /* usual conversions: 1 lost in double */
    chk(ret128(e30), 0xc9f2c9cd0ULL, 0x4675000000000000ULL);
    chk((__int128)retu128(e38), 0xe1b1e5f90f945000ULL, 0);
    if (arg128(big) != 0x40) { printf("FAIL arg\n"); fails++; }

    printf("fails=%d\n", fails);
    return fails != 0;
}
