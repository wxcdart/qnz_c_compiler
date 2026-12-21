/* test/jit/avx512_fp16_test.c - AVX512-FP16 packed half arithmetic (vaddph, vsubph,
 * vmulph, vdivph, vminph, vmaxph, vsqrtph, vfmadd231ph), plain/mask/maskz forms.
 * Halves are carried as 16-bit patterns; every lane is checked against a scalar
 * model and the output is diffed against gcc. */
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

static double dsqrt(double v) { double x = v > 1 ? v : 1; for (int k = 0; k < 60; k++) x = 0.5 * (x + v / x); return x; }

static void dump(const char *n, uint16_t *v) { printf("%s:", n); for (int i = 0; i < 32; i++) printf(" %04x", v[i]); printf("\n"); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    uint16_t ha[32], hb[32], hc[32], hs[32];
    for (int i = 0; i < 32; i++) {
        ha[i] = f2h((float)(i - 13) * 0.75f + 0.125f);
        hb[i] = f2h((float)(9 - i) * 0.5f + (i == 5 ? 0.0f : 1.0f));
        hc[i] = f2h((float)(i * 3 - 20) * 0.25f);
        hs[i] = f2h((float)(i + 1) * 4.0f);
    }
    ha[3] = f2h(0.0f); hb[7] = f2h(2.0f); hb[6] = f2h(-4.0f); ha[6] = f2h(-4.0f);
    __m512h A = _mm512_loadu_ph(ha), B = _mm512_loadu_ph(hb), C = _mm512_loadu_ph(hc), S = _mm512_loadu_ph(hs);
    __mmask32 K = 0xA5C3F00Fu;
    uint16_t r[32];

/* Give the ASan fake-stack copy the alignment GCC assumes for its 64-byte move. */
#define CHKBIN(NAME, FN, EXPR) \
    _mm512_storeu_ph(r, _mm512_##FN(A, B)); \
    for (int i = 0; i < 32; i++) { float x = h2f(ha[i]), y = h2f(hb[i]); (void)x; (void)y; CHECK(r[i] == f2h(EXPR), NAME); } \
    dump(NAME, r); \
    { _Alignas(64) uint16_t p[32]; memcpy(p, r, 64); \
      _mm512_storeu_ph(r, _mm512_mask_##FN(S, K, A, B)); \
      for (int i = 0; i < 32; i++) CHECK(r[i] == (((K >> i) & 1) ? p[i] : hs[i]), NAME "(mask)"); \
      _mm512_storeu_ph(r, _mm512_maskz_##FN(K, A, B)); \
      for (int i = 0; i < 32; i++) CHECK(r[i] == (((K >> i) & 1) ? p[i] : 0), NAME "(maskz)"); }

    CHKBIN("add", add_ph, x + y)
    CHKBIN("sub", sub_ph, x - y)
    CHKBIN("mul", mul_ph, x * y)
    CHKBIN("div", div_ph, x / y)
    CHKBIN("min", min_ph, (x < y) ? x : y)
    CHKBIN("max", max_ph, (x > y) ? x : y)

    uint16_t sq[32];
    for (int i = 0; i < 32; i++) sq[i] = f2h((float)(i * i) * 0.5f + 0.25f);
    __m512h Q = _mm512_loadu_ph(sq);
    _mm512_storeu_ph(r, _mm512_sqrt_ph(Q));
    for (int i = 0; i < 32; i++) CHECK(r[i] == f2h((float)dsqrt((double)h2f(sq[i]))), "sqrt");
    dump("sqrt", r);
    { _Alignas(64) uint16_t p[32]; memcpy(p, r, 64);
      _mm512_storeu_ph(r, _mm512_mask_sqrt_ph(S, K, Q));
      for (int i = 0; i < 32; i++) CHECK(r[i] == (((K >> i) & 1) ? p[i] : hs[i]), "sqrt(mask)");
      _mm512_storeu_ph(r, _mm512_maskz_sqrt_ph(K, Q));
      for (int i = 0; i < 32; i++) CHECK(r[i] == (((K >> i) & 1) ? p[i] : 0), "sqrt(maskz)"); }

    _mm512_storeu_ph(r, _mm512_fmadd_ph(A, B, C));
    for (int i = 0; i < 32; i++) CHECK(r[i] == f2h((float)((double)h2f(ha[i]) * (double)h2f(hb[i]) + (double)h2f(hc[i]))), "fmadd");
    dump("fmadd", r);
    printf(fails ? "fp16: %d FAIL\n" : "fp16 ok\n", fails);
    return fails != 0;
}
