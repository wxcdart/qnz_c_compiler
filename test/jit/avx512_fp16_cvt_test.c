/* test/jit/avx512_fp16_cvt_test.c - AVX512-FP16 conversions: vcvtps2phx, vcvtph2psx,
 * vcvtw2ph, vcvtph2w, vcvttph2w (plain/mask/maskz). Every lane is checked against a
 * scalar model; output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512fp16")
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

static float h2f(uint16_t h) {
    uint32_t s = (uint32_t)(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 1023u, u;
    float f;
    if (e == 0) { float v = (float)m * 5.9604644775390625e-08f; return s ? -v : v; }
    u = s | ((e + 112u) << 23) | (m << 13);
    memcpy(&f, &u, 4);
    return f;
}
static uint16_t f2h(float f) {
    uint32_t u; memcpy(&u, &f, 4);
    uint32_t s = (u >> 16) & 0x8000u, m = u & 0x7fffffu; int e = (int)((u >> 23) & 255u);
    int he = e - 112;
    if (he >= 31) return (uint16_t)(s | 0x7c00u);
    if (he <= 0) {
        if (he < -10) return (uint16_t)s;
        m |= 0x800000u;
        int sh = 14 - he; uint32_t r = m >> sh, rem = m & ((1u << sh) - 1u), half = 1u << (sh - 1);
        if (rem > half || (rem == half && (r & 1))) r++;
        return (uint16_t)(s | r);
    }
    uint32_t r = ((uint32_t)he << 10) | (m >> 13), rem = m & 0x1fffu;
    if (rem > 0x1000u || (rem == 0x1000u && (r & 1))) r++;
    return (uint16_t)(s | r);
}
static int rne(float f) { int r = (int)f; float d = f - (float)r;
    if (d > 0.5f || (d == 0.5f && (r & 1))) r++; else if (d < -0.5f || (d == -0.5f && (r & 1))) r--; return r; }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    uint16_t ha[32]; int16_t wi[32]; float fa[16], fo[16]; uint16_t ho[32]; int16_t wo[32];
    for (int i = 0; i < 32; i++) {
        ha[i] = f2h((float)(i - 13) * 1.75f + ((i & 1) ? 0.5f : 0.25f));
        wi[i] = (int16_t)((i - 11) * 997);
    }
    ha[0] = f2h(2.5f); ha[1] = f2h(3.5f); ha[2] = f2h(-2.5f); ha[3] = f2h(-3.5f); ha[4] = f2h(0.5f); ha[5] = f2h(-0.5f);
    for (int i = 0; i < 16; i++) fa[i] = (float)(i - 5) * 3.3f + 0.1f;
    uint16_t hs[32]; for (int i = 0; i < 32; i++) hs[i] = f2h((float)i + 100.0f);
    __mmask32 K = 0xA5C3F00Fu; __mmask16 K16 = 0x6C35;

    __m512h A = _mm512_loadu_ph(ha);
    __m512i W = _mm512_loadu_si512(wi);
    __m512h S = _mm512_loadu_ph(hs);
    __m512 F = _mm512_loadu_ps(fa);

    /* ps -> ph (ymm result) */
    __m256h h16 = _mm512_cvtxps_ph(F);
    memcpy(ho, &h16, 32);
    for (int i = 0; i < 16; i++) CHECK(ho[i] == f2h(fa[i]), "cvtxps_ph");
    printf("cvtxps_ph:"); for (int i = 0; i < 16; i++) printf(" %04x", ho[i]); printf("\n");
    { __m256h mv; memcpy(&mv, hs, 32); /* unaligned load: *(__m256h *)hs promises 32-byte alignment a uint16_t[] stack array does not have (GPF on vmovdqa) */
      __m256h m = _mm512_mask_cvtxps_ph(mv, K16, F); uint16_t t[16]; memcpy(t, &m, 32);
      for (int i = 0; i < 16; i++) CHECK(t[i] == (((K16 >> i) & 1) ? f2h(fa[i]) : hs[i]), "cvtxps_ph mask");
      m = _mm512_maskz_cvtxps_ph(K16, F); memcpy(t, &m, 32);
      for (int i = 0; i < 16; i++) CHECK(t[i] == (((K16 >> i) & 1) ? f2h(fa[i]) : 0), "cvtxps_ph maskz"); }

    /* ph -> ps */
    { __m256h lo; memcpy(&lo, ha, 32);
      _mm512_storeu_ps(fo, _mm512_cvtxph_ps(lo));
      for (int i = 0; i < 16; i++) CHECK(fo[i] == h2f(ha[i]), "cvtxph_ps");
      printf("cvtxph_ps:"); for (int i = 0; i < 16; i++) printf(" %g", fo[i]); printf("\n");
      _mm512_storeu_ps(fo, _mm512_mask_cvtxph_ps(F, K16, lo));
      for (int i = 0; i < 16; i++) CHECK(fo[i] == (((K16 >> i) & 1) ? h2f(ha[i]) : fa[i]), "cvtxph_ps mask");
      _mm512_storeu_ps(fo, _mm512_maskz_cvtxph_ps(K16, lo));
      for (int i = 0; i < 16; i++) CHECK(fo[i] == (((K16 >> i) & 1) ? h2f(ha[i]) : 0.0f), "cvtxph_ps maskz"); }

    /* epi16 -> ph */
    _mm512_storeu_ph(ho, _mm512_cvtepi16_ph(W));
    for (int i = 0; i < 32; i++) CHECK(ho[i] == f2h((float)wi[i]), "cvtepi16_ph");
    printf("cvtepi16_ph:"); for (int i = 0; i < 32; i++) printf(" %04x", ho[i]); printf("\n");
    _mm512_storeu_ph(ho, _mm512_mask_cvtepi16_ph(S, K, W));
    for (int i = 0; i < 32; i++) CHECK(ho[i] == (((K >> i) & 1) ? f2h((float)wi[i]) : hs[i]), "cvtepi16_ph mask");
    _mm512_storeu_ph(ho, _mm512_maskz_cvtepi16_ph(K, W));
    for (int i = 0; i < 32; i++) CHECK(ho[i] == (((K >> i) & 1) ? f2h((float)wi[i]) : 0), "cvtepi16_ph maskz");

    /* ph -> epi16 (round to nearest even) and truncating */
    _mm512_storeu_si512(wo, _mm512_cvtph_epi16(A));
    for (int i = 0; i < 32; i++) CHECK(wo[i] == (int16_t)rne(h2f(ha[i])), "cvtph_epi16");
    printf("cvtph_epi16:"); for (int i = 0; i < 32; i++) printf(" %d", wo[i]); printf("\n");
    _mm512_storeu_si512(wo, _mm512_cvttph_epi16(A));
    for (int i = 0; i < 32; i++) CHECK(wo[i] == (int16_t)(int)h2f(ha[i]), "cvttph_epi16");
    printf("cvttph_epi16:"); for (int i = 0; i < 32; i++) printf(" %d", wo[i]); printf("\n");
    _mm512_storeu_si512(wo, _mm512_mask_cvtph_epi16(W, K, A));
    for (int i = 0; i < 32; i++) CHECK(wo[i] == (((K >> i) & 1) ? (int16_t)rne(h2f(ha[i])) : wi[i]), "cvtph_epi16 mask");
    _mm512_storeu_si512(wo, _mm512_maskz_cvttph_epi16(K, A));
    for (int i = 0; i < 32; i++) CHECK(wo[i] == (((K >> i) & 1) ? (int16_t)(int)h2f(ha[i]) : 0), "cvttph_epi16 maskz");

    printf(fails ? "fp16 cvt: %d FAIL\n" : "fp16 cvt ok\n", fails);
    return fails != 0;
}
