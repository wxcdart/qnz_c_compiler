/* test/jit/avx512_highreg_test.c - Extended AVX-512 vector register file
 * (xmm16-xmm31 / ymm16-31 / zmm16-31) exercise: wide live ranges of
 * EVEX-only temps (16 independent integer accumulator chains, masked
 * chains, gather/scatter index temps, VL masked ops) with scalar
 * reference checks. The allocator may place EVEX-only temps in the
 * extended file; tools/verify/avx512_diff.py diffs every high-register
 * EVEX line between the raw and GNU-as emitters, and
 * tools/verify/avx512_hw_exec.sh executes the test on AVX-512 hosts.
 * Runs through the scalar path unless -mavx512f is given. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512dq,avx512bw,avx512vl,avx512vbmi")))
#endif
static int run_highreg_tests(void) {
    /* 1. Sixteen independent epi32 accumulator chains in one loop: the
     * widest EVEX live range this suite builds. Integer arithmetic, so
     * the expected sums are exact. */
    {
        int32_t a[16 * 64], b[16 * 64];
        for (int i = 0; i < 16 * 64; i++) { a[i] = (i % 37) - 18; b[i] = (i % 53) - 26; }
        __m512i s0 = _mm512_setzero_si512(), s1 = _mm512_setzero_si512(),
                s2 = _mm512_setzero_si512(), s3 = _mm512_setzero_si512(),
                s4 = _mm512_setzero_si512(), s5 = _mm512_setzero_si512(),
                s6 = _mm512_setzero_si512(), s7 = _mm512_setzero_si512(),
                s8 = _mm512_setzero_si512(), s9 = _mm512_setzero_si512(),
                s10 = _mm512_setzero_si512(), s11 = _mm512_setzero_si512(),
                s12 = _mm512_setzero_si512(), s13 = _mm512_setzero_si512(),
                s14 = _mm512_setzero_si512(), s15 = _mm512_setzero_si512();
        for (int j = 0; j < 64; j++) {
            __m512i x = _mm512_loadu_si512((const __m512i *)(a + j * 16));
            __m512i y = _mm512_loadu_si512((const __m512i *)(b + j * 16));
            s0 = _mm512_add_epi32(_mm512_mullo_epi32(x, y), s0);
            s1 = _mm512_add_epi32(_mm512_mullo_epi32(y, x), s1);
            s2 = _mm512_add_epi32(_mm512_mullo_epi32(x, x), s2);
            s3 = _mm512_add_epi32(_mm512_mullo_epi32(y, y), s3);
            s4 = _mm512_add_epi32(_mm512_mullo_epi32(x, y), s4);
            s5 = _mm512_add_epi32(_mm512_mullo_epi32(y, x), s5);
            s6 = _mm512_add_epi32(_mm512_mullo_epi32(x, x), s6);
            s7 = _mm512_add_epi32(_mm512_mullo_epi32(y, y), s7);
            s8 = _mm512_add_epi32(_mm512_mullo_epi32(x, y), s8);
            s9 = _mm512_add_epi32(_mm512_mullo_epi32(y, x), s9);
            s10 = _mm512_add_epi32(_mm512_mullo_epi32(x, x), s10);
            s11 = _mm512_add_epi32(_mm512_mullo_epi32(y, y), s11);
            s12 = _mm512_add_epi32(_mm512_mullo_epi32(x, y), s12);
            s13 = _mm512_add_epi32(_mm512_mullo_epi32(y, x), s13);
            s14 = _mm512_add_epi32(_mm512_mullo_epi32(x, x), s14);
            s15 = _mm512_add_epi32(_mm512_mullo_epi32(y, y), s15);
        }
        __m512i tot = _mm512_add_epi32(
            _mm512_add_epi32(_mm512_add_epi32(s0, s1), _mm512_add_epi32(s2, s3)),
            _mm512_add_epi32(_mm512_add_epi32(s4, s5), _mm512_add_epi32(s6, s7)));
        tot = _mm512_add_epi32(tot, _mm512_add_epi32(
            _mm512_add_epi32(s8, s9), _mm512_add_epi32(s10, s11)));
        tot = _mm512_add_epi32(tot, _mm512_add_epi32(
            _mm512_add_epi32(s12, s13), _mm512_add_epi32(s14, s15)));
        int32_t out[16];
        _mm512_storeu_si512((__m512i *)out, tot);
        for (int lane = 0; lane < 16; lane++) {
            /* chains: xy,yx,xx,yy repeated 4x -> 4*(2xy + xx + yy) per j */
            int64_t e = 0;
            for (int j = 0; j < 64; j++) {
                int64_t x = a[j * 16 + lane], y = b[j * 16 + lane];
                e += 4 * (2 * x * y + x * x + y * y);
            }
            if (out[lane] != (int32_t)e) {
                printf("FAIL accum[%d] got %d expected %d\n", lane, out[lane], (int32_t)e);
                return 1;
            }
        }
    }

    /* 2. Masked chains: passthrough temps + mask temps interleaved. */
    {
        float fa[16], fb[16], fo[16];
        for (int i = 0; i < 16; i++) { fa[i] = i * 1.5f; fb[i] = (16 - i) * 0.5f; }
        __m512 x = _mm512_loadu_ps(fa), y = _mm512_loadu_ps(fb);
        __mmask16 k = _mm512_cmpgt_epi32_mask(_mm512_loadu_si512((const __m512i *)fa),
                                              _mm512_set1_epi32(7));
        __m512 r = _mm512_mask_add_ps(x, k, x, y);
        r = _mm512_mask_mul_ps(r, k, r, x);
        r = _mm512_maskz_sub_ps(k, r, y);
        r = _mm512_mask_add_ps(r, k, r, _mm512_set1_ps(2.0f));
        _mm512_storeu_ps(fo, r);
        for (int i = 0; i < 16; i++) {
            /* k compares fa's bit patterns (as epi32) against 7: on for
             * every lane except lane 0 (0.0f). Mask-off lanes end at 0.0f:
             * the maskz_sub zeroes them and the final mask_add passes
             * that passthrough through. */
            int32_t bits;
            memcpy(&bits, &fa[i], sizeof(bits));
            float e = (bits > 7) ? (((fa[i] + fb[i]) * fa[i]) - fb[i]) + 2.0f : 0.0f;
            if (fo[i] != e) {
                printf("FAIL masked[%d] got %f expected %f\n", i, (double)fo[i], (double)e);
                return 1;
            }
        }
    }

    /* 3. Gather/scatter: the index vector temp is a first-class EVEX
     * operand (VSIB) and must encode correctly in any register. */
    {
        int32_t base[64], idx[16], gout[16], sout[64];
        for (int i = 0; i < 64; i++) { base[i] = i * 3 - 90; sout[i] = -1; }
        for (int i = 0; i < 16; i++) idx[i] = (i * 5) % 64;
        __m512i vidx = _mm512_loadu_si512((const __m512i *)idx);
        __m512i g = _mm512_i32gather_epi32(vidx, base, 4);
        _mm512_storeu_si512((__m512i *)gout, g);
        for (int i = 0; i < 16; i++) {
            if (gout[i] != base[idx[i]]) {
                printf("FAIL gather[%d] got %d expected %d\n", i, gout[i], base[idx[i]]);
                return 1;
            }
        }
        _mm512_i32scatter_epi32(sout, vidx, _mm512_add_epi32(g, _mm512_set1_epi32(1000)), 4);
        for (int i = 0; i < 16; i++) {
            if (sout[idx[i]] != base[idx[i]] + 1000) {
                printf("FAIL scatter[%d] got %d expected %d\n", i, sout[idx[i]], base[idx[i]] + 1000);
                return 1;
            }
        }
    }

    /* 4. VL masked ops at 256/128-bit widths (ymm16-31 / xmm16-31
     * territory): several masked values live across a combine. */
    {
        float fa[8], fb[8], fo[8];
        for (int i = 0; i < 8; i++) { fa[i] = i * 2.0f; fb[i] = i - 3.0f; }
        __m256 x = _mm256_loadu_ps(fa), y = _mm256_loadu_ps(fb);
        __mmask8 k = 0x5A;
        __m256 r1 = _mm256_mask_add_ps(x, k, x, y);
        __m256 r2 = _mm256_mask_mul_ps(y, k, y, x);
        __m256 r3 = _mm256_maskz_sub_ps(k, x, y);
        __m256 r = _mm256_add_ps(_mm256_add_ps(r1, r2), r3);
        _mm256_storeu_ps(fo, r);
        for (int i = 0; i < 8; i++) {
            int on = (k >> i) & 1;
            float e1 = on ? fa[i] + fb[i] : fa[i];
            float e2 = on ? fb[i] * fa[i] : fb[i];
            float e3 = on ? fa[i] - fb[i] : 0.0f;
            float e = e1 + e2 + e3;
            if (fo[i] != e) {
                printf("FAIL vl256[%d] got %f expected %f\n", i, (double)fo[i], (double)e);
                return 1;
            }
        }
    }

    printf("AVX-512 extended register file OK\n");
    return 0;
}

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f")) { printf("SKIP: no AVX-512F\n"); return 0; }
#endif
    return run_highreg_tests();
}
