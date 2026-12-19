/* Sprint 809: 128-bit div/mod on 32-bit targets.
 * Binop lowering returned TEMP_NONE for __int128 / and % on
 * AArch32/RISC-V32, so the generic path reinterpreted the address-form
 * object addresses as scalar values and segfaulted; compound /= and %=
 * were likewise unsupported. Both now route to the zero_rt helper
 * zc_divmod128_w32 (address-form operands/result).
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
static __int128 g;
struct S { __int128 m; };
__attribute__((noinline)) static __int128 dv(__int128 a, __int128 b) {
    return a / b;
}

int main(void) {
    volatile __int128 a = ((__int128)0x123456789abcdefULL << 64) |
                          0xfedcba9876543210ULL;
    volatile __int128 b = ((__int128)0x12345ULL << 64) | 0x6789abcdefULL;
    volatile long long s = 1000000007LL;
    volatile int seven = 7;

    chk(a / b, 0, 0x100005b001fULL);
    chk(a % b, 0x1210bULL, 0x2e40cefc9691421fULL);
    chk(-a / b, 0xffffffffffffffffULL, 0xfffffeffffa4ffe1ULL);
    chk(-a % b, 0xfffffffffffedef4ULL, 0xd1bf3103696ebde1ULL);
    chk(a / seven, 0x299c335ccf668fULL, 0xffd663cca3309970ULL);
    chk(a % s, 0, 0x24ec4bf0ULL);
    chk(a / -b, 0xffffffffffffffffULL, 0xfffffeffffa4ffe1ULL);
    chk(-a / -b, 0, 0x100005b001fULL);

    volatile __int128 imin = (__int128)1 << 127;
    volatile __int128 mone = -1;
    chk(imin / mone, 0x8000000000000000ULL, 0); /* INT128_MIN / -1 */
    chk(imin % mone, 0, 0);

    unsigned __int128 umax = ~(unsigned __int128)0;
    chk((__int128)(umax / (unsigned __int128)b), 0, 0xe1004ffb1c1eULL);
    chk((__int128)(umax % (unsigned __int128)b),
        0x51c9ULL, 0xa6f591cf6902b9fdULL);
    unsigned __int128 uc = umax;
    uc /= 3;
    chk((__int128)uc, 0x5555555555555555ULL, 0x5555555555555555ULL);
    unsigned __int128 uc2 = umax;
    uc2 %= 3;
    chk((__int128)uc2, 0, 0);

    __int128 c = a;
    c /= b;
    chk(c, 0, 0x100005b001fULL);
    __int128 d = a;
    d %= b;
    chk(d, 0x1210bULL, 0x2e40cefc9691421fULL);
    g = a;
    g /= b;
    chk(g, 0, 0x100005b001fULL);
    struct S st;
    st.m = a;
    st.m %= b;
    chk(st.m, 0x1210bULL, 0x2e40cefc9691421fULL);
    __int128 arr[2];
    arr[1] = a;
    arr[1] /= seven;
    chk(arr[1], 0x299c335ccf668fULL, 0xffd663cca3309970ULL);
    chk(dv(a, b), 0, 0x100005b001fULL);

    __int128 f = a;
    f /= 2.0; /* usual conversions: FP compound, converts back */
    chk(f, 0x91a2b3c4d5e6f8ULL, 0);

    __int128 konst =
        (((__int128)0x123456789abcdefULL << 64) | 0xfedcba9876543210ULL) / 7;
    chk(konst, 0x299c335ccf668fULL, 0xffd663cca3309970ULL);

    printf("fails=%d\n", fails);
    return fails != 0;
}
