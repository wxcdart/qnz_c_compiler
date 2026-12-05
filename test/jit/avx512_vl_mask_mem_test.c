/* test/jit/avx512_vl_mask_mem_test.c - AVX-512VL masked loads/stores.
 * vmovups/upd and vmovdqu32/64 with {k1}/{k1}{z} at 128/256 bits. Results
 * checked against a scalar model; output diffed vs gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512vl")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vl")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    int32_t s32[8], m32[8], o32[8], z32[8];
    int64_t s64[4], m64[4], o64[4];
    float sf[8], of[8];
    double sd[4], od[4];
    for (int i = 0; i < 8; i++) { s32[i] = i * 31 - 100; m32[i] = 1000 + i; z32[i] = 7000 + i; sf[i] = i * 0.5f - 2.0f; }
    for (int i = 0; i < 4; i++) { s64[i] = (int64_t)i * 987654321 - 5e9; m64[i] = 2222 + i; sd[i] = i * 0.25 - 1.0; }
    __mmask8 K = 0xB7; /* 1011 0111 */

    /* epi32 */
    _mm_storeu_si128((__m128i *)o32, _mm_mask_loadu_epi32(_mm_loadu_si128((const __m128i *)m32), K, s32));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == ((K >> i) & 1 ? s32[i] : m32[i]), "mm mask_loadu_epi32");
    _mm256_storeu_si256((__m256i *)o32, _mm256_mask_loadu_epi32(_mm256_loadu_si256((const __m256i *)m32), K, s32));
    for (int i = 0; i < 8; i++) CHECK(o32[i] == ((K >> i) & 1 ? s32[i] : m32[i]), "mm256 mask_loadu_epi32");
    memset(o32, 0xCC, sizeof(o32));
    _mm256_storeu_si256((__m256i *)o32, _mm256_maskz_loadu_epi32(K, s32));
    for (int i = 0; i < 8; i++) CHECK(o32[i] == ((K >> i) & 1 ? s32[i] : 0), "mm256 maskz_loadu_epi32");
    memcpy(o32, z32, sizeof(o32));
    _mm_mask_storeu_epi32(o32, K, _mm_loadu_si128((const __m128i *)s32));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == ((K >> i) & 1 ? s32[i] : z32[i]), "mm mask_storeu_epi32");
    memcpy(o32, z32, sizeof(o32));
    _mm256_mask_storeu_epi32(o32, K, _mm256_loadu_si256((const __m256i *)s32));
    for (int i = 0; i < 8; i++) CHECK(o32[i] == ((K >> i) & 1 ? s32[i] : z32[i]), "mm256 mask_storeu_epi32");

    /* epi64 */
    _mm_storeu_si128((__m128i *)o64, _mm_mask_loadu_epi64(_mm_loadu_si128((const __m128i *)m64), K, s64));
    for (int i = 0; i < 2; i++) CHECK(o64[i] == ((K >> i) & 1 ? s64[i] : m64[i]), "mm mask_loadu_epi64");
    _mm256_storeu_si256((__m256i *)o64, _mm256_mask_loadu_epi64(_mm256_loadu_si256((const __m256i *)m64), K, s64));
    for (int i = 0; i < 4; i++) CHECK(o64[i] == ((K >> i) & 1 ? s64[i] : m64[i]), "mm256 mask_loadu_epi64");
    _mm256_storeu_si256((__m256i *)o64, _mm256_maskz_loadu_epi64(K, s64));
    for (int i = 0; i < 4; i++) CHECK(o64[i] == ((K >> i) & 1 ? s64[i] : 0), "mm256 maskz_loadu_epi64");
    memcpy(o64, m64, sizeof(o64));
    _mm256_mask_storeu_epi64(o64, K, _mm256_loadu_si256((const __m256i *)s64));
    for (int i = 0; i < 4; i++) CHECK(o64[i] == ((K >> i) & 1 ? s64[i] : m64[i]), "mm256 mask_storeu_epi64");

    /* ps / pd (bit-exact copies) */
    _mm256_storeu_ps(of, _mm256_mask_loadu_ps(_mm256_loadu_ps(sf), K, sf));
    for (int i = 0; i < 8; i++) CHECK(of[i] == sf[i], "mm256 mask_loadu_ps");
    _mm256_storeu_ps(of, _mm256_maskz_loadu_ps(K, sf));
    for (int i = 0; i < 8; i++) CHECK(of[i] == ((K >> i) & 1 ? sf[i] : 0.0f), "mm256 maskz_loadu_ps");
    memcpy(of, z32, sizeof(of));
    _mm_mask_storeu_ps(of, K, _mm_loadu_ps(sf));
    for (int i = 0; i < 4; i++) CHECK(of[i] == ((K >> i) & 1 ? sf[i] : ((float *)z32)[i]), "mm mask_storeu_ps");
    _mm256_storeu_pd(od, _mm256_mask_loadu_pd(_mm256_loadu_pd(sd), K, sd));
    for (int i = 0; i < 4; i++) CHECK(od[i] == sd[i], "mm256 mask_loadu_pd");
    _mm256_storeu_pd(od, _mm256_maskz_loadu_pd(K, sd));
    for (int i = 0; i < 4; i++) CHECK(od[i] == ((K >> i) & 1 ? sd[i] : 0.0), "mm256 maskz_loadu_pd");
    memcpy(od, m64, sizeof(od));
    _mm256_mask_storeu_pd(od, K, _mm256_loadu_pd(sd));
    for (int i = 0; i < 4; i++) CHECK(od[i] == ((K >> i) & 1 ? sd[i] : ((double *)m64)[i]), "mm256 mask_storeu_pd");

    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
