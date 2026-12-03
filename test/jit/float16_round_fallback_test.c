/* test/jit/float16_round_fallback_test.c - AVX512-FP16 scalar embedded-
 * rounding forms (_mm_*_round_sh, _mm_cvt_round*_sh, _mm_cvt_roundsh_i*)
 * and the SAE-only forms (_mm_{min,max}_round_sh, _mm_cvt_roundsh_{ss,sd},
 * _mm_cvtt_roundsh_i{32,64}) WITHOUT -mavx512fp16: the software fallback
 * in the virtual immintrin header must declare them and apply the
 * requested rounding mode (previously they existed only under
 * __AVX512FP16__, so this file failed to compile without the flag).
 * Expected values are hand-computed from the exact operands. */
#include <stdio.h>
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512fp16")
#endif
#include <string.h>
#include <immintrin.h>

static __m128h mk(unsigned short h0) {
    unsigned short v[8] = {h0, 0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777};
    __m128h r; memcpy(&r, v, 16); return r;
}
static unsigned short lane0(__m128h h) {
    unsigned short v[8]; memcpy(v, &h, 16); return v[0];
}
static unsigned short lane3(__m128h h) {
    unsigned short v[8]; memcpy(v, &h, 16); return v[3];
}

static int fails = 0;
#define CK(expr, want) do { \
    unsigned int _g = (unsigned int)(expr); \
    if (_g != (unsigned int)(want)) { \
        printf("FAIL line %d: got %04x want %04x\n", __LINE__, _g, (unsigned int)(want)); \
        fails++; \
    } \
} while (0)

#define RNE  (_MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC)
#define DOWN (_MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC)
#define UP   (_MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC)
#define ZERO (_MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC)

