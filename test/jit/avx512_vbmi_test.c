/* test/jit/avx512_vbmi_test.c - AVX512-VBMI byte permute (vpermb) and
 * multishift (vpmultishiftqb), plain/mask/maskz forms. Every byte is checked
 * against a scalar model; output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512cd,avx512vbmi")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)
static void dump_u8(const char *n, __m512i v) { uint8_t o[64]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 64; i++) printf(" %u", o[i]); printf("\n"); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512cd") || !__builtin_cpu_supports("avx512vbmi")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    uint8_t idx[64], a[64], ctl[64], dat[64], o[64], w[64];
    for (int i = 0; i < 64; i++) {
        idx[i] = (uint8_t)(i * 5 + 3 + ((i & 7) == 0 ? 128 : 0));  /* high bits ignored */
        a[i] = (uint8_t)(i * 37 + 11);
        ctl[i] = (uint8_t)(i * 13 + 7 + ((i % 5) == 0 ? 192 : 0)); /* bits 6,7 ignored */
        dat[i] = (uint8_t)(i * 91 + 5);
    }
    __m512i IDX = _mm512_loadu_si512(idx), A = _mm512_loadu_si512(a);
    __m512i C = _mm512_loadu_si512(ctl), D = _mm512_loadu_si512(dat);
    __mmask64 K = 0xA5C3F00F5A3C0FF0ULL;

    /* vpermb */
    for (int i = 0; i < 64; i++) w[i] = a[idx[i] & 63];
    _mm512_storeu_si512(o, _mm512_permutexvar_epi8(IDX, A));
    CHECK(memcmp(o, w, 64) == 0, "permb");
    dump_u8("permb", _mm512_permutexvar_epi8(IDX, A));
    _mm512_storeu_si512(o, _mm512_mask_permutexvar_epi8(D, K, IDX, A));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? a[idx[i] & 63] : dat[i])) bad++; CHECK(!bad, "mask permb"); }
    dump_u8("mask_permb", _mm512_mask_permutexvar_epi8(D, K, IDX, A));
    _mm512_storeu_si512(o, _mm512_maskz_permutexvar_epi8(K, IDX, A));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? a[idx[i] & 63] : 0)) bad++; CHECK(!bad, "maskz permb"); }

    /* vpmultishiftqb */
    for (int j = 0; j < 8; j++) {
        uint64_t q; memcpy(&q, &dat[8 * j], 8);
        for (int i = 0; i < 8; i++) {
            unsigned n = ctl[8 * j + i] & 63;
            w[8 * j + i] = (uint8_t)((q >> n) | (q << ((64 - n) & 63)));
        }
    }
    _mm512_storeu_si512(o, _mm512_multishift_epi64_epi8(C, D));
    CHECK(memcmp(o, w, 64) == 0, "multishift");
    dump_u8("multishift", _mm512_multishift_epi64_epi8(C, D));
    _mm512_storeu_si512(o, _mm512_mask_multishift_epi64_epi8(A, K, C, D));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : a[i])) bad++; CHECK(!bad, "mask multishift"); }
    _mm512_storeu_si512(o, _mm512_maskz_multishift_epi64_epi8(K, C, D));
    { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : 0)) bad++; CHECK(!bad, "maskz multishift"); }

    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
