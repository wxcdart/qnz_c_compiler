/* test/jit/avx512_vl_mask_bw_test.c - AVX-512BW+VL masked byte/word integer
 * ops: add/sub, mullo (epi16), min/max (signed/unsigned) and abs for
 * epi8/epi16 at 128 and 256 bits, mask + maskz forms. */
#include <stdio.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;

static void chk8(const char *name, const int8_t *got, const int8_t *want, int n) {
    for (int i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            printf("FAIL %s lane %d: got %d want %d\n", name, i, got[i], want[i]);
            fails++;
        }
    }
}

static void chk16(const char *name, const int16_t *got, const int16_t *want, int n) {
    for (int i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            printf("FAIL %s lane %d: got %d want %d\n", name, i, got[i], want[i]);
            fails++;
        }
    }
}

static int8_t a8[32], b8[32], s8[32];
static int16_t a16[16], b16[16], s16[16];

static void init(void) {
    for (int i = 0; i < 32; i++) {
        a8[i] = (int8_t)(i * 37 - 200);
        b8[i] = (int8_t)(90 - i * 11);
        s8[i] = (int8_t)(i + 60);
    }
    for (int i = 0; i < 16; i++) {
        a16[i] = (int16_t)(i * 5000 - 31000);
        b16[i] = (int16_t)(12345 - i * 2345);
        s16[i] = (int16_t)(i * 3 + 100);
    }
}

#define M(i) (((m >> (i)) & 1) ? 1 : 0)

