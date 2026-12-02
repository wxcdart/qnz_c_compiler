/* test/jit/avx512_fp16_cmp_test.c - AVX512-FP16 compares: vcmpph into a 32-bit mask for
 * all 32 predicates (NaN, infinity, signed zero included), plain and mask forms.
 * Every lane is checked against a scalar model; output is diffed against gcc. */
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
static int model(float x, float y, int p) {
    int u = (x != x || y != y), e = (x == y), l = (x < y), g = (x > y);
    switch (p) {
    case 0: case 16: return e; case 1: case 17: return l; case 2: case 18: return l || e;
    case 3: case 19: return u; case 4: case 20: return !e; case 5: case 21: return !l;
    case 6: case 22: return !(l || e); case 7: case 23: return !u; case 8: case 24: return e || u;
    case 9: case 25: return !(g || e); case 10: case 26: return !g; case 11: case 27: return 0;
    case 12: case 28: return !e && !u; case 13: case 29: return g || e; case 14: case 30: return g;
    default: return 1; }
}
#define CHKP(P) { uint32_t exp = 0; for (int i = 0; i < 32; i++) if (model(h2f(ha[i]), h2f(hb[i]), P)) exp |= 1u << i; \
    uint32_t got = (uint32_t)_mm512_cmp_ph_mask(A, B, P); CHECK(got == exp, "cmp_ph_mask " #P); \
    CHECK((uint32_t)_mm512_mask_cmp_ph_mask(K, A, B, P) == (exp & K), "mask_cmp_ph_mask " #P); printf("pred %d: %08x\n", P, got); }
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    uint16_t ha[32], hb[32];
    float vals[8] = {0.0f, -0.0f, 1.5f, -1.5f, 65504.0f, 0.25f, 3.0f, -7.0f};
    for (int i = 0; i < 32; i++) {
        ha[i] = f2h(vals[i & 7]);
        hb[i] = f2h(vals[(i * 3 + (i >> 3)) & 7]);
    }
    ha[5] = 0x7e00; hb[9] = 0x7e00; ha[12] = 0x7e00; hb[12] = 0x7e00;
    ha[17] = 0x7c00; hb[17] = 0x7c00; ha[18] = 0x7c00; hb[18] = 0xfc00; ha[20] = 0x7c00; hb[21] = 0xfc00;
    for (int i = 0; i < 32; i++) if (i % 7 == 3) hb[i] = ha[i];
    __m512h A = _mm512_loadu_ph(ha), B = _mm512_loadu_ph(hb);
    __mmask32 K = 0xA5C3F00Fu;
    CHKP(0) CHKP(1) CHKP(2) CHKP(3) CHKP(4) CHKP(5) CHKP(6) CHKP(7) CHKP(8) CHKP(9) CHKP(10) CHKP(11) CHKP(12) CHKP(13) CHKP(14) CHKP(15) CHKP(16) CHKP(17) CHKP(18) CHKP(19) CHKP(20) CHKP(21) CHKP(22) CHKP(23) CHKP(24) CHKP(25) CHKP(26) CHKP(27) CHKP(28) CHKP(29) CHKP(30) CHKP(31)
    printf(fails ? "fp16 cmp: %d FAIL\n" : "fp16 cmp ok\n", fails);
    return fails != 0;
}
