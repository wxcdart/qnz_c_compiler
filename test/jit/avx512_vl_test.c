/* test/jit/avx512_vl_test.c - AVX-512VL 128-bit & 256-bit Vector Length Extensions (Sprint 286) */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

#ifndef __ZEROCC__
#define _mm_add_bcast_ps(a, p) _mm_add_ps((a), _mm_set1_ps(*(p)))
#define _mm_sub_bcast_ps(a, p) _mm_sub_ps((a), _mm_set1_ps(*(p)))
#define _mm_mul_bcast_ps(a, p) _mm_mul_ps((a), _mm_set1_ps(*(p)))
#define _mm_div_bcast_ps(a, p) _mm_div_ps((a), _mm_set1_ps(*(p)))
#define _mm_add_bcast_pd(a, p) _mm_add_pd((a), _mm_set1_pd(*(p)))
#define _mm_sub_bcast_pd(a, p) _mm_sub_pd((a), _mm_set1_pd(*(p)))
#define _mm_mul_bcast_pd(a, p) _mm_mul_pd((a), _mm_set1_pd(*(p)))
#define _mm_div_bcast_pd(a, p) _mm_div_pd((a), _mm_set1_pd(*(p)))

#define _mm256_add_bcast_ps(a, p) _mm256_add_ps((a), _mm256_set1_ps(*(p)))
#define _mm256_sub_bcast_ps(a, p) _mm256_sub_ps((a), _mm256_set1_ps(*(p)))
#define _mm256_mul_bcast_ps(a, p) _mm256_mul_ps((a), _mm256_set1_ps(*(p)))
#define _mm256_div_bcast_ps(a, p) _mm256_div_ps((a), _mm256_set1_ps(*(p)))
#define _mm256_add_bcast_pd(a, p) _mm256_add_pd((a), _mm256_set1_pd(*(p)))
#define _mm256_sub_bcast_pd(a, p) _mm256_sub_pd((a), _mm256_set1_pd(*(p)))
#define _mm256_mul_bcast_pd(a, p) _mm256_mul_pd((a), _mm256_set1_pd(*(p)))
#define _mm256_div_bcast_pd(a, p) _mm256_div_pd((a), _mm256_set1_pd(*(p)))
#endif

static float diff_f(float a, float b) {
    float d = a - b;
    return d < 0 ? -d : d;
}

