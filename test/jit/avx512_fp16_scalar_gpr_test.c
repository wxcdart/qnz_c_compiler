/* test/jit/avx512_fp16_scalar_gpr_test.c - AVX512-FP16 scalar ops with a GPR side:
 * _mm_comi{eq,lt,le,gt,ge,neq}_sh, _mm_cvt{i32,i64}_sh, _mm_cvt{,t}sh_i{32,64}. Covers
 * NaN/unordered, +-inf, ties-to-even and out-of-range inputs, and checks that upper
 * lanes pass through. Output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512fp16")
#endif
#include <stdio.h>
#include <string.h>
#include <immintrin.h>

static __m128h mk(unsigned short h0) {
    unsigned short v[8] = {h0, 0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777};
    __m128h r; memcpy(&r, v, 16); return r;
}
static void dump(const char *n, __m128h h) {
    unsigned short v[8]; memcpy(v, &h, 16);
    printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %04x", v[i]); printf("\n");
}
int main(void) {
#ifndef __ZEROCC__
    if (!__builtin_cpu_supports("avx512f") ||
        !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    /* 1.0, 2.0, -3.5, +inf, -inf, qNaN, 0.0, -0.0, 2.5, 3.5, 65504, 0.5, 1.5 */
    unsigned short vals[] = {0x3C00, 0x4000, 0xC300, 0x7C00, 0xFC00, 0x7E00, 0x0000, 0x8000, 0x4100, 0x4300, 0x7BFF, 0x3800, 0x3E00};
    int n = sizeof(vals) / sizeof(vals[0]);
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
        __m128h a = mk(vals[i]), b = mk(vals[j]);
        printf("%04x %04x: %d %d %d %d %d %d\n", vals[i], vals[j], _mm_comieq_sh(a, b), _mm_comilt_sh(a, b),
               _mm_comile_sh(a, b), _mm_comigt_sh(a, b), _mm_comige_sh(a, b), _mm_comineq_sh(a, b));
    }
    for (int i = 0; i < n; i++) {
        __m128h a = mk(vals[i]);
        printf("%04x: %d %d %lld %lld\n", vals[i], _mm_cvtsh_i32(a), _mm_cvttsh_i32(a), _mm_cvtsh_i64(a), _mm_cvttsh_i64(a));
    }
    int is[] = {0, 1, -1, 7, -300, 65504, 70000, 2147483647, -2147483647 - 1};
    for (unsigned k = 0; k < sizeof(is) / sizeof(is[0]); k++) {
        dump("i32", _mm_cvti32_sh(mk(0x3C00), is[k]));
        dump("i64", _mm_cvti64_sh(mk(0x3C00), (long long)is[k] * 1000003LL));
    }
    return 0;
}
