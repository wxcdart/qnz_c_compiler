/* test/jit/avx512_fp16_scalar_round_test.c - AVX512-FP16 scalar embedded-rounding forms
 * (_mm_{add,sub,mul,div,sqrt,fmadd,fmsub,fnmadd,fnmsub}_round_sh, _mm_cvt_round{ss,sd,i32,i64}_sh,
 * _mm_cvt_roundsh_i{32,64}) in all four rounding modes plus CUR_DIRECTION. Inputs are
 * picked so the modes give different results. Output is diffed against gcc. */
#include <stdio.h>
#ifndef __AVX512FP16__
/* Embedded rounding is hardware-only: without -mavx512fp16 there is nothing to test.
 * (avx512fp16 is named in this comment so tools/verify/avx512_diff.py treats it as an FP16 test.) */
int main(void) { puts("skipped: needs -mavx512fp16"); return 0; }
#else
#include <string.h>
#include <immintrin.h>

static __m128h mk(unsigned short h0) {
    unsigned short v[8] = {h0, 0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777};
    __m128h r; memcpy(&r, v, 16); return r;
}
static void dump(const char *n, int m, __m128h h) {
    unsigned short v[8]; memcpy(v, &h, 16);
    printf("%s m%d:", n, m); for (int i = 0; i < 8; i++) printf(" %04x", v[i]); printf("\n");
}
#define MODES(X) X(_MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC, 0) X(_MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC, 1) \
                 X(_MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC, 2) X(_MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC, 3) X(_MM_FROUND_CUR_DIRECTION, 4)
int main(void) {
    /* 1.0 + tiny, 1/3, -1/3, 0.1, 2.5, -2.5, 3.5, 1.0009765625+, 1000.5 */
    unsigned short vs[] = {0x3C00, 0x3555, 0xB555, 0x2E66, 0x4100, 0xC100, 0x4300, 0x3C01, 0x63D1, 0x1001};
    int n = sizeof(vs) / sizeof(vs[0]);
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
        __m128h a = mk(vs[i]), b = mk(vs[j]), c = mk(vs[(i + j) % n]);
#define T(RC, M) \
        dump("add", M, _mm_add_round_sh(a, b, RC)); dump("sub", M, _mm_sub_round_sh(a, b, RC)); \
        dump("mul", M, _mm_mul_round_sh(a, b, RC)); dump("div", M, _mm_div_round_sh(a, b, RC)); \
        dump("sqrt", M, _mm_sqrt_round_sh(a, b, RC)); dump("fma", M, _mm_fmadd_round_sh(a, b, c, RC)); \
        dump("fms", M, _mm_fmsub_round_sh(a, b, c, RC)); dump("fnma", M, _mm_fnmadd_round_sh(a, b, c, RC)); \
        dump("fnms", M, _mm_fnmsub_round_sh(a, b, c, RC));
        MODES(T)
    }
    for (int i = 0; i < n; i++) {
        __m128h a = mk(vs[i]);
        float f = (float)(i * 1.37 + 0.1) / 3.0f; double d = (double)i / 7.0 + 0.000123;
        __m128 fs = _mm_set_ss(f); __m128d ds = _mm_set_sd(d);
#define U(RC, M) \
        dump("ss2sh", M, _mm_cvt_roundss_sh(a, fs, RC)); dump("sd2sh", M, _mm_cvt_roundsd_sh(a, ds, RC)); \
        dump("i32", M, _mm_cvt_roundi32_sh(a, 2049 + i * 37, RC)); dump("i64", M, _mm_cvt_roundi64_sh(a, 123456789LL * (i + 1), RC)); \
        printf("sh2i m%d: %d %lld\n", M, _mm_cvt_roundsh_i32(a, RC), _mm_cvt_roundsh_i64(a, RC));
        MODES(U)
    }
    return 0;
}
#endif
