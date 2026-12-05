/* test/jit/avx512_vl_mask_int_test.c - AVX-512VL masked integer ops:
 * arith (add/sub/mullo), logic (and/or/xor/andnot), min/max (signed/unsigned)
 * and abs for epi32/epi64 at 128 and 256 bits, mask + maskz forms. */
#include <stdio.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;

static void chk32(const char *name, const int32_t *got, const int32_t *want, int n) {
    for (int i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            printf("FAIL %s lane %d: got %d want %d\n", name, i, got[i], want[i]);
            fails++;
        }
    }
}

static void chk64(const char *name, const int64_t *got, const int64_t *want, int n) {
    for (int i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            printf("FAIL %s lane %d: got %lld want %lld\n", name, i,
                   (long long)got[i], (long long)want[i]);
            fails++;
        }
    }
}

static int32_t a32[8] = {1, -2, 3, -4, 5, -6, 7, -8};
static int32_t b32[8] = {10, 20, -30, 40, -50, 60, -70, 80};
static int32_t s32[8] = {100, 101, 102, 103, 104, 105, 106, 107};
static int64_t a64[4] = {1000000007LL, -2000000009LL, 3000000011LL, -4000000013LL};
static int64_t b64[4] = {7, -8, 9, -10};
static int64_t s64[4] = {1000, 1001, 1002, 1003};

