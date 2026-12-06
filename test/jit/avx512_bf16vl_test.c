/* AVX512-BF16 128/256-bit intrinsics, 512-bit cvtpbh_ps and the scalar
 * _mm_cvtsbh_ss/_mm_cvtness_sbh (Sprint 345). Dumps every result as hex; the
 * output must match gcc. Inputs avoid denormals (hardware flushes them). */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512vl,avx512bf16")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>
static uint32_t rs = 345;
static uint32_t nx(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float rf(void) {
    uint32_t k = nx() % 16;
    if (k == 0) return 0.0f;
    if (k == 1) return -0.0f;
    if (k == 2) { uint32_t u = 0x7f800000u | ((nx() & 1) << 31); float f; memcpy(&f, &u, 4); return f; }
    uint32_t u = nx(); uint32_t e = 100 + nx() % 56; u = (u & 0x807fffffu) | (e << 23); float f; memcpy(&f, &u, 4); return f;
}
static void dump(const char *n, const void *p, int bytes) {
    const unsigned char *b = p; printf("%s", n);
    for (int i = 0; i < bytes; i++) printf("%02x", b[i]);
    printf("\n");
}
static __m128 r4(void) { float f[4]; for (int i = 0; i < 4; i++) f[i] = rf(); return _mm_loadu_ps(f); }
static __m256 r8(void) { float f[8]; for (int i = 0; i < 8; i++) f[i] = rf(); return _mm256_loadu_ps(f); }
static __m512 r16(void) { float f[16]; for (int i = 0; i < 16; i++) f[i] = rf(); return _mm512_loadu_ps(f); }
static __m128bh h8(void) { __m128 a = r4(), b = r4(); return _mm_cvtne2ps_pbh(a, b); }
static __m256bh h16(void) { __m256 a = r8(), b = r8(); return _mm256_cvtne2ps_pbh(a, b); }
static __m512bh h16x(void) { __m512 a = r16(), b = r16(); return _mm512_cvtne2ps_pbh(a, b); }
#define D(n, v) do { __typeof__(v) _t = (v); dump(n, &_t, sizeof _t); } while (0)
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512vl") || !__builtin_cpu_supports("avx512bf16")) { printf("AVX-512 BF16 not supported by host CPU (skipped)\n"); return 0; }
#endif
    for (int it = 0; it < 6; it++) {
        __m128 a4 = r4(), b4 = r4(), s4 = r4(); __m256 a8 = r8(), b8 = r8(), s8 = r8(); __m512 a16 = r16(), s16 = r16();
        __m128bh x8 = h8(), y8 = h8(), z8 = h8(); __m256bh x16 = h16(), y16 = h16(), z16 = h16();
        __mmask8 k8 = (__mmask8)nx(); __mmask16 k16 = (__mmask16)nx();
        D("cvtneps128", _mm_cvtneps_pbh(a4)); D("mask_cvtneps128", _mm_mask_cvtneps_pbh(z8, k8, a4)); D("maskz_cvtneps128", _mm_maskz_cvtneps_pbh(k8, a4));
        D("cvtneps256", _mm256_cvtneps_pbh(a8)); D("mask_cvtneps256", _mm256_mask_cvtneps_pbh(z8, k8, a8)); D("maskz_cvtneps256", _mm256_maskz_cvtneps_pbh(k8, a8));
        D("cvtne2ps128", _mm_cvtne2ps_pbh(a4, b4)); D("mask_cvtne2ps128", _mm_mask_cvtne2ps_pbh(z8, k8, a4, b4)); D("maskz_cvtne2ps128", _mm_maskz_cvtne2ps_pbh(k8, a4, b4));
        D("cvtne2ps256", _mm256_cvtne2ps_pbh(a8, b8)); D("mask_cvtne2ps256", _mm256_mask_cvtne2ps_pbh(z16, k16, a8, b8)); D("maskz_cvtne2ps256", _mm256_maskz_cvtne2ps_pbh(k16, a8, b8));
        D("dp128", _mm_dpbf16_ps(s4, x8, y8)); D("mask_dp128", _mm_mask_dpbf16_ps(s4, k8, x8, y8)); D("maskz_dp128", _mm_maskz_dpbf16_ps(k8, s4, x8, y8));
        D("dp256", _mm256_dpbf16_ps(s8, x16, y16)); D("mask_dp256", _mm256_mask_dpbf16_ps(s8, k8, x16, y16)); D("maskz_dp256", _mm256_maskz_dpbf16_ps(k8, s8, x16, y16));
        D("cvtpbh128", _mm_cvtpbh_ps(x8)); D("mask_cvtpbh128", _mm_mask_cvtpbh_ps(s4, k8, x8)); D("maskz_cvtpbh128", _mm_maskz_cvtpbh_ps(k8, x8));
        D("cvtpbh256", _mm256_cvtpbh_ps(x8)); D("mask_cvtpbh256", _mm256_mask_cvtpbh_ps(s8, k8, x8)); D("maskz_cvtpbh256", _mm256_maskz_cvtpbh_ps(k8, x8));
        D("cvtpbh512", _mm512_cvtpbh_ps(z16)); D("mask_cvtpbh512", _mm512_mask_cvtpbh_ps(s16, k16, z16)); D("maskz_cvtpbh512", _mm512_maskz_cvtpbh_ps(k16, z16));
        D("dp512", _mm512_dpbf16_ps(s16, h16x(), h16x())); (void)a16;
        float sf = rf(); __bf16 sb = _mm_cvtness_sbh(sf); D("sbh", sb); D("ss", _mm_cvtsbh_ss(sb));
    }
    return 0;
}
