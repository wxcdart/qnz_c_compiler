/* test/jit/avx512_bwmask_test.c - opmask width for byte/word masked forms.
 * Masked epi8 (64 lanes) and epi16/fp16 (32 lanes) ops need kmovq/kmovd to
 * load the opmask into k1; a 16-bit kmovw silently dropped mask bits 16+,
 * leaving high lanes unmasked. Also covers the VBMI masked forms converted
 * from C blends to real masked instructions (vpermb/vpmultishiftqb and the
 * mask2/maskz vpermi2b forms). Every lane checked against a scalar model;
 * output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512vl,avx512vbmi,avx512vbmi2,avx512fp16")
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
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512vbmi") || !__builtin_cpu_supports("avx512vbmi2")) {
        printf("AVX-512BW/VBMI not supported by host CPU (skipped)\n");
        return 0;
    }
    int has_fp16 = !!__builtin_cpu_supports("avx512fp16");
#else
    int has_fp16 = 1;
#endif
    uint8_t a[64], b[64], s[64], o[64], w[64], idx[64];
    uint16_t a16[32], b16[32], s16[32], o16[32], w16[32];
    for (int i = 0; i < 64; i++) { a[i] = (uint8_t)(i * 37 + 11); b[i] = (uint8_t)(i * 17 + 90); s[i] = (uint8_t)(255 - i * 3); idx[i] = (uint8_t)(i * 29 + 5); }
    for (int i = 0; i < 32; i++) { a16[i] = (uint16_t)(i * 2371 + 1001); b16[i] = (uint16_t)(i * 911 + 7); s16[i] = (uint16_t)(65535 - i * 777); }
    __m512i A = _mm512_loadu_si512(a), B = _mm512_loadu_si512(b), S = _mm512_loadu_si512(s), IDX = _mm512_loadu_si512(idx);
    __m512i A16 = _mm512_loadu_si512(a16), B16 = _mm512_loadu_si512(b16), S16 = _mm512_loadu_si512(s16);
    /* Mask bits spread across all four 16-lane groups, esp. above lane 15. */
    __mmask64 K = 0xA5C3F00F5A3C0FF1ULL;
    __mmask32 K32 = 0xA5C3F00Fu;

    /* masked add_epi8 */
    _mm512_storeu_si512(o, _mm512_mask_add_epi8(S, K, A, B));
    for (int i = 0; i < 64; i++) w[i] = ((K >> i) & 1) ? (uint8_t)(a[i] + b[i]) : s[i];
    CHECK(memcmp(o, w, 64) == 0, "mask add_epi8");
    /* maskz sub_epi8 */
    _mm512_storeu_si512(o, _mm512_maskz_sub_epi8(K, A, B));
    for (int i = 0; i < 64; i++) w[i] = ((K >> i) & 1) ? (uint8_t)(a[i] - b[i]) : 0;
    CHECK(memcmp(o, w, 64) == 0, "maskz sub_epi8");
    /* mask mullw (epi16) */
    _mm512_storeu_si512(o16, _mm512_mask_mullo_epi16(S16, K32, A16, B16));
    for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? (uint16_t)(a16[i] * b16[i]) : s16[i];
    CHECK(memcmp(o16, w16, 64) == 0, "mask mullo_epi16");
    /* maskz add_epi16 */
    _mm512_storeu_si512(o16, _mm512_maskz_add_epi16(K32, A16, B16));
    for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? (uint16_t)(a16[i] + b16[i]) : 0;
    CHECK(memcmp(o16, w16, 64) == 0, "maskz add_epi16");

    /* fp16 masked add: 1.0h + 1.0h = 2.0h in masked lanes, src/zero elsewhere.
     * Guarded separately: hosts without AVX512-FP16 still run the byte/word
     * and VBMI sections above and below. */
    if (has_fp16) {
        uint16_t o_h[32], one_h[32], src_h[32];
        for (int i = 0; i < 32; i++) { one_h[i] = 0x3C00; src_h[i] = 0x4200; } /* 1.0h, 3.0h */
        __m512h one = _mm512_loadu_ph(one_h), src = _mm512_loadu_ph(src_h);
        _mm512_storeu_ph(o_h, _mm512_mask_add_ph(src, K32, one, one));
        for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? 0x4000 : 0x4200;
        CHECK(memcmp(o_h, w16, 64) == 0, "mask add_ph");
        _mm512_storeu_ph(o_h, _mm512_maskz_add_ph(K32, one, one));
        for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? 0x4000 : 0;
        CHECK(memcmp(o_h, w16, 64) == 0, "maskz add_ph");
    } else {
        printf("AVX512-FP16 not supported by host CPU (fp16 section skipped)\n");
    }

    /* VBMI: mask/maskz permutexvar_epi8 (real vpermb {k} after the C blend) */
    for (int i = 0; i < 64; i++) w[i] = a[idx[i] & 63];
    _mm512_storeu_si512(o, _mm512_mask_permutexvar_epi8(S, K, IDX, A));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : s[i])) bad++; CHECK(!bad, "mask permutexvar_epi8"); }
    _mm512_storeu_si512(o, _mm512_maskz_permutexvar_epi8(K, IDX, A));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : 0)) bad++; CHECK(!bad, "maskz permutexvar_epi8"); }

    /* VBMI: mask/maskz multishift (real vpmultishiftqb {k}) */
    {
        uint8_t m[64];
        for (int i = 0; i < 64; i++) {
            unsigned n = a[i] & 63;
            unsigned long long v = ((unsigned long long *)b)[i >> 3];
            m[i] = (uint8_t)((v >> n) | (v << ((64 - n) & 63)));
        }
        _mm512_storeu_si512(o, _mm512_mask_multishift_epi64_epi8(S, K, A, B));
        { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? m[i] : s[i])) bad++; CHECK(!bad, "mask multishift"); }
        _mm512_storeu_si512(o, _mm512_maskz_multishift_epi64_epi8(K, A, B));
        { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? m[i] : 0)) bad++; CHECK(!bad, "maskz multishift"); }
    }

    /* VBMI: mask2/maskz permutex2var_epi8 (real vpermi2b {k}) */
    for (int i = 0; i < 64; i++) w[i] = (idx[i] & 64) ? b[idx[i] & 63] : a[idx[i] & 63];
    _mm512_storeu_si512(o, _mm512_mask2_permutex2var_epi8(A, IDX, K, B));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : idx[i])) bad++; CHECK(!bad, "mask2 permutex2var"); }
    _mm512_storeu_si512(o, _mm512_maskz_permutex2var_epi8(K, A, IDX, B));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : 0)) bad++; CHECK(!bad, "maskz permutex2var"); }

    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