#define M32(i) (((m >> (i)) & 1) ? 1 : 0)

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl,avx512dq")))
#endif
static void test128(void) {
    __m128i va = _mm_loadu_si128((const __m128i *)a32);
    __m128i vb = _mm_loadu_si128((const __m128i *)b32);
    __m128i vs = _mm_loadu_si128((const __m128i *)s32);
    int32_t o[4], w[4];
    int m = 0x5; /* lanes 0, 2 */

    _mm_storeu_si128((__m128i *)o, _mm_mask_add_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? a32[i] + b32[i] : s32[i];
    chk32("mm_mask_add_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_maskz_sub_epi32(m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? a32[i] - b32[i] : 0;
    chk32("mm_maskz_sub_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_mullo_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (int32_t)((uint32_t)a32[i] * (uint32_t)b32[i]) : s32[i];
    chk32("mm_mask_mullo_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_and_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] & b32[i]) : s32[i];
    chk32("mm_mask_and_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_maskz_or_epi32(m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] | b32[i]) : 0;
    chk32("mm_maskz_or_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_xor_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] ^ b32[i]) : s32[i];
    chk32("mm_mask_xor_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_andnot_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (~a32[i] & b32[i]) : s32[i];
    chk32("mm_mask_andnot_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_min_epi32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] < b32[i] ? a32[i] : b32[i]) : s32[i];
    chk32("mm_mask_min_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_maskz_max_epi32(m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] > b32[i] ? a32[i] : b32[i]) : 0;
    chk32("mm_maskz_max_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_min_epu32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (int32_t)((uint32_t)a32[i] < (uint32_t)b32[i] ? (uint32_t)a32[i] : (uint32_t)b32[i]) : s32[i];
    chk32("mm_mask_min_epu32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_max_epu32(vs, m, va, vb));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (int32_t)((uint32_t)a32[i] > (uint32_t)b32[i] ? (uint32_t)a32[i] : (uint32_t)b32[i]) : s32[i];
    chk32("mm_mask_max_epu32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_mask_abs_epi32(vs, m, va));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] < 0 ? -a32[i] : a32[i]) : s32[i];
    chk32("mm_mask_abs_epi32", o, w, 4);

    _mm_storeu_si128((__m128i *)o, _mm_maskz_abs_epi32(m, va));
    for (int i = 0; i < 4; i++) w[i] = M32(i) ? (a32[i] < 0 ? -a32[i] : a32[i]) : 0;
    chk32("mm_maskz_abs_epi32", o, w, 4);

    /* epi64 at 128 */
    __m128i qa = _mm_loadu_si128((const __m128i *)a64);
    __m128i qb = _mm_loadu_si128((const __m128i *)b64);
    __m128i qs = _mm_loadu_si128((const __m128i *)s64);
    int64_t oq[2], wq[2];
    int m2 = 0x1; /* lane 0 */

    _mm_storeu_si128((__m128i *)oq, _mm_mask_add_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 2; i++) wq[i] = ((m2 >> i) & 1) ? a64[i] + b64[i] : s64[i];
    chk64("mm_mask_add_epi64", oq, wq, 2);

    _mm_storeu_si128((__m128i *)oq, _mm_maskz_mullo_epi64(m2, qa, qb));
    for (int i = 0; i < 2; i++) wq[i] = ((m2 >> i) & 1) ? (int64_t)((uint64_t)a64[i] * (uint64_t)b64[i]) : 0;
    chk64("mm_maskz_mullo_epi64", oq, wq, 2);

    _mm_storeu_si128((__m128i *)oq, _mm_mask_max_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 2; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] > b64[i] ? a64[i] : b64[i]) : s64[i];
    chk64("mm_mask_max_epi64", oq, wq, 2);

    _mm_storeu_si128((__m128i *)oq, _mm_mask_min_epu64(qs, m2, qa, qb));
    for (int i = 0; i < 2; i++) wq[i] = ((m2 >> i) & 1) ? (int64_t)((uint64_t)a64[i] < (uint64_t)b64[i] ? (uint64_t)a64[i] : (uint64_t)b64[i]) : s64[i];
    chk64("mm_mask_min_epu64", oq, wq, 2);

    _mm_storeu_si128((__m128i *)oq, _mm_maskz_abs_epi64(m2, qa));
    for (int i = 0; i < 2; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] < 0 ? -a64[i] : a64[i]) : 0;
    chk64("mm_maskz_abs_epi64", oq, wq, 2);
}

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl,avx512dq")))
#endif
static void test256(void) {
    __m256i va = _mm256_loadu_si256((const __m256i *)a32);
    __m256i vb = _mm256_loadu_si256((const __m256i *)b32);
    __m256i vs = _mm256_loadu_si256((const __m256i *)s32);
    int32_t o[8], w[8];
    int m = 0xA5; /* lanes 0, 2, 5, 7 */

    _mm256_storeu_si256((__m256i *)o, _mm256_mask_add_epi32(vs, m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? a32[i] + b32[i] : s32[i];
    chk32("mm256_mask_add_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_maskz_sub_epi32(m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? a32[i] - b32[i] : 0;
    chk32("mm256_maskz_sub_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_mask_mullo_epi32(vs, m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (int32_t)((uint32_t)a32[i] * (uint32_t)b32[i]) : s32[i];
    chk32("mm256_mask_mullo_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_mask_andnot_epi32(vs, m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (~a32[i] & b32[i]) : s32[i];
    chk32("mm256_mask_andnot_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_maskz_xor_epi32(m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (a32[i] ^ b32[i]) : 0;
    chk32("mm256_maskz_xor_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_mask_min_epi32(vs, m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (a32[i] < b32[i] ? a32[i] : b32[i]) : s32[i];
    chk32("mm256_mask_min_epi32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_mask_max_epu32(vs, m, va, vb));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (int32_t)((uint32_t)a32[i] > (uint32_t)b32[i] ? (uint32_t)a32[i] : (uint32_t)b32[i]) : s32[i];
    chk32("mm256_mask_max_epu32", o, w, 8);

    _mm256_storeu_si256((__m256i *)o, _mm256_maskz_abs_epi32(m, va));
    for (int i = 0; i < 8; i++) w[i] = M32(i) ? (a32[i] < 0 ? -a32[i] : a32[i]) : 0;
    chk32("mm256_maskz_abs_epi32", o, w, 8);

    /* epi64 at 256 */
    __m256i qa = _mm256_loadu_si256((const __m256i *)a64);
    __m256i qb = _mm256_loadu_si256((const __m256i *)b64);
    __m256i qs = _mm256_loadu_si256((const __m256i *)s64);
    int64_t oq[4], wq[4];
    int m2 = 0x9; /* lanes 0, 3 */

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_sub_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? a64[i] - b64[i] : s64[i];
    chk64("mm256_mask_sub_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_maskz_add_epi64(m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? a64[i] + b64[i] : 0;
    chk64("mm256_maskz_add_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_mullo_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (int64_t)((uint64_t)a64[i] * (uint64_t)b64[i]) : s64[i];
    chk64("mm256_mask_mullo_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_and_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] & b64[i]) : s64[i];
    chk64("mm256_mask_and_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_maskz_or_epi64(m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] | b64[i]) : 0;
    chk64("mm256_maskz_or_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_min_epi64(qs, m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] < b64[i] ? a64[i] : b64[i]) : s64[i];
    chk64("mm256_mask_min_epi64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_max_epu64(qs, m2, qa, qb));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (int64_t)((uint64_t)a64[i] > (uint64_t)b64[i] ? (uint64_t)a64[i] : (uint64_t)b64[i]) : s64[i];
    chk64("mm256_mask_max_epu64", oq, wq, 4);

    _mm256_storeu_si256((__m256i *)oq, _mm256_mask_abs_epi64(qs, m2, qa));
    for (int i = 0; i < 4; i++) wq[i] = ((m2 >> i) & 1) ? (a64[i] < 0 ? -a64[i] : a64[i]) : s64[i];
    chk64("mm256_mask_abs_epi64", oq, wq, 4);
}

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vl")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    test128();
    test256();
    if (fails == 0) printf("PASS avx512_vl_mask_int_test\n");
    return fails ? 1 : 0;
}