static int8_t add8(int8_t x, int8_t y) { return (int8_t)((uint8_t)x + (uint8_t)y); }
static int8_t sub8(int8_t x, int8_t y) { return (int8_t)((uint8_t)x - (uint8_t)y); }
static int16_t add16(int16_t x, int16_t y) { return (int16_t)((uint16_t)x + (uint16_t)y); }
static int16_t sub16(int16_t x, int16_t y) { return (int16_t)((uint16_t)x - (uint16_t)y); }
static int16_t mul16(int16_t x, int16_t y) { return (int16_t)((uint16_t)x * (uint16_t)y); }
static int8_t abs8(int8_t x) { return (int8_t)(x < 0 ? 0u - (uint8_t)x : (uint8_t)x); }
static int16_t abs16(int16_t x) { return (int16_t)(x < 0 ? 0u - (uint16_t)x : (uint16_t)x); }

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl,avx512bw")))
#endif
static void test128(void) {
    __m128i va = _mm_loadu_si128((const __m128i *)a8);
    __m128i vb = _mm_loadu_si128((const __m128i *)b8);
    __m128i vs = _mm_loadu_si128((const __m128i *)s8);
    __m128i wa = _mm_loadu_si128((const __m128i *)a16);
    __m128i wb = _mm_loadu_si128((const __m128i *)b16);
    __m128i ws = _mm_loadu_si128((const __m128i *)s16);
    int8_t o8[16], w8[16];
    int16_t o16[8], w16[8];
    unsigned m;

    m = 0xA5A5;
    _mm_storeu_si128((__m128i *)o8, _mm_mask_add_epi8(vs, (__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? add8(a8[i], b8[i]) : s8[i];
    chk8("mm_mask_add_epi8", o8, w8, 16);

    _mm_storeu_si128((__m128i *)o8, _mm_maskz_sub_epi8((__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? sub8(a8[i], b8[i]) : 0;
    chk8("mm_maskz_sub_epi8", o8, w8, 16);

    m = 0x5A3C;
    _mm_storeu_si128((__m128i *)o8, _mm_mask_min_epi8(vs, (__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? (a8[i] < b8[i] ? a8[i] : b8[i]) : s8[i];
    chk8("mm_mask_min_epi8", o8, w8, 16);

    _mm_storeu_si128((__m128i *)o8, _mm_maskz_max_epi8((__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? (a8[i] > b8[i] ? a8[i] : b8[i]) : 0;
    chk8("mm_maskz_max_epi8", o8, w8, 16);

    m = 0xFF0F;
    _mm_storeu_si128((__m128i *)o8, _mm_mask_min_epu8(vs, (__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? (int8_t)((uint8_t)a8[i] < (uint8_t)b8[i] ? (uint8_t)a8[i] : (uint8_t)b8[i]) : s8[i];
    chk8("mm_mask_min_epu8", o8, w8, 16);

    _mm_storeu_si128((__m128i *)o8, _mm_maskz_max_epu8((__mmask16)m, va, vb));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? (int8_t)((uint8_t)a8[i] > (uint8_t)b8[i] ? (uint8_t)a8[i] : (uint8_t)b8[i]) : 0;
    chk8("mm_maskz_max_epu8", o8, w8, 16);

    m = 0x0FF0;
    _mm_storeu_si128((__m128i *)o8, _mm_mask_abs_epi8(vs, (__mmask16)m, va));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? abs8(a8[i]) : s8[i];
    chk8("mm_mask_abs_epi8", o8, w8, 16);

    _mm_storeu_si128((__m128i *)o8, _mm_maskz_abs_epi8((__mmask16)m, va));
    for (int i = 0; i < 16; i++) w8[i] = M(i) ? abs8(a8[i]) : 0;
    chk8("mm_maskz_abs_epi8", o8, w8, 16);

    m = 0x5A;
    _mm_storeu_si128((__m128i *)o16, _mm_mask_add_epi16(ws, (__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? add16(a16[i], b16[i]) : s16[i];
    chk16("mm_mask_add_epi16", o16, w16, 8);

    _mm_storeu_si128((__m128i *)o16, _mm_maskz_sub_epi16((__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? sub16(a16[i], b16[i]) : 0;
    chk16("mm_maskz_sub_epi16", o16, w16, 8);

    m = 0x3C;
    _mm_storeu_si128((__m128i *)o16, _mm_mask_mullo_epi16(ws, (__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? mul16(a16[i], b16[i]) : s16[i];
    chk16("mm_mask_mullo_epi16", o16, w16, 8);

    _mm_storeu_si128((__m128i *)o16, _mm_maskz_mullo_epi16((__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? mul16(a16[i], b16[i]) : 0;
    chk16("mm_maskz_mullo_epi16", o16, w16, 8);

    m = 0xC3;
    _mm_storeu_si128((__m128i *)o16, _mm_mask_min_epi16(ws, (__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? (a16[i] < b16[i] ? a16[i] : b16[i]) : s16[i];
    chk16("mm_mask_min_epi16", o16, w16, 8);

    _mm_storeu_si128((__m128i *)o16, _mm_maskz_max_epi16((__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? (a16[i] > b16[i] ? a16[i] : b16[i]) : 0;
    chk16("mm_maskz_max_epi16", o16, w16, 8);

    m = 0x99;
    _mm_storeu_si128((__m128i *)o16, _mm_mask_min_epu16(ws, (__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? (int16_t)((uint16_t)a16[i] < (uint16_t)b16[i] ? (uint16_t)a16[i] : (uint16_t)b16[i]) : s16[i];
    chk16("mm_mask_min_epu16", o16, w16, 8);

    _mm_storeu_si128((__m128i *)o16, _mm_maskz_max_epu16((__mmask8)m, wa, wb));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? (int16_t)((uint16_t)a16[i] > (uint16_t)b16[i] ? (uint16_t)a16[i] : (uint16_t)b16[i]) : 0;
    chk16("mm_maskz_max_epu16", o16, w16, 8);

    m = 0x66;
    _mm_storeu_si128((__m128i *)o16, _mm_mask_abs_epi16(ws, (__mmask8)m, wa));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? abs16(a16[i]) : s16[i];
    chk16("mm_mask_abs_epi16", o16, w16, 8);

    _mm_storeu_si128((__m128i *)o16, _mm_maskz_abs_epi16((__mmask8)m, wa));
    for (int i = 0; i < 8; i++) w16[i] = M(i) ? abs16(a16[i]) : 0;
    chk16("mm_maskz_abs_epi16", o16, w16, 8);
}

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512vl,avx512bw")))
#endif
static void test256(void) {
    __m256i va = _mm256_loadu_si256((const __m256i *)a8);
    __m256i vb = _mm256_loadu_si256((const __m256i *)b8);
    __m256i vs = _mm256_loadu_si256((const __m256i *)s8);
    __m256i wa = _mm256_loadu_si256((const __m256i *)a16);
    __m256i wb = _mm256_loadu_si256((const __m256i *)b16);
    __m256i ws = _mm256_loadu_si256((const __m256i *)s16);
    int8_t o8[32], w8[32];
    int16_t o16[16], w16[16];
    unsigned long long m;

    m = 0xA5A5F00FULL;
    _mm256_storeu_si256((__m256i *)o8, _mm256_mask_add_epi8(vs, (__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? add8(a8[i], b8[i]) : s8[i];
    chk8("mm256_mask_add_epi8", o8, w8, 32);

    _mm256_storeu_si256((__m256i *)o8, _mm256_maskz_sub_epi8((__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? sub8(a8[i], b8[i]) : 0;
    chk8("mm256_maskz_sub_epi8", o8, w8, 32);

    m = 0x0FF05A3CULL;
    _mm256_storeu_si256((__m256i *)o8, _mm256_mask_min_epi8(vs, (__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? (a8[i] < b8[i] ? a8[i] : b8[i]) : s8[i];
    chk8("mm256_mask_min_epi8", o8, w8, 32);

    _mm256_storeu_si256((__m256i *)o8, _mm256_maskz_max_epi8((__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? (a8[i] > b8[i] ? a8[i] : b8[i]) : 0;
    chk8("mm256_maskz_max_epi8", o8, w8, 32);

    m = 0xFFFF0000ULL;
    _mm256_storeu_si256((__m256i *)o8, _mm256_mask_min_epu8(vs, (__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? (int8_t)((uint8_t)a8[i] < (uint8_t)b8[i] ? (uint8_t)a8[i] : (uint8_t)b8[i]) : s8[i];
    chk8("mm256_mask_min_epu8", o8, w8, 32);

    _mm256_storeu_si256((__m256i *)o8, _mm256_maskz_max_epu8((__mmask32)m, va, vb));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? (int8_t)((uint8_t)a8[i] > (uint8_t)b8[i] ? (uint8_t)a8[i] : (uint8_t)b8[i]) : 0;
    chk8("mm256_maskz_max_epu8", o8, w8, 32);

    m = 0x00FF0FF0ULL;
    _mm256_storeu_si256((__m256i *)o8, _mm256_mask_abs_epi8(vs, (__mmask32)m, va));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? abs8(a8[i]) : s8[i];
    chk8("mm256_mask_abs_epi8", o8, w8, 32);

    _mm256_storeu_si256((__m256i *)o8, _mm256_maskz_abs_epi8((__mmask32)m, va));
    for (int i = 0; i < 32; i++) w8[i] = M(i) ? abs8(a8[i]) : 0;
    chk8("mm256_maskz_abs_epi8", o8, w8, 32);

    m = 0xA5A5;
    _mm256_storeu_si256((__m256i *)o16, _mm256_mask_add_epi16(ws, (__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? add16(a16[i], b16[i]) : s16[i];
    chk16("mm256_mask_add_epi16", o16, w16, 16);

    _mm256_storeu_si256((__m256i *)o16, _mm256_maskz_sub_epi16((__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? sub16(a16[i], b16[i]) : 0;
    chk16("mm256_maskz_sub_epi16", o16, w16, 16);

    m = 0x3CC3;
    _mm256_storeu_si256((__m256i *)o16, _mm256_mask_mullo_epi16(ws, (__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? mul16(a16[i], b16[i]) : s16[i];
    chk16("mm256_mask_mullo_epi16", o16, w16, 16);

    _mm256_storeu_si256((__m256i *)o16, _mm256_maskz_mullo_epi16((__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? mul16(a16[i], b16[i]) : 0;
    chk16("mm256_maskz_mullo_epi16", o16, w16, 16);

    m = 0xC35A;
    _mm256_storeu_si256((__m256i *)o16, _mm256_mask_min_epi16(ws, (__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? (a16[i] < b16[i] ? a16[i] : b16[i]) : s16[i];
    chk16("mm256_mask_min_epi16", o16, w16, 16);

    _mm256_storeu_si256((__m256i *)o16, _mm256_maskz_max_epi16((__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? (a16[i] > b16[i] ? a16[i] : b16[i]) : 0;
    chk16("mm256_maskz_max_epi16", o16, w16, 16);

    m = 0x9966;
    _mm256_storeu_si256((__m256i *)o16, _mm256_mask_min_epu16(ws, (__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? (int16_t)((uint16_t)a16[i] < (uint16_t)b16[i] ? (uint16_t)a16[i] : (uint16_t)b16[i]) : s16[i];
    chk16("mm256_mask_min_epu16", o16, w16, 16);

    _mm256_storeu_si256((__m256i *)o16, _mm256_maskz_max_epu16((__mmask16)m, wa, wb));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? (int16_t)((uint16_t)a16[i] > (uint16_t)b16[i] ? (uint16_t)a16[i] : (uint16_t)b16[i]) : 0;
    chk16("mm256_maskz_max_epu16", o16, w16, 16);

    m = 0x6699;
    _mm256_storeu_si256((__m256i *)o16, _mm256_mask_abs_epi16(ws, (__mmask16)m, wa));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? abs16(a16[i]) : s16[i];
    chk16("mm256_mask_abs_epi16", o16, w16, 16);

    _mm256_storeu_si256((__m256i *)o16, _mm256_maskz_abs_epi16((__mmask16)m, wa));
    for (int i = 0; i < 16; i++) w16[i] = M(i) ? abs16(a16[i]) : 0;
    chk16("mm256_maskz_abs_epi16", o16, w16, 16);
}

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vl")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    init();
    test128();
    test256();
    if (fails) { printf("FAILURES: %d\n", fails); return 1; }
    printf("avx512 vl mask bw ok\n");
    return 0;
}
