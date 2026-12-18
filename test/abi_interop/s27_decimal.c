/* ABI interop: s27 C23 _Decimal args & returns (SysV xmm ABI, BID).
 * _Decimal32 travels in the low 32 bits of an xmm register,
 * _Decimal64 in the low 64, _Decimal128 in the whole register
 * (SSE+SSEUP, like __float128); past the register window they ride
 * the stack stream in order (16-byte aligned for _Decimal128).
 * Unnamed (variadic) decimal args are NOT promoted. The providers
 * exercise arithmetic inside the callee so a representation or
 * marshalling mismatch shows up as wrong bits at the boundary.
 * flags: none
 * expect: 3180000000000177
 * expect: 3180000000000177
 * expect: 303c000000000000 0000000000000177
 * expect: 31800177
 * expect: 32000041
 * expect: 14.00
 * expect: 31a000000000005a
 * expect: 31a0000000000041
 * expect: 31a0000000000041
 * expect: 303e000000000000 0000000000000041
 * expect: 3160000000003931
 * expect: 41.2 2
 * expect: 31800177
 * expect: 303c000000000000 0000000000000177
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef _Decimal32 d32;
typedef _Decimal64 d64;
typedef _Decimal128 d128;
struct D64S { d64 v; int n; };

d64 zc_add64(d64, d64);
d64 gc_add64(d64, d64);
d128 zc_add128(d128, d128);
d32 gc_add32(d32, d32);
d32 zc_add32(d32, d32);
d128 gc_add128(d128, d128);
d64 zc_add9(d64, d64, d64, d64, d64, d64, d64, d64, d64);
d64 gc_mix(int, d64, double, d32, d128);
struct D64S zc_mks(d64, int);
d64 gc_vsum64(int, ...);
d64 zc_vsum64(int, ...);
d32 zc_vsum32(int, ...);
d128 gc_vsum128(int, ...);
double zc_cvt(d64, int);

static void p64(const char *tag, d64 v) {
    uint64_t w;
    memcpy(&w, &v, 8);
    printf("%s%016lx\n", tag, (unsigned long)w);
}
static void p128(d128 v) {
    uint64_t w[2];
    memcpy(w, &v, 16);
    printf("%016lx %016lx\n", (unsigned long)w[1], (unsigned long)w[0]);
}
static void p32(d32 v) {
    uint32_t w;
    memcpy(&w, &v, 4);
    printf("%08x\n", (unsigned)w);
}

int main(void) {
    p64("", zc_add64(1.5dd, 2.25dd));
    p64("", gc_add64(1.5dd, 2.25dd));
    p128(zc_add128(1.5dl, 2.25dl));
    p32(gc_add32(1.5df, 2.25df));
    p32(zc_vsum32(3, 1.0df, 2.0df, 3.5df));
    printf("%.2f\n", (double)gc_mix(7, 1.5dd, 0.5, 2.0df, 3.0dl));
    p64("", zc_add9(1.0dd, 1.0dd, 1.0dd, 1.0dd, 1.0dd, 1.0dd, 1.0dd, 1.0dd, 1.0dd));
    p64("", gc_vsum64(3, 1.0dd, 2.0dd, 3.5dd));
    p64("", zc_vsum64(3, 1.0dd, 2.0dd, 3.5dd));
    p128(gc_vsum128(3, 1.0dl, 2.0dl, 3.5dl));
    {
        struct D64S s = zc_mks(0.121dd, 121);
        p64("", s.v * (d64)s.n);
    }
    printf("%.1f %d\n", zc_cvt(1.25dd, 40), (int)zc_cvt(0.5dd, 2));
    p32(zc_add32(1.5df, 2.25df));
    p128(gc_add128(1.5dl, 2.25dl));
    return 0;
}