int main(void) {
#ifndef __ZEROCC__
    /* The gcc-built reference binary contains real FP16 instructions
     * (see the target pragma above); skip on hosts without AVX512-FP16.
     * Under zerocc the software fallback always runs. */
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    /* 1.0 + 2^-11 is exactly halfway between 0x3C00 (1.0) and 0x3C01. */
    CK(lane0(_mm_add_round_sh(mk(0x3C00), mk(0x1000), RNE)), 0x3C00);
    CK(lane0(_mm_add_round_sh(mk(0x3C00), mk(0x1000), DOWN)), 0x3C00);
    CK(lane0(_mm_add_round_sh(mk(0x3C00), mk(0x1000), UP)), 0x3C01);
    CK(lane0(_mm_add_round_sh(mk(0x3C00), mk(0x1000), ZERO)), 0x3C00);
    /* Negative halfway: floor goes to the larger magnitude. */
    CK(lane0(_mm_add_round_sh(mk(0xBC00), mk(0x9000), RNE)), 0xBC00);
    CK(lane0(_mm_add_round_sh(mk(0xBC00), mk(0x9000), DOWN)), 0xBC01);
    CK(lane0(_mm_add_round_sh(mk(0xBC00), mk(0x9000), UP)), 0xBC00);
    CK(lane0(_mm_add_round_sh(mk(0xBC00), mk(0x9000), ZERO)), 0xBC00);
    /* Same halfway reached by subtraction: (1 + 2^-10) - 2^-11. */
    CK(lane0(_mm_sub_round_sh(mk(0x3C01), mk(0x1000), UP)), 0x3C01);
    CK(lane0(_mm_sub_round_sh(mk(0x3C01), mk(0x1000), RNE)), 0x3C00);
    /* Exact product: all modes agree (2.25 = 0x4080). Lanes 1..7 kept. */
    __m128h pr = _mm_mul_round_sh(mk(0x3E00), mk(0x3E00), DOWN);
    CK(lane0(pr), 0x4080);
    CK(lane3(pr), 0x3333);
    /* 1/3: 0x3555 below, 0x3556 above. */
    CK(lane0(_mm_div_round_sh(mk(0x3C00), mk(0x4200), RNE)), 0x3555);
    CK(lane0(_mm_div_round_sh(mk(0x3C00), mk(0x4200), UP)), 0x3556);
    CK(lane0(_mm_div_round_sh(mk(0x3C00), mk(0x4200), DOWN)), 0x3555);
    /* sqrt(2): 0x3DA8 below, 0x3DA9 above. */
    CK(lane0(_mm_sqrt_round_sh(mk(0), mk(0x4000), RNE)), 0x3DA8);
    CK(lane0(_mm_sqrt_round_sh(mk(0), mk(0x4000), UP)), 0x3DA9);
    CK(lane0(_mm_sqrt_round_sh(mk(0), mk(0x4000), DOWN)), 0x3DA8);
    /* fmadd: 1.5*1.5 + 2^-11 = 2.25 + 2^-11, below the 2^-10 halfway. */
    CK(lane0(_mm_fmadd_round_sh(mk(0x3E00), mk(0x3E00), mk(0x1000), RNE)), 0x4080);
    CK(lane0(_mm_fmadd_round_sh(mk(0x3E00), mk(0x3E00), mk(0x1000), UP)), 0x4081);
    CK(lane0(_mm_fmadd_round_sh(mk(0x3E00), mk(0x3E00), mk(0x1000), DOWN)), 0x4080);
    /* float -> half with modes: 1 + 2^-11 halfway again. */
    __m128 fone = _mm_set_ss(1.00048828125f);
    CK(lane0(_mm_cvt_roundss_sh(mk(0), fone, RNE)), 0x3C00);
    CK(lane0(_mm_cvt_roundss_sh(mk(0), fone, UP)), 0x3C01);
    /* double -> half at the overflow boundary: 65510 is between 65504
     * (0x7BFF) and the (infinite) next value. */
    __m128d big = _mm_set_sd(65510.0);
    CK(lane0(_mm_cvt_roundsd_sh(mk(0), big, RNE)), 0x7BFF);
    CK(lane0(_mm_cvt_roundsd_sh(mk(0), big, UP)), 0x7C00);
    CK(lane0(_mm_cvt_roundsd_sh(mk(0), big, DOWN)), 0x7BFF);
    __m128d nbig = _mm_set_sd(-65510.0);
    CK(lane0(_mm_cvt_roundsd_sh(mk(0), nbig, DOWN)), 0xFC00);
    CK(lane0(_mm_cvt_roundsd_sh(mk(0), nbig, UP)), 0xFBFF);
    /* int -> half with modes (exact for these). */
    CK(lane0(_mm_cvt_roundi32_sh(mk(0), 3, UP)), 0x4200);
    CK(lane0(_mm_cvt_roundi64_sh(mk(0), -3, DOWN)), 0xC200);
    /* half -> int with modes: 2.5 ties to even, -2.5 floors to -3. */
    CK(_mm_cvt_roundsh_i32(mk(0x4100), RNE), 2);
    CK(_mm_cvt_roundsh_i32(mk(0x4100), UP), 3);
    CK(_mm_cvt_roundsh_i32(mk(0x4100), DOWN), 2);
    CK(_mm_cvt_roundsh_i32(mk(0x4100), ZERO), 2);
    CK(_mm_cvt_roundsh_i32(mk(0xC100), RNE), -2);
    CK(_mm_cvt_roundsh_i32(mk(0xC100), DOWN), -3);
    CK(_mm_cvt_roundsh_i32(mk(0xC100), UP), -2);
    CK(_mm_cvt_roundsh_i64(mk(0x4300), RNE), 4);   /* 3.5 -> 4 */
    /* SAE-only forms forward to the plain ops. */
    CK(lane0(_mm_min_round_sh(mk(0x3E00), mk(0x4000), _MM_FROUND_NO_EXC)), 0x3E00);
    CK(lane0(_mm_max_round_sh(mk(0x3E00), mk(0x4000), _MM_FROUND_NO_EXC)), 0x4000);
    CK(_mm_cvtt_roundsh_i32(mk(0x4180), _MM_FROUND_NO_EXC), 2);   /* 2.75 trunc */
    CK(_mm_cvtt_roundsh_i64(mk(0xC180), _MM_FROUND_NO_EXC), -2);
    __m128 sf = _mm_cvt_roundsh_ss(_mm_setzero_ps(), mk(0x3E00), _MM_FROUND_NO_EXC);
    float fv[4]; memcpy(fv, &sf, 16);
    if (fv[0] != 1.5f) { printf("FAIL cvt_roundsh_ss: %f\n", (double)fv[0]); fails++; }
    __m128d sd = _mm_cvt_roundsh_sd(_mm_setzero_pd(), mk(0x3E00), _MM_FROUND_NO_EXC);
    double dv[2]; memcpy(dv, &sd, 16);
    if (dv[0] != 1.5) { printf("FAIL cvt_roundsh_sd: %f\n", dv[0]); fails++; }

    printf(fails ? "float16_round_fallback: %d FAILURES\n" : "float16_round_fallback: all ok\n", fails);
    return fails != 0;
}
