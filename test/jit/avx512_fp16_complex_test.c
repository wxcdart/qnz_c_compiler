/* test/jit/avx512_fp16_complex_test.c - AVX512-FP16 complex ops: vfmaddcph, vfcmaddcph,
 * vfmulcph, vfcmulcph (fmadd/fcmadd/mul/cmul _pch) incl. operand aliasing (the hardware
 * requires dst != src) and mask forms. Inputs are exact in fp16 so every lane is
 * checked against a scalar model; output is diffed against gcc. */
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
    if (e == 31) u = s | 0x7f800000u | (m << 13); else u = s | ((e + 112u) << 23) | (m << 13);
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
static void cplx(const uint16_t *a, const uint16_t *b, const uint16_t *c, int conj, int acc, uint16_t *r) {
    for (int i = 0; i < 16; i++) {
        double ar = h2f(a[2*i]), ai = h2f(a[2*i+1]), br = h2f(b[2*i]), bi = h2f(b[2*i+1]);
        double re = conj ? ar*br + ai*bi : ar*br - ai*bi, im = conj ? ai*br - ar*bi : ar*bi + ai*br;
        if (acc) { re += h2f(c[2*i]); im += h2f(c[2*i+1]); }
        r[2*i] = f2h((float)re); r[2*i+1] = f2h((float)im);
    }
}
static void dump(const char *n, const uint16_t *v) { printf("%s:", n); for (int i = 0; i < 32; i++) printf(" %04x", v[i]); printf("\n"); }
static int same(const uint16_t *x, const uint16_t *y) { return memcmp(x, y, 64) == 0; }
static int mixed(const uint16_t *got, const uint16_t *want, const uint16_t *other, unsigned k) {
    for (int i = 0; i < 16; i++) { const uint16_t *s = ((k >> i) & 1) ? want : other; if (got[2*i] != s[2*i] || got[2*i+1] != s[2*i+1]) return 0; } return 1; }
__attribute__((noinline)) static __m512h f_alias_mul(__m512h a) { return _mm512_mul_pch(a, a); }
__attribute__((noinline)) static __m512h f_alias_fma(__m512h a, __m512h b) { return _mm512_fmadd_pch(a, b, a); }
__attribute__((noinline)) static __m512h f_alias_fma2(__m512h a, __m512h b) { return _mm512_fcmadd_pch(a, a, b); }
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    uint16_t ha[32], hb[32], hc[32], hs[32], r[32], w[32];
    for (int i = 0; i < 32; i++) {
        ha[i] = f2h((float)((i * 5) % 9 - 4) * 0.5f);
        hb[i] = f2h((float)((i * 7) % 11 - 5) * 0.25f);
        hc[i] = f2h((float)((i * 3) % 7 - 3));
        hs[i] = f2h((float)(i + 20));
    }
    __m512h A = _mm512_loadu_ph(ha), B = _mm512_loadu_ph(hb), C = _mm512_loadu_ph(hc), S = _mm512_loadu_ph(hs);
    unsigned K = 0xA5C3u;
    _mm512_storeu_ph(r, _mm512_fmadd_pch(A, B, C)); cplx(ha, hb, hc, 0, 1, w); CHECK(same(r, w), "fmadd_pch"); dump("fmadd", r);
    { uint16_t p[32]; memcpy(p, w, 64);
      _mm512_storeu_ph(r, _mm512_mask_fmadd_pch(A, K, B, C)); CHECK(mixed(r, p, ha, K), "mask_fmadd_pch");
      _mm512_storeu_ph(r, _mm512_mask3_fmadd_pch(A, B, C, K)); CHECK(mixed(r, p, hc, K), "mask3_fmadd_pch");
      uint16_t z[32] = {0}; _mm512_storeu_ph(r, _mm512_maskz_fmadd_pch(K, A, B, C)); CHECK(mixed(r, p, z, K), "maskz_fmadd_pch"); }
    _mm512_storeu_ph(r, _mm512_fcmadd_pch(A, B, C)); cplx(ha, hb, hc, 1, 1, w); CHECK(same(r, w), "fcmadd_pch"); dump("fcmadd", r);
    _mm512_storeu_ph(r, _mm512_mul_pch(A, B)); cplx(ha, hb, hc, 0, 0, w); CHECK(same(r, w), "mul_pch"); dump("mul", r);
    { uint16_t p[32]; memcpy(p, w, 64);
      _mm512_storeu_ph(r, _mm512_mask_mul_pch(S, K, A, B)); CHECK(mixed(r, p, hs, K), "mask_mul_pch");
      uint16_t z[32] = {0}; _mm512_storeu_ph(r, _mm512_maskz_mul_pch(K, A, B)); CHECK(mixed(r, p, z, K), "maskz_mul_pch"); }
    _mm512_storeu_ph(r, _mm512_cmul_pch(A, B)); cplx(ha, hb, hc, 1, 0, w); CHECK(same(r, w), "cmul_pch"); dump("cmul", r);
    _mm512_storeu_ph(r, f_alias_mul(A)); cplx(ha, ha, hc, 0, 0, w); CHECK(same(r, w), "alias mul(a,a)");
    _mm512_storeu_ph(r, f_alias_fma(A, B)); cplx(ha, hb, ha, 0, 1, w); CHECK(same(r, w), "alias fmadd(a,b,a)");
    _mm512_storeu_ph(r, f_alias_fma2(A, B)); cplx(ha, ha, hb, 1, 1, w); CHECK(same(r, w), "alias fcmadd(a,a,b)");
    printf(fails ? "fp16 complex: %d FAIL\n" : "fp16 complex ok\n", fails);
    return fails != 0;
}
