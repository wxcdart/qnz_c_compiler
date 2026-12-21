/* test/jit/avx512_fp16_cmp_pred_test.c - every AVX512-FP16 compare predicate
 * (imm8 0-31) for _mm512_cmp_ph_mask and _mm_cmp_sh_mask, with NaNs, signed
 * zeros and infinities among the operands. Output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512fp16")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

#define PH(P) do { printf("ph%d: %08x\n", P, (unsigned)_mm512_cmp_ph_mask(A, B, P)); } while (0)
#define SH(P) do { printf("sh%d: %x %x %x %x\n", P, (unsigned)_mm_cmp_sh_mask(s0, s1, P), (unsigned)_mm_cmp_sh_mask(s1, s0, P), (unsigned)_mm_cmp_sh_mask(s0, s2, P), (unsigned)_mm_cmp_sh_mask(s3, s3, P)); } while (0)

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512fp16")) {
        printf("AVX512-FP16 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    _Float16 a[32], b[32];
    uint16_t pats[8] = {0x3C00, 0x4000, 0x7E00, 0xFC00, 0x0000, 0x8000, 0x7C00, 0xC000};
    for (int i = 0; i < 32; i++) {
        uint16_t x = pats[i & 7], y = pats[(i * 3 + (i >> 3)) & 7];
        memcpy(&a[i], &x, 2);
        memcpy(&b[i], &y, 2);
    }
    __m512h A = _mm512_loadu_ph(a), B = _mm512_loadu_ph(b);
    /* Give the ASan fake-stack aggregate the alignment GCC assumes for its 64-byte store. */
    _Alignas(64) uint16_t q[4][8] = {{0x3E00}, {0x4100}, {0x7E00}, {0x7E00}};
    __m128h s0, s1, s2, s3;
    memcpy(&s0, q[0], 16); memcpy(&s1, q[1], 16); memcpy(&s2, q[2], 16); memcpy(&s3, q[3], 16);
    PH(0); PH(1); PH(2); PH(3); PH(4); PH(5); PH(6); PH(7);
    PH(8); PH(9); PH(10); PH(11); PH(12); PH(13); PH(14); PH(15);
    PH(16); PH(17); PH(18); PH(19); PH(20); PH(21); PH(22); PH(23);
    PH(24); PH(25); PH(26); PH(27); PH(28); PH(29); PH(30); PH(31);
    SH(0); SH(1); SH(2); SH(3); SH(4); SH(5); SH(6); SH(7);
    SH(8); SH(9); SH(10); SH(11); SH(12); SH(13); SH(14); SH(15);
    SH(16); SH(17); SH(18); SH(19); SH(20); SH(21); SH(22); SH(23);
    SH(24); SH(25); SH(26); SH(27); SH(28); SH(29); SH(30); SH(31);
    printf("OK\n");
    return 0;
}
