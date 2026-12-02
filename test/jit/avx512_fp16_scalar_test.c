/* test/jit/avx512_fp16_scalar_test.c - AVX512-FP16 scalar _sh ops: add/sub/mul/div/min/max/sqrt,
 * fmadd family, cmp_sh_mask, comi, conversions to/from ss/sd/i32. Upper lanes must pass
 * through from the first operand. Every result is checked against a scalar model;
 * output is diffed against gcc. */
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
static float fabsf_(float x) { return x < 0 ? -x : x; }
static int rne(float f) { int r = (int)f; float d = f - (float)r; if (d > 0.5f || (d == 0.5f && (r & 1))) r++; else if (d < -0.5f || (d == -0.5f && (r & 1))) r--; return r; }
static void dumph(const char *n, __m128h v) { uint16_t t[8]; memcpy(t, &v, 16); printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %04x", t[i]); printf("\n"); }
static uint16_t lane0(__m128h v) { uint16_t t[8]; memcpy(t, &v, 16); return t[0]; }
static int upper_ok(__m128h v, __m128h a) { uint16_t t[8], u[8]; memcpy(t, &v, 16); memcpy(u, &a, 16); for (int i = 1; i < 8; i++) if (t[i] != u[i]) return 0; return 1; }
static __m128h mk(float f, int tag) { uint16_t t[8]; for (int i = 0; i < 8; i++) t[i] = f2h((float)(i * 3 + tag)); t[0] = f2h(f); __m128h r; memcpy(&r, t, 16); return r; }
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    float xs[8] = {1.5f, -2.25f, 0.0f, 65504.0f, 0.333f, -7.0f, 100.0f, 3.0f};
    float ys[8] = {0.5f, 4.0f, -0.5f, 2.0f, 0.125f, -7.0f, 0.001f, 9.0f};
    for (int t = 0; t < 8; t++) {
        float x = h2f(f2h(xs[t])), y = h2f(f2h(ys[t]));
        __m128h A = mk(xs[t], 1), B = mk(ys[t], 50);
#define OP(N, FN, EXPR) { __m128h r = _mm_##FN(A, B); CHECK(lane0(r) == f2h(EXPR), N); CHECK(upper_ok(r, A), N " upper"); dumph(N, r); \
    __m128h S = mk(9.0f, 7); __m128h rm = _mm_mask_##FN(S, 0, A, B); CHECK(lane0(rm) == lane0(S), N " mask0"); \
    rm = _mm_mask_##FN(S, 1, A, B); CHECK(lane0(rm) == f2h(EXPR), N " mask1"); \
    rm = _mm_maskz_##FN(0, A, B); CHECK(lane0(rm) == 0, N " maskz0"); rm = _mm_maskz_##FN(1, A, B); CHECK(lane0(rm) == f2h(EXPR), N " maskz1"); }
        OP("add", add_sh, x + y)
        OP("sub", sub_sh, x - y)
        OP("mul", mul_sh, x * y)
        OP("div", div_sh, x / y)
        OP("min", min_sh, (x < y) ? x : y)
        OP("max", max_sh, (x > y) ? x : y)
        { __m128h r = _mm_fmadd_sh(A, B, mk(0.75f, 3)); CHECK(lane0(r) == f2h((float)((double)x * y + 0.75)), "fmadd"); CHECK(upper_ok(r, A), "fmadd upper");
          r = _mm_fmsub_sh(A, B, mk(0.75f, 3)); CHECK(lane0(r) == f2h((float)((double)x * y - 0.75)), "fmsub");
          r = _mm_fnmadd_sh(A, B, mk(0.75f, 3)); CHECK(lane0(r) == f2h((float)(-(double)x * y + 0.75)), "fnmadd");
          r = _mm_fnmsub_sh(A, B, mk(0.75f, 3)); CHECK(lane0(r) == f2h((float)(-(double)x * y - 0.75)), "fnmsub"); dumph("fma", r); }
        { __m128h r = _mm_sqrt_sh(A, mk(fabsf_(y) , 2)); dumph("sqrt", r); CHECK(upper_ok(r, A), "sqrt upper"); }
        CHECK(_mm_cmp_sh_mask(A, B, 0) == (x == y), "cmp eq"); CHECK(_mm_cmp_sh_mask(A, B, 1) == (x < y), "cmp lt");
        CHECK(_mm_cmp_sh_mask(A, B, 2) == (x <= y), "cmp le"); CHECK(_mm_cmp_sh_mask(A, B, 4) == (x != y), "cmp neq");
        CHECK(_mm_cmp_sh_mask(A, B, 14) == (x > y), "cmp gt"); CHECK(_mm_mask_cmp_sh_mask(0, A, B, 0) == 0, "mask cmp");
        CHECK(_mm_comieq_sh(A, B) == (x == y), "comieq"); CHECK(_mm_comilt_sh(A, B) == (x < y), "comilt");
        CHECK(_mm_comige_sh(A, B) == (x >= y), "comige");
        { __m128 F = _mm_set_ps(4, 3, 2, 1); __m128 r = _mm_cvtsh_ss(F, A); float f[4]; _mm_storeu_ps(f, r); CHECK(f[0] == x && f[1] == 2 && f[3] == 4, "cvtsh_ss");
          __m128h h = _mm_cvtss_sh(B, _mm_set_ss(x)); CHECK(lane0(h) == f2h(x) && upper_ok(h, B), "cvtss_sh");
          __m128d D = _mm_set_pd(8, 7); __m128d rd = _mm_cvtsh_sd(D, A); double d[2]; _mm_storeu_pd(d, rd); CHECK(d[0] == (double)x && d[1] == 8, "cvtsh_sd");
          h = _mm_cvtsd_sh(B, _mm_set_sd((double)y)); CHECK(lane0(h) == f2h(y) && upper_ok(h, B), "cvtsd_sh");
          h = _mm_cvti32_sh(B, (int)(xs[t] * 3)); CHECK(lane0(h) == f2h((float)(int)(xs[t] * 3)) && upper_ok(h, B), "cvti32_sh");
          CHECK(_mm_cvttsh_i32(A) == (int)x, "cvttsh_i32"); CHECK(_mm_cvtsh_i32(A) == rne(x), "cvtsh_i32"); }
    }
    { uint16_t one = f2h(2.5f); __m128h v = _mm_load_sh(&one); uint16_t o2 = 0; _mm_store_sh(&o2, v); CHECK(o2 == one, "load/store_sh"); CHECK(lane0(_mm_setzero_ph()) == 0, "setzero");
      __m128h m = _mm_move_sh(mk(1.0f, 1), mk(5.0f, 9)); CHECK(lane0(m) == f2h(5.0f), "move_sh"); }
    printf(fails ? "fp16 scalar: %d FAIL\n" : "fp16 scalar ok\n", fails);
    return fails != 0;
}
