/* Sprint 716: __int128 -> float/double on AArch32/RISC-V32. The 128-bit
 * value model on 32-bit targets is address-form; conversion must read all
 * four words and round to nearest even (including exact ties and sticky
 * bits below the tie), for signed and unsigned, explicit and implicit.
 * isa-skip: aarch32 riscv32 (reference gcc has no __int128 on 32-bit
 * targets; zerocc side verified under QEMU directly, 64-bit ISAs run
 * the differential here). */
#include <stdio.h>
#include <string.h>

static unsigned long long dbits(double d) {
    unsigned long long u;
    memcpy(&u, &d, sizeof u);
    return u;
}
static unsigned int fbits(float f) {
    unsigned int u;
    memcpy(&u, &f, sizeof u);
    return u;
}

__int128 g128 = (__int128)1 << 70;
struct S { __int128 m; };
volatile int seed = 9;

int main(void) {
    __int128 v = (__int128)1 << 70;
    if (dbits((double)v) != dbits(1180591620717411303424.0)) return 1;
    if (fbits((float)v) != fbits(1180591620717411303424.0f)) return 2;
    unsigned __int128 u = (unsigned __int128)3 << 100;
    if (dbits((double)u) != dbits(3802951800684688204490109616128.0)) return 3;
    __int128 neg = -((__int128)1 << 65);
    if (dbits((double)neg) != dbits(-36893488147419103232.0)) return 4;
    /* Exact ties at 2^70 (ulp 2^18) and sticky below/above the tie. */
    __int128 tie_down = v + ((__int128)1 << 17);
    if (dbits((double)tie_down) != dbits(1180591620717411303424.0)) return 5;
    __int128 above_tie = tie_down + 1;
    if (dbits((double)above_tie) != dbits(1180591620717411565568.0)) return 6;
    __int128 tie_up = v + 3 * ((__int128)1 << 17);
    if (dbits((double)tie_up) != dbits(1180591620717411827712.0)) return 7;
    /* Extremes. */
    __int128 smax = (__int128)(((unsigned __int128)1 << 127) - 1);
    if (dbits((double)smax) != dbits(170141183460469231731687303715884105728.0)) return 8;
    __int128 smin = -((__int128)1 << 126) * 2;
    if (dbits((double)smin) != dbits(-170141183460469231731687303715884105728.0)) return 9;
    unsigned __int128 umax = ~(unsigned __int128)0;
    if (dbits((double)umax) != dbits(340282366920938463463374607431768211456.0)) return 10;
    /* Small and implicit conversions. */
    __int128 small = seed + 7;
    double dsmall = small;
    if (dsmall != 16.0) return 11;
    double dmix = v + 0.5;
    if (dbits(dmix) != dbits(1180591620717411303424.0)) return 12;
    float fsmall = (float)(seed * -3);
    if (fsmall != -27.0f) return 13;
    /* Global, member, array element, deref sources. */
    if (dbits((double)g128) != dbits(1180591620717411303424.0)) return 14;
    struct S s;
    s.m = (__int128)seed << 65;
    if (dbits((double)s.m) != dbits(332041393326771929088.0)) return 15;
    __int128 arr[2];
    arr[1] = (__int128)5 << 80;
    if (dbits((double)arr[1]) != dbits(6044629098073145873530880.0)) return 16;
    __int128 *p = &v;
    if (dbits((double)*p) != dbits(1180591620717411303424.0)) return 17;
    /* Compound assignment and arithmetic feeding conversion. */
    __int128 acc = (__int128)1 << 60;
    acc += acc;
    acc *= 4;
    if (dbits((double)acc) != dbits(9223372036854775808.0)) return 18;
    if (!((v >> 64) == 64 && (v < tie_down) && (umax > (unsigned __int128)smax))) return 19;
    printf("ok\n");
    return 0;
}
