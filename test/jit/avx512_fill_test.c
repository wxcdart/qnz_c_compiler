/* test/jit/avx512_fill_test.c - AVX-512 integer intrinsics added in Sprint 341:
 * min/max (epi8/16, epu8/16), abs, blend (epi8/16), and/or/xor/andnot
 * (epi32/64), lzcnt, permutexvar and permutex2var (epi32/64), each with its
 * mask/maskz/mask2 forms. Every result is dumped; the gate diffs the output
 * against gcc. The mask/maskz relation to the plain form is also checked. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512cd,avx512vl")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
static void dump(const char *n, __m512i v) { uint64_t b[8]; _mm512_storeu_si512(b, v); printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %llx", (unsigned long long)b[i]); printf("\n"); }
static uint64_t rs = 88172645463325252ULL;
static uint64_t nx(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static __m512i rv(void) { uint64_t b[8]; for (int i = 0; i < 8; i++) { b[i] = nx(); if (nx() % 5 == 0) b[i] = (nx() % 3) ? 0 : ~0ULL; } __m512i v; memcpy(&v, b, 64); return v; }
/* merge-mask / zero-mask check on lane width w (bits): got vs plain with mask k */
static void chk(const char *n, __m512i got, __m512i plain, __m512i src, uint64_t k, int w, int zero) {
    uint8_t g[64], p[64], s[64]; _mm512_storeu_si512(g, got); _mm512_storeu_si512(p, plain); _mm512_storeu_si512(s, src);
    int bw = w / 8, lanes = 64 / bw, bad = 0;
    for (int l = 0; l < lanes; l++) {
        const uint8_t *want = ((k >> l) & 1) ? p : (zero ? NULL : s);
        for (int b = 0; b < bw; b++) { uint8_t e = want ? want[l * bw + b] : 0; if (g[l * bw + b] != e) bad++; }
    }
    if (bad) { printf("FAIL: %s\n", n); fails++; }
}
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512cd") || !__builtin_cpu_supports("avx512vl")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    __m512i a = rv(), b = rv(), c = rv(), s = rv();
    uint64_t kk[4] = { nx() & 0xFFFFFFFFFFFFFFFFULL, nx() & 0xFFFFFFFFULL, nx() & 0xFFFFULL, nx() & 0xFFULL };

    dump("_mm512_min_epi8", _mm512_min_epi8(a, b));
    { __m512i r = _mm512_mask_min_epi8(s, (__mmask64)kk[0], a, b); dump("_mm512_mask_min_epi8", r); chk("_mm512_mask_min_epi8", r, _mm512_min_epi8(a, b), s, kk[0], 8, 0); }
    { __m512i r = _mm512_maskz_min_epi8((__mmask64)kk[0], a, b); dump("_mm512_maskz_min_epi8", r); }
    chk("_mm512_maskz_min_epi8", _mm512_maskz_min_epi8((__mmask64)kk[0], a, b), _mm512_min_epi8(a, b), s, kk[0], 8, 1);
    dump("_mm512_max_epi8", _mm512_max_epi8(a, b));
    { __m512i r = _mm512_mask_max_epi8(s, (__mmask64)kk[0], a, b); dump("_mm512_mask_max_epi8", r); chk("_mm512_mask_max_epi8", r, _mm512_max_epi8(a, b), s, kk[0], 8, 0); }
    { __m512i r = _mm512_maskz_max_epi8((__mmask64)kk[0], a, b); dump("_mm512_maskz_max_epi8", r); }
    chk("_mm512_maskz_max_epi8", _mm512_maskz_max_epi8((__mmask64)kk[0], a, b), _mm512_max_epi8(a, b), s, kk[0], 8, 1);
    dump("_mm512_min_epu8", _mm512_min_epu8(a, b));
    { __m512i r = _mm512_mask_min_epu8(s, (__mmask64)kk[0], a, b); dump("_mm512_mask_min_epu8", r); chk("_mm512_mask_min_epu8", r, _mm512_min_epu8(a, b), s, kk[0], 8, 0); }
    { __m512i r = _mm512_maskz_min_epu8((__mmask64)kk[0], a, b); dump("_mm512_maskz_min_epu8", r); }
    chk("_mm512_maskz_min_epu8", _mm512_maskz_min_epu8((__mmask64)kk[0], a, b), _mm512_min_epu8(a, b), s, kk[0], 8, 1);
    dump("_mm512_max_epu8", _mm512_max_epu8(a, b));
    { __m512i r = _mm512_mask_max_epu8(s, (__mmask64)kk[0], a, b); dump("_mm512_mask_max_epu8", r); chk("_mm512_mask_max_epu8", r, _mm512_max_epu8(a, b), s, kk[0], 8, 0); }
    { __m512i r = _mm512_maskz_max_epu8((__mmask64)kk[0], a, b); dump("_mm512_maskz_max_epu8", r); }
    chk("_mm512_maskz_max_epu8", _mm512_maskz_max_epu8((__mmask64)kk[0], a, b), _mm512_max_epu8(a, b), s, kk[0], 8, 1);
    dump("_mm512_abs_epi8", _mm512_abs_epi8(a));
    { __m512i r = _mm512_mask_abs_epi8(s, (__mmask64)kk[0], a); dump("_mm512_mask_abs_epi8", r); chk("_mm512_mask_abs_epi8", r, _mm512_abs_epi8(a), s, kk[0], 8, 0); }
    { __m512i r = _mm512_maskz_abs_epi8((__mmask64)kk[0], a); dump("_mm512_maskz_abs_epi8", r); }
    chk("_mm512_maskz_abs_epi8", _mm512_maskz_abs_epi8((__mmask64)kk[0], a), _mm512_abs_epi8(a), s, kk[0], 8, 1);
    { __m512i r = _mm512_mask_blend_epi8((__mmask64)kk[0], a, b); dump("_mm512_mask_blend_epi8", r); }
    dump("_mm512_min_epi16", _mm512_min_epi16(a, b));
    { __m512i r = _mm512_mask_min_epi16(s, (__mmask32)kk[1], a, b); dump("_mm512_mask_min_epi16", r); chk("_mm512_mask_min_epi16", r, _mm512_min_epi16(a, b), s, kk[1], 16, 0); }
    { __m512i r = _mm512_maskz_min_epi16((__mmask32)kk[1], a, b); dump("_mm512_maskz_min_epi16", r); }
    chk("_mm512_maskz_min_epi16", _mm512_maskz_min_epi16((__mmask32)kk[1], a, b), _mm512_min_epi16(a, b), s, kk[1], 16, 1);
    dump("_mm512_max_epi16", _mm512_max_epi16(a, b));
    { __m512i r = _mm512_mask_max_epi16(s, (__mmask32)kk[1], a, b); dump("_mm512_mask_max_epi16", r); chk("_mm512_mask_max_epi16", r, _mm512_max_epi16(a, b), s, kk[1], 16, 0); }
    { __m512i r = _mm512_maskz_max_epi16((__mmask32)kk[1], a, b); dump("_mm512_maskz_max_epi16", r); }
    chk("_mm512_maskz_max_epi16", _mm512_maskz_max_epi16((__mmask32)kk[1], a, b), _mm512_max_epi16(a, b), s, kk[1], 16, 1);
    dump("_mm512_min_epu16", _mm512_min_epu16(a, b));
    { __m512i r = _mm512_mask_min_epu16(s, (__mmask32)kk[1], a, b); dump("_mm512_mask_min_epu16", r); chk("_mm512_mask_min_epu16", r, _mm512_min_epu16(a, b), s, kk[1], 16, 0); }
    { __m512i r = _mm512_maskz_min_epu16((__mmask32)kk[1], a, b); dump("_mm512_maskz_min_epu16", r); }
    chk("_mm512_maskz_min_epu16", _mm512_maskz_min_epu16((__mmask32)kk[1], a, b), _mm512_min_epu16(a, b), s, kk[1], 16, 1);
    dump("_mm512_max_epu16", _mm512_max_epu16(a, b));
    { __m512i r = _mm512_mask_max_epu16(s, (__mmask32)kk[1], a, b); dump("_mm512_mask_max_epu16", r); chk("_mm512_mask_max_epu16", r, _mm512_max_epu16(a, b), s, kk[1], 16, 0); }
    { __m512i r = _mm512_maskz_max_epu16((__mmask32)kk[1], a, b); dump("_mm512_maskz_max_epu16", r); }
    chk("_mm512_maskz_max_epu16", _mm512_maskz_max_epu16((__mmask32)kk[1], a, b), _mm512_max_epu16(a, b), s, kk[1], 16, 1);
    dump("_mm512_abs_epi16", _mm512_abs_epi16(a));
    { __m512i r = _mm512_mask_abs_epi16(s, (__mmask32)kk[1], a); dump("_mm512_mask_abs_epi16", r); chk("_mm512_mask_abs_epi16", r, _mm512_abs_epi16(a), s, kk[1], 16, 0); }
    { __m512i r = _mm512_maskz_abs_epi16((__mmask32)kk[1], a); dump("_mm512_maskz_abs_epi16", r); }
    chk("_mm512_maskz_abs_epi16", _mm512_maskz_abs_epi16((__mmask32)kk[1], a), _mm512_abs_epi16(a), s, kk[1], 16, 1);
    { __m512i r = _mm512_mask_blend_epi16((__mmask32)kk[1], a, b); dump("_mm512_mask_blend_epi16", r); }
    dump("_mm512_and_epi32", _mm512_and_epi32(a, b));
    { __m512i r = _mm512_mask_and_epi32(s, (__mmask16)kk[2], a, b); dump("_mm512_mask_and_epi32", r); chk("_mm512_mask_and_epi32", r, _mm512_and_epi32(a, b), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_and_epi32((__mmask16)kk[2], a, b); dump("_mm512_maskz_and_epi32", r); }
    chk("_mm512_maskz_and_epi32", _mm512_maskz_and_epi32((__mmask16)kk[2], a, b), _mm512_and_epi32(a, b), s, kk[2], 32, 1);
    dump("_mm512_or_epi32", _mm512_or_epi32(a, b));
    { __m512i r = _mm512_mask_or_epi32(s, (__mmask16)kk[2], a, b); dump("_mm512_mask_or_epi32", r); chk("_mm512_mask_or_epi32", r, _mm512_or_epi32(a, b), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_or_epi32((__mmask16)kk[2], a, b); dump("_mm512_maskz_or_epi32", r); }
    chk("_mm512_maskz_or_epi32", _mm512_maskz_or_epi32((__mmask16)kk[2], a, b), _mm512_or_epi32(a, b), s, kk[2], 32, 1);
    dump("_mm512_xor_epi32", _mm512_xor_epi32(a, b));
    { __m512i r = _mm512_mask_xor_epi32(s, (__mmask16)kk[2], a, b); dump("_mm512_mask_xor_epi32", r); chk("_mm512_mask_xor_epi32", r, _mm512_xor_epi32(a, b), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_xor_epi32((__mmask16)kk[2], a, b); dump("_mm512_maskz_xor_epi32", r); }
    chk("_mm512_maskz_xor_epi32", _mm512_maskz_xor_epi32((__mmask16)kk[2], a, b), _mm512_xor_epi32(a, b), s, kk[2], 32, 1);
    dump("_mm512_andnot_epi32", _mm512_andnot_epi32(a, b));
    { __m512i r = _mm512_mask_andnot_epi32(s, (__mmask16)kk[2], a, b); dump("_mm512_mask_andnot_epi32", r); chk("_mm512_mask_andnot_epi32", r, _mm512_andnot_epi32(a, b), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_andnot_epi32((__mmask16)kk[2], a, b); dump("_mm512_maskz_andnot_epi32", r); }
    chk("_mm512_maskz_andnot_epi32", _mm512_maskz_andnot_epi32((__mmask16)kk[2], a, b), _mm512_andnot_epi32(a, b), s, kk[2], 32, 1);
    dump("_mm512_lzcnt_epi32", _mm512_lzcnt_epi32(a));
    { __m512i r = _mm512_mask_lzcnt_epi32(s, (__mmask16)kk[2], a); dump("_mm512_mask_lzcnt_epi32", r); chk("_mm512_mask_lzcnt_epi32", r, _mm512_lzcnt_epi32(a), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_lzcnt_epi32((__mmask16)kk[2], a); dump("_mm512_maskz_lzcnt_epi32", r); }
    chk("_mm512_maskz_lzcnt_epi32", _mm512_maskz_lzcnt_epi32((__mmask16)kk[2], a), _mm512_lzcnt_epi32(a), s, kk[2], 32, 1);
    { __m512i r = _mm512_mask_permutexvar_epi32(s, (__mmask16)kk[2], b, a); dump("_mm512_mask_permutexvar_epi32", r); chk("_mm512_mask_permutexvar_epi32", r, _mm512_permutexvar_epi32(b, a), s, kk[2], 32, 0); }
    { __m512i r = _mm512_maskz_permutexvar_epi32((__mmask16)kk[2], a, b); dump("_mm512_maskz_permutexvar_epi32", r); }
    dump("_mm512_permutex2var_epi32", _mm512_permutex2var_epi32(a, b, c));
    { __m512i r = _mm512_mask_permutex2var_epi32(a, (__mmask16)kk[2], b, c); dump("_mm512_mask_permutex2var_epi32", r); }
    { __m512i r = _mm512_mask2_permutex2var_epi32(a, b, (__mmask16)kk[2], c); dump("_mm512_mask2_permutex2var_epi32", r); }
    { __m512i r = _mm512_maskz_permutex2var_epi32((__mmask16)kk[2], a, b, c); dump("_mm512_maskz_permutex2var_epi32", r); }
    dump("_mm512_and_epi64", _mm512_and_epi64(a, b));
    { __m512i r = _mm512_mask_and_epi64(s, (__mmask8)kk[3], a, b); dump("_mm512_mask_and_epi64", r); chk("_mm512_mask_and_epi64", r, _mm512_and_epi64(a, b), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_and_epi64((__mmask8)kk[3], a, b); dump("_mm512_maskz_and_epi64", r); }
    chk("_mm512_maskz_and_epi64", _mm512_maskz_and_epi64((__mmask8)kk[3], a, b), _mm512_and_epi64(a, b), s, kk[3], 64, 1);
    dump("_mm512_or_epi64", _mm512_or_epi64(a, b));
    { __m512i r = _mm512_mask_or_epi64(s, (__mmask8)kk[3], a, b); dump("_mm512_mask_or_epi64", r); chk("_mm512_mask_or_epi64", r, _mm512_or_epi64(a, b), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_or_epi64((__mmask8)kk[3], a, b); dump("_mm512_maskz_or_epi64", r); }
    chk("_mm512_maskz_or_epi64", _mm512_maskz_or_epi64((__mmask8)kk[3], a, b), _mm512_or_epi64(a, b), s, kk[3], 64, 1);
    dump("_mm512_xor_epi64", _mm512_xor_epi64(a, b));
    { __m512i r = _mm512_mask_xor_epi64(s, (__mmask8)kk[3], a, b); dump("_mm512_mask_xor_epi64", r); chk("_mm512_mask_xor_epi64", r, _mm512_xor_epi64(a, b), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_xor_epi64((__mmask8)kk[3], a, b); dump("_mm512_maskz_xor_epi64", r); }
    chk("_mm512_maskz_xor_epi64", _mm512_maskz_xor_epi64((__mmask8)kk[3], a, b), _mm512_xor_epi64(a, b), s, kk[3], 64, 1);
    dump("_mm512_andnot_epi64", _mm512_andnot_epi64(a, b));
    { __m512i r = _mm512_mask_andnot_epi64(s, (__mmask8)kk[3], a, b); dump("_mm512_mask_andnot_epi64", r); chk("_mm512_mask_andnot_epi64", r, _mm512_andnot_epi64(a, b), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_andnot_epi64((__mmask8)kk[3], a, b); dump("_mm512_maskz_andnot_epi64", r); }
    chk("_mm512_maskz_andnot_epi64", _mm512_maskz_andnot_epi64((__mmask8)kk[3], a, b), _mm512_andnot_epi64(a, b), s, kk[3], 64, 1);
    dump("_mm512_lzcnt_epi64", _mm512_lzcnt_epi64(a));
    { __m512i r = _mm512_mask_lzcnt_epi64(s, (__mmask8)kk[3], a); dump("_mm512_mask_lzcnt_epi64", r); chk("_mm512_mask_lzcnt_epi64", r, _mm512_lzcnt_epi64(a), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_lzcnt_epi64((__mmask8)kk[3], a); dump("_mm512_maskz_lzcnt_epi64", r); }
    chk("_mm512_maskz_lzcnt_epi64", _mm512_maskz_lzcnt_epi64((__mmask8)kk[3], a), _mm512_lzcnt_epi64(a), s, kk[3], 64, 1);
    dump("_mm512_permutexvar_epi64", _mm512_permutexvar_epi64(b, a));
    { __m512i r = _mm512_mask_permutexvar_epi64(s, (__mmask8)kk[3], b, a); dump("_mm512_mask_permutexvar_epi64", r); chk("_mm512_mask_permutexvar_epi64", r, _mm512_permutexvar_epi64(b, a), s, kk[3], 64, 0); }
    { __m512i r = _mm512_maskz_permutexvar_epi64((__mmask8)kk[3], a, b); dump("_mm512_maskz_permutexvar_epi64", r); }
    chk("_mm512_maskz_permutexvar_epi64", _mm512_maskz_permutexvar_epi64((__mmask8)kk[3], a, b), _mm512_permutexvar_epi64(a, b), s, kk[3], 64, 1);
    dump("_mm512_permutex2var_epi64", _mm512_permutex2var_epi64(a, b, c));
    { __m512i r = _mm512_mask_permutex2var_epi64(a, (__mmask8)kk[3], b, c); dump("_mm512_mask_permutex2var_epi64", r); }
    { __m512i r = _mm512_mask2_permutex2var_epi64(a, b, (__mmask8)kk[3], c); dump("_mm512_mask2_permutex2var_epi64", r); }
    { __m512i r = _mm512_maskz_permutex2var_epi64((__mmask8)kk[3], a, b, c); dump("_mm512_maskz_permutex2var_epi64", r); }
    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