static double diff_d(double a, double b) {
    double d = a - b;
    return d < 0 ? -d : d;
}

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl")))
#endif
static int test_vl128(void) {
    float fa[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    float fb[4] = {10.0f, 20.0f, 30.0f, 40.0f};
    float fsrc[4] = {99.0f, 99.0f, 99.0f, 99.0f};
    float fres[4];

    __m128 a128 = _mm_loadu_ps(fa);
    __m128 b128 = _mm_loadu_ps(fb);
    __m128 src128 = _mm_loadu_ps(fsrc);

    /* 1. 128-bit masked add ps (mask = 0b0101 = 5) */
    __mmask8 k = 0x05;
    __m128 r = _mm_mask_add_ps(src128, k, a128, b128);
    _mm_storeu_ps(fres, r);
    if (diff_f(fres[0], 11.0f) > 0.001f || diff_f(fres[1], 99.0f) > 0.001f ||
        diff_f(fres[2], 33.0f) > 0.001f || diff_f(fres[3], 99.0f) > 0.001f) {
        printf("FAIL: _mm_mask_add_ps\n");
        return 1;
    }

    /* 2. 128-bit maskz sub ps (mask = 0b0011 = 3) */
    k = 0x03;
    r = _mm_maskz_sub_ps(k, b128, a128);
    _mm_storeu_ps(fres, r);
    if (diff_f(fres[0], 9.0f) > 0.001f || diff_f(fres[1], 18.0f) > 0.001f ||
        diff_f(fres[2], 0.0f) > 0.001f || diff_f(fres[3], 0.0f) > 0.001f) {
        printf("FAIL: _mm_maskz_sub_ps\n");
        return 2;
    }

    /* 3. 128-bit mask mul ps */
    k = 0x0A;
    r = _mm_mask_mul_ps(src128, k, a128, b128);
    _mm_storeu_ps(fres, r);
    if (diff_f(fres[0], 99.0f) > 0.001f || diff_f(fres[1], 40.0f) > 0.001f ||
        diff_f(fres[2], 99.0f) > 0.001f || diff_f(fres[3], 160.0f) > 0.001f) {
        printf("FAIL: _mm_mask_mul_ps\n");
        return 3;
    }

    /* 4. 128-bit broadcast add ps */
    float bcast_val = 5.0f;
    r = _mm_add_bcast_ps(a128, &bcast_val);
    _mm_storeu_ps(fres, r);
    for (int i = 0; i < 4; i++) {
        if (diff_f(fres[i], fa[i] + 5.0f) > 0.001f) {
            printf("FAIL: _mm_add_bcast_ps[%d]\n", i);
            return 4;
        }
    }

    /* 5. 128-bit masked double arith */
    double da[2] = {100.0, 200.0};
    double db[2] = {10.0, 4.0};
    double dsrc[2] = {999.0, 999.0};
    double dres[2];
    __m128d a128d = _mm_loadu_pd(da);
    __m128d b128d = _mm_loadu_pd(db);
    __m128d src128d = _mm_loadu_pd(dsrc);

    k = 0x02;
    __m128d rd = _mm_mask_div_pd(src128d, k, a128d, b128d);
    _mm_storeu_pd(dres, rd);
    if (diff_d(dres[0], 999.0) > 0.001 || diff_d(dres[1], 50.0) > 0.001) {
        printf("FAIL: _mm_mask_div_pd\n");
        return 5;
    }

    double bcast_d = 2.5;
    rd = _mm_add_bcast_pd(a128d, &bcast_d);
    _mm_storeu_pd(dres, rd);
    if (diff_d(dres[0], 102.5) > 0.001 || diff_d(dres[1], 202.5) > 0.001) {
        printf("FAIL: _mm_add_bcast_pd\n");
        return 6;
    }

    return 0;
}

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl")))
#endif
static int test_vl256(void) {
    float fa[8] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};
    float fb[8] = {10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f};
    float fsrc[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float fres[8];

    __m256 a256 = _mm256_loadu_ps(fa);
    __m256 b256 = _mm256_loadu_ps(fb);
    __m256 src256 = _mm256_loadu_ps(fsrc);

    /* 1. 256-bit masked add ps (mask = 0b10101010 = 0xAA) */
    __mmask8 k = 0xAA;
    __m256 r = _mm256_mask_add_ps(src256, k, a256, b256);
    _mm256_storeu_ps(fres, r);
    for (int i = 0; i < 8; i++) {
        float exp = (i % 2 == 1) ? (fa[i] + fb[i]) : 0.0f;
        if (diff_f(fres[i], exp) > 0.001f) {
            printf("FAIL: _mm256_mask_add_ps[%d] got %f exp %f\n", i, fres[i], exp);
            return 11;
        }
    }

    /* 2. 256-bit maskz mul ps */
    k = 0x0F;
    r = _mm256_maskz_mul_ps(k, a256, b256);
    _mm256_storeu_ps(fres, r);
    for (int i = 0; i < 8; i++) {
        float exp = (i < 4) ? (fa[i] * fb[i]) : 0.0f;
        if (diff_f(fres[i], exp) > 0.001f) {
            printf("FAIL: _mm256_maskz_mul_ps[%d]\n", i);
            return 12;
        }
    }

    /* 3. 256-bit broadcast add ps */
    float bcast_val = 100.0f;
    r = _mm256_add_bcast_ps(a256, &bcast_val);
    _mm256_storeu_ps(fres, r);
    for (int i = 0; i < 8; i++) {
        if (diff_f(fres[i], fa[i] + 100.0f) > 0.001f) {
            printf("FAIL: _mm256_add_bcast_ps[%d]\n", i);
            return 13;
        }
    }

    /* 4. 256-bit broadcast add pd */
    double da[4] = {10.0, 20.0, 30.0, 40.0};
    double dres[4];
    __m256d a256d = _mm256_loadu_pd(da);
    double bcast_d = 7.0;
    __m256d rd = _mm256_add_bcast_pd(a256d, &bcast_d);
    _mm256_storeu_pd(dres, rd);
    for (int i = 0; i < 4; i++) {
        if (diff_d(dres[i], da[i] + 7.0) > 0.001) {
            printf("FAIL: _mm256_add_bcast_pd[%d]\n", i);
            return 14;
        }
    }

    return 0;
}

int main(void) {
#ifndef __ZEROCC__
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512vl")) {
        printf("PASS (avx512f/vl not supported by host CPU)\n");
        return 0;
    }
#endif
    if (test_vl128() != 0) return 1;
    if (test_vl256() != 0) return 2;
    printf("PASS: AVX-512VL tests\n");
    return 0;
}
