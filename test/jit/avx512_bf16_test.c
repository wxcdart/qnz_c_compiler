/* test/jit/avx512_bf16_test.c - AVX512-BF16: vdpbf16ps and vcvtne2ps2bf16
 * (plain/mask/maskz). Lanes are checked against a scalar model; output is
 * diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512bf16")
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)
static float bf2f(uint16_t h) { uint32_t u = (uint32_t)h << 16; float f; memcpy(&f, &u, 4); return f; }
static uint16_t f2bf(float f) { uint32_t u; memcpy(&u, &f, 4); if ((u & 0x7fffffffu) > 0x7f800000u) return (uint16_t)((u >> 16) | 0x40); return (uint16_t)((u + 0x7fffu + ((u >> 16) & 1)) >> 16); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512bf16")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    float s[16], a[16], b[16], r[16];
    uint16_t ha[32], hb[32], hr[32];
    float f1[16], f2[16];
    for (int i = 0; i < 16; i++) {
        s[i] = (float)(i - 8) * 0.5f;
        f1[i] = (float)(i * 3 - 20) * 1.37f + 0.001f * i;
        f2[i] = (float)(i * -7 + 31) * 0.731f - 0.0003f * i;
    }
    for (int i = 0; i < 32; i++) { ha[i] = f2bf((float)(i - 13) * 0.25f); hb[i] = f2bf((float)(5 - i) * 0.5f + 1.0f); }
    __m512 S = _mm512_loadu_ps(s);
    __m512bh A, B;
    memcpy(&A, ha, 64); memcpy(&B, hb, 64);
    float want[16];
    for (int i = 0; i < 16; i++) { float t = s[i]; t += bf2f(ha[2*i]) * bf2f(hb[2*i]); t += bf2f(ha[2*i+1]) * bf2f(hb[2*i+1]); want[i] = t; }
    /* gcc 15 handles the upper byte of the dpbf16 mask forms inconsistently (it acts as an 8-bit mask,
     * and lanes 8-15 change with -mavx512dq), so only lanes 0-7 of the mask forms are checked. */
    __mmask16 K = 0xA5C3;
    _mm512_storeu_ps(r, _mm512_dpbf16_ps(S, A, B));
    for (int i = 0; i < 16; i++) CHECK(r[i] == want[i], "dpbf16_ps");
    printf("dp:"); for (int i = 0; i < 16; i++) printf(" %.4f", r[i]); printf("\n");
    _mm512_storeu_ps(r, _mm512_mask_dpbf16_ps(S, K, A, B));
    for (int i = 0; i < 8; i++) CHECK(r[i] == (((K >> i) & 1) ? want[i] : s[i]), "mask_dpbf16_ps");
    _mm512_storeu_ps(r, _mm512_maskz_dpbf16_ps(K, S, A, B));
    for (int i = 0; i < 8; i++) CHECK(r[i] == (((K >> i) & 1) ? want[i] : 0.0f), "maskz_dpbf16_ps");

    __m512 F1 = _mm512_loadu_ps(f1), F2 = _mm512_loadu_ps(f2);
    __m512bh C = _mm512_cvtne2ps_pbh(F1, F2);
    memcpy(hr, &C, 64);
    for (int i = 0; i < 16; i++) { CHECK(hr[i] == f2bf(f2[i]), "cvtne2ps low"); CHECK(hr[16+i] == f2bf(f1[i]), "cvtne2ps high"); }
    printf("cvt:"); for (int i = 0; i < 32; i++) printf(" %04x", hr[i]); printf("\n");
    __mmask32 K2 = 0x9E3C71A5u;
    __m512bh M = _mm512_mask_cvtne2ps_pbh(A, K2, F1, F2);
    memcpy(hr, &M, 64);
    for (int i = 0; i < 32; i++) { uint16_t w = i < 16 ? f2bf(f2[i]) : f2bf(f1[i-16]); CHECK(hr[i] == (((K2 >> i) & 1) ? w : ha[i]), "mask_cvtne2ps"); }
    __m512bh Z = _mm512_maskz_cvtne2ps_pbh(K2, F1, F2);
    memcpy(hr, &Z, 64);
    for (int i = 0; i < 32; i++) { uint16_t w = i < 16 ? f2bf(f2[i]) : f2bf(f1[i-16]); CHECK(hr[i] == (((K2 >> i) & 1) ? w : 0), "maskz_cvtne2ps"); }
    __m256bh N = _mm512_cvtneps_pbh(F1);
    uint16_t nr[16]; memcpy(nr, &N, 32);
    for (int i = 0; i < 16; i++) CHECK(nr[i] == f2bf(f1[i]), "cvtneps_pbh");
    __m256bh NM = _mm512_mask_cvtneps_pbh(_mm512_cvtneps_pbh(F2), (__mmask16)0x5A3C, F1);
    memcpy(nr, &NM, 32);
    for (int i = 0; i < 16; i++) CHECK(nr[i] == (((0x5A3C >> i) & 1) ? f2bf(f1[i]) : f2bf(f2[i])), "mask_cvtneps_pbh");
    __m256bh NZ = _mm512_maskz_cvtneps_pbh((__mmask16)0x5A3C, F1);
    memcpy(nr, &NZ, 32);
    for (int i = 0; i < 16; i++) CHECK(nr[i] == (((0x5A3C >> i) & 1) ? f2bf(f1[i]) : 0), "maskz_cvtneps_pbh");
    printf("cvtneps:"); for (int i = 0; i < 16; i++) printf(" %04x", nr[i]); printf("\n");
    printf(fails ? "bf16: %d FAIL\n" : "bf16 ok\n", fails);
    return fails != 0;
}
