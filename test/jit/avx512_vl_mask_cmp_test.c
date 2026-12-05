/* test/jit/avx512_vl_mask_cmp_test.c - AVX-512VL masked compares + blends.
 * Compares produce an opmask (vpcmpd/vpcmpq/vpcmpud/vpcmpuq xmm/ymm into a
 * k register, kmov'd out); blends use vpblendmd/vpblendmq {k1}. Every mask
 * and blend result is checked against a scalar model; output diffed vs gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512vl")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

static int32_t a32[8], b32[8];
static int64_t a64[4], b64[4];

static void fill(void) {
    for (int i = 0; i < 8; i++) { a32[i] = i * 17 - 60; b32[i] = (i & 1) ? (i * 17 - 60) : (i * 5 - 90); }
    for (int i = 0; i < 4; i++) { a64[i] = (int64_t)i * 1234567891LL - 2e9; b64[i] = (i & 1) ? a64[i] : -(int64_t)i * 77777; }
}

/* expected mask for signed/unsigned eq/lt/gt over n lanes */
#define MODEL(bits, T, N) \
    static __mmask8 m_##bits(T *a, T *b, int n, int pred) { \
        __mmask8 k = 0; \
        for (int i = 0; i < n; i++) { \
            int t = (pred == 0) ? (a[i] == b[i]) : (pred == 1) ? (a[i] < b[i]) : (a[i] > b[i]); \
            if (t) k |= (1 << i); (void)0; } \
        return k; }
MODEL(s32, int32_t, 8) MODEL(s64, int64_t, 4) MODEL(u32, uint32_t, 8) MODEL(u64, uint64_t, 4)

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vl")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    fill();
    __m128i A4 = _mm_loadu_si128((const __m128i *)a32), B4 = _mm_loadu_si128((const __m128i *)b32);
    __m256i A8 = _mm256_loadu_si256((const __m256i *)a32), B8 = _mm256_loadu_si256((const __m256i *)b32);
    __m128i A2 = _mm_loadu_si128((const __m128i *)a64), B2 = _mm_loadu_si128((const __m128i *)b64);
    __m256i AQ = _mm256_loadu_si256((const __m256i *)a64), BQ = _mm256_loadu_si256((const __m256i *)b64);

    for (int p = 0; p < 3; p++) {
        __mmask8 e;
        e = (p == 0) ? _mm_cmpeq_epi32_mask(A4, B4) : (p == 1) ? _mm_cmplt_epi32_mask(A4, B4) : _mm_cmpgt_epi32_mask(A4, B4);
        CHECK(e == m_s32(a32, b32, 4, p), "mm cmp epi32");
        e = (p == 0) ? _mm256_cmpeq_epi32_mask(A8, B8) : (p == 1) ? _mm256_cmplt_epi32_mask(A8, B8) : _mm256_cmpgt_epi32_mask(A8, B8);
        CHECK(e == m_s32(a32, b32, 8, p), "mm256 cmp epi32");
        e = (p == 0) ? _mm_cmpeq_epi64_mask(A2, B2) : (p == 1) ? _mm_cmplt_epi64_mask(A2, B2) : _mm_cmpgt_epi64_mask(A2, B2);
        CHECK(e == m_s64(a64, b64, 2, p), "mm cmp epi64");
        e = (p == 0) ? _mm256_cmpeq_epi64_mask(AQ, BQ) : (p == 1) ? _mm256_cmplt_epi64_mask(AQ, BQ) : _mm256_cmpgt_epi64_mask(AQ, BQ);
        CHECK(e == m_s64(a64, b64, 4, p), "mm256 cmp epi64");
        e = (p == 0) ? _mm_cmpeq_epu32_mask(A4, B4) : (p == 1) ? _mm_cmplt_epu32_mask(A4, B4) : _mm_cmpgt_epu32_mask(A4, B4);
        CHECK(e == m_u32((uint32_t *)a32, (uint32_t *)b32, 4, p), "mm cmp epu32");
        e = (p == 0) ? _mm256_cmpeq_epu32_mask(A8, B8) : (p == 1) ? _mm256_cmplt_epu32_mask(A8, B8) : _mm256_cmpgt_epu32_mask(A8, B8);
        CHECK(e == m_u32((uint32_t *)a32, (uint32_t *)b32, 8, p), "mm256 cmp epu32");
        e = (p == 0) ? _mm_cmpeq_epu64_mask(A2, B2) : (p == 1) ? _mm_cmplt_epu64_mask(A2, B2) : _mm_cmpgt_epu64_mask(A2, B2);
        CHECK(e == m_u64((uint64_t *)a64, (uint64_t *)b64, 2, p), "mm cmp epu64");
        e = (p == 0) ? _mm256_cmpeq_epu64_mask(AQ, BQ) : (p == 1) ? _mm256_cmplt_epu64_mask(AQ, BQ) : _mm256_cmpgt_epu64_mask(AQ, BQ);
        CHECK(e == m_u64((uint64_t *)a64, (uint64_t *)b64, 4, p), "mm256 cmp epu64");
    }

    /* masked compare forms AND with the incoming mask */
    __mmask8 K = 0xA5;
    CHECK(_mm_mask_cmplt_epi32_mask(K, A4, B4) == (m_s32(a32, b32, 4, 1) & K), "mm mask cmplt epi32");
    CHECK(_mm256_mask_cmpgt_epu64_mask(K, AQ, BQ) == (m_u64((uint64_t *)a64, (uint64_t *)b64, 4, 2) & K), "mm256 mask cmpgt epu64");
    CHECK(_mm256_mask_cmpeq_epi64_mask(K, AQ, BQ) == (m_s64(a64, b64, 4, 0) & K), "mm256 mask cmpeq epi64");

    /* blends: k bit set -> b lane, else a lane */
    int32_t o32[8]; int64_t o64[4];
    _mm_storeu_si128((__m128i *)o32, _mm_mask_blend_epi32(K, A4, B4));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == ((K >> i) & 1 ? b32[i] : a32[i]), "mm blend epi32");
    _mm256_storeu_si256((__m256i *)o32, _mm256_mask_blend_epi32(K, A8, B8));
    for (int i = 0; i < 8; i++) CHECK(o32[i] == ((K >> i) & 1 ? b32[i] : a32[i]), "mm256 blend epi32");
    _mm_storeu_si128((__m128i *)o64, _mm_mask_blend_epi64(K, A2, B2));
    for (int i = 0; i < 2; i++) CHECK(o64[i] == ((K >> i) & 1 ? b64[i] : a64[i]), "mm blend epi64");
    _mm256_storeu_si256((__m256i *)o64, _mm256_mask_blend_epi64(K, AQ, BQ));
    for (int i = 0; i < 4; i++) CHECK(o64[i] == ((K >> i) & 1 ? b64[i] : a64[i]), "mm256 blend epi64");

    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
