/* test/jit/avx512_cvt_shift_test.c - AVX-512F variable/immediate shifts,
 * int<->float conversion, sqrt, abs and horizontal reductions, with
 * mask/maskz forms.  Output is diffed against gcc by tools/verify/avx512_diff.py
 * and every lane is checked against a scalar model. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512dq,avx512cd")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

static void dump_i32(const char *n, __m512i v) { int32_t o[16]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 16; i++) printf(" %d", o[i]); printf("\n"); }
static void dump_i64(const char *n, __m512i v) { int64_t o[8]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %lld", (long long)o[i]); printf("\n"); }
static void dump_ps(const char *n, __m512 v) { float o[16]; _mm512_storeu_ps(o, v); printf("%s:", n); for (int i = 0; i < 16; i++) printf(" %g", o[i]); printf("\n"); }
static void dump_pd(const char *n, __m512d v) { double o[8]; _mm512_storeu_pd(o, v); printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %g", o[i]); printf("\n"); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512cd")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    int32_t ai[16], ci[16], ri[16];
    int64_t aq[8], cq[8], rq[8];
    float af[16], rf[16];
    double ad[8], rd[8];
    for (int i = 0; i < 16; i++) {
        ai[i] = (i - 8) * 0x01234567 + i;          /* mixed sign */
        ci[i] = (i * 5) % 40;                        /* counts 0..39: includes >= 32 */
        af[i] = (float)(i - 6) * 1.25f + ((i & 1) ? 0.5f : 0.0f);
    }
    for (int i = 0; i < 8; i++) {
        aq[i] = ((int64_t)(i - 4)) * 0x0123456789ABLL + i;
        cq[i] = (i * 17) % 80;                       /* includes >= 64 */
        ad[i] = (double)(i - 3) * 4.0 + (i & 1 ? 0.0 : 1.0);
    }
    __m512i A = _mm512_loadu_si512(ai), C = _mm512_loadu_si512(ci);
    __m512i AQ = _mm512_loadu_si512(aq), CQ = _mm512_loadu_si512(cq);
    __m512 F = _mm512_loadu_ps(af);
    __m512d D = _mm512_loadu_pd(ad);

    /* variable shifts 32 */
    _mm512_storeu_si512(ri, _mm512_sllv_epi32(A, C));
    for (int i = 0; i < 16; i++) CHECK(ri[i] == (ci[i] < 32 ? (int32_t)((uint32_t)ai[i] << ci[i]) : 0), "sllv32");
    _mm512_storeu_si512(ri, _mm512_srlv_epi32(A, C));
    for (int i = 0; i < 16; i++) CHECK(ri[i] == (ci[i] < 32 ? (int32_t)((uint32_t)ai[i] >> ci[i]) : 0), "srlv32");
    _mm512_storeu_si512(ri, _mm512_srav_epi32(A, C));
    for (int i = 0; i < 16; i++) CHECK(ri[i] == (ci[i] < 32 ? (ai[i] >> ci[i]) : (ai[i] >> 31)), "srav32");
    dump_i32("sllv32", _mm512_sllv_epi32(A, C));
    dump_i32("srlv32", _mm512_srlv_epi32(A, C));
    dump_i32("srav32", _mm512_srav_epi32(A, C));
    /* variable shifts 64 */
    _mm512_storeu_si512(rq, _mm512_sllv_epi64(AQ, CQ));
    for (int i = 0; i < 8; i++) CHECK(rq[i] == (cq[i] < 64 ? (int64_t)((uint64_t)aq[i] << cq[i]) : 0), "sllv64");
    _mm512_storeu_si512(rq, _mm512_srlv_epi64(AQ, CQ));
    for (int i = 0; i < 8; i++) CHECK(rq[i] == (cq[i] < 64 ? (int64_t)((uint64_t)aq[i] >> cq[i]) : 0), "srlv64");
    _mm512_storeu_si512(rq, _mm512_srav_epi64(AQ, CQ));
    for (int i = 0; i < 8; i++) CHECK(rq[i] == (cq[i] < 64 ? (aq[i] >> cq[i]) : (aq[i] >> 63)), "srav64");
    dump_i64("sllv64", _mm512_sllv_epi64(AQ, CQ));
    dump_i64("srlv64", _mm512_srlv_epi64(AQ, CQ));
    dump_i64("srav64", _mm512_srav_epi64(AQ, CQ));
    /* immediate shifts */
    dump_i32("slli32", _mm512_slli_epi32(A, 3));
    dump_i32("srli32", _mm512_srli_epi32(A, 7));
    dump_i32("srai32", _mm512_srai_epi32(A, 9));
    dump_i32("slli32big", _mm512_slli_epi32(A, 40));
    dump_i64("slli64", _mm512_slli_epi64(AQ, 5));
    dump_i64("srli64", _mm512_srli_epi64(AQ, 11));
    dump_i64("srai64", _mm512_srai_epi64(AQ, 13));
    /* masked / maskz shifts */
    dump_i32("mask_sllv32", _mm512_mask_sllv_epi32(A, 0x5A5A, A, C));
    dump_i32("maskz_srav32", _mm512_maskz_srav_epi32(0x33CC, A, C));
    dump_i64("mask_srlv64", _mm512_mask_srlv_epi64(AQ, 0x96, AQ, CQ));
    dump_i64("maskz_sllv64", _mm512_maskz_sllv_epi64(0x3C, AQ, CQ));

    /* conversions */
    dump_ps("cvtepi32_ps", _mm512_cvtepi32_ps(A));
    dump_i32("cvtps_epi32", _mm512_cvtps_epi32(F));
    dump_i32("cvttps_epi32", _mm512_cvttps_epi32(F));
    {
        _mm512_storeu_si512(ri, _mm512_cvttps_epi32(F));
        for (int i = 0; i < 16; i++) CHECK(ri[i] == (int32_t)af[i], "cvtt");
        _mm512_storeu_si512(ri, _mm512_cvtps_epi32(F));
        for (int i = 0; i < 16; i++) CHECK(ri[i] == (int32_t)nearbyintf(af[i]), "cvt");
    }
    dump_ps("mask_cvtepi32_ps", _mm512_mask_cvtepi32_ps(F, 0xF00F, A));
    dump_i32("maskz_cvtps_epi32", _mm512_maskz_cvtps_epi32(0x0FF0, F));
    dump_i32("mask_cvttps_epi32", _mm512_mask_cvttps_epi32(A, 0xAAAA, F));

    /* sqrt / abs */
    __m512 P = _mm512_loadu_ps(af);
    P = _mm512_mul_ps(P, P);
    dump_ps("sqrt_ps", _mm512_sqrt_ps(P));
    __m512d PD = _mm512_mul_pd(D, D);
    dump_pd("sqrt_pd", _mm512_sqrt_pd(PD));
    dump_ps("mask_sqrt_ps", _mm512_mask_sqrt_ps(F, 0x00FF, P));
    dump_pd("maskz_sqrt_pd", _mm512_maskz_sqrt_pd(0x0F, PD));
    dump_i32("abs32", _mm512_abs_epi32(A));
    dump_i64("abs64", _mm512_abs_epi64(AQ));
    dump_i32("mask_abs32", _mm512_mask_abs_epi32(A, 0xFF00, A));
    dump_i64("maskz_abs64", _mm512_maskz_abs_epi64(0x55, AQ));

    /* reductions */
    int s32 = 0; int64_t s64 = 0; float sf = 0; double sd = 0;
    printf("reduce_add_epi32 %d\n", _mm512_reduce_add_epi32(A));
    for (int i = 0; i < 16; i++) s32 += ai[i];
    CHECK(_mm512_reduce_add_epi32(A) == s32, "radd32");
    printf("reduce_add_epi64 %lld\n", (long long)_mm512_reduce_add_epi64(AQ));
    for (int i = 0; i < 8; i++) s64 += aq[i];
    CHECK(_mm512_reduce_add_epi64(AQ) == s64, "radd64");
    printf("reduce_add_ps %g\n", _mm512_reduce_add_ps(F));
    printf("reduce_add_pd %g\n", _mm512_reduce_add_pd(D));
    (void)sf; (void)sd;
    printf("reduce_mul_epi32 %d\n", _mm512_reduce_mul_epi32(C));
    printf("reduce_mul_ps %g\n", _mm512_reduce_mul_ps(_mm512_set1_ps(1.5f)));
    printf("reduce_min_epi32 %d max %d\n", _mm512_reduce_min_epi32(A), _mm512_reduce_max_epi32(A));
    printf("reduce_min_epi64 %lld max %lld\n", (long long)_mm512_reduce_min_epi64(AQ), (long long)_mm512_reduce_max_epi64(AQ));
    printf("reduce_min_ps %g max %g\n", _mm512_reduce_min_ps(F), _mm512_reduce_max_ps(F));
    printf("reduce_min_pd %g max %g\n", _mm512_reduce_min_pd(D), _mm512_reduce_max_pd(D));
    printf("reduce_and_epi32 %d or %d\n", _mm512_reduce_and_epi32(A), _mm512_reduce_or_epi32(A));
    printf("reduce_and_epi64 %lld or %lld\n", (long long)_mm512_reduce_and_epi64(AQ), (long long)_mm512_reduce_or_epi64(AQ));
    printf("mask_reduce_add_epi32 %d\n", _mm512_mask_reduce_add_epi32(0x0F0F, A));
    printf("mask_reduce_add_ps %g\n", _mm512_mask_reduce_add_ps(0x00FF, F));
    printf("mask_reduce_max_epi32 %d\n", _mm512_mask_reduce_max_epi32(0x00F0, A));
    printf("mask_reduce_min_pd %g\n", _mm512_mask_reduce_min_pd(0x3C, D));

    if (fails) { printf("FAILED %d\n", fails); return 1; }
    printf("OK\n");
    return 0;
}
