/* test/jit/avx512_vbmi2_test.c - AVX512-VBMI2 byte/word expand and compress
 * (vpexpandb/w, vpcompressb/w) and VBMI vpermi2b (_mm512_permutex2var_epi8),
 * which need 32/64-bit opmask moves (kmovd/kmovq). Every lane is checked
 * against a scalar model; output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512bw,avx512dq,avx512cd,avx512vbmi,avx512vbmi2")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)
static void dump_u8(const char *n, __m512i v) { uint8_t o[64]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 64; i++) printf(" %u", o[i]); printf("\n"); }
static void dump_u16(const char *n, __m512i v) { uint16_t o[32]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 32; i++) printf(" %u", o[i]); printf("\n"); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512cd") || !__builtin_cpu_supports("avx512vbmi") || !__builtin_cpu_supports("avx512vbmi2")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    uint8_t a[64], s[64], o[64], w[64], idx[64], b[64];
    uint16_t a16[32], s16[32], o16[32], w16[32];
    for (int i = 0; i < 64; i++) { a[i] = (uint8_t)(i * 37 + 11); s[i] = (uint8_t)(255 - i * 3); b[i] = (uint8_t)(i * 17 + 90); idx[i] = (uint8_t)(i * 29 + 5); }
    for (int i = 0; i < 32; i++) { a16[i] = (uint16_t)(i * 2371 + 1001); s16[i] = (uint16_t)(65535 - i * 777); }
    __m512i A = _mm512_loadu_si512(a), S = _mm512_loadu_si512(s);
    __m512i A16 = _mm512_loadu_si512(a16), S16 = _mm512_loadu_si512(s16);
    __mmask64 K = 0xA5C3F00F5A3C0FF1ULL, KH = 0x8000000000000001ULL;
    __mmask32 K32 = 0xA5C3F00Fu;

    /* bytes: expand */
    for (int pass = 0; pass < 2; pass++) {
        __mmask64 k = pass ? KH : K;
        int j = 0;
        for (int i = 0; i < 64; i++) w[i] = ((k >> i) & 1) ? a[j++] : s[i];
        _mm512_storeu_si512(o, _mm512_mask_expand_epi8(S, k, A));
        CHECK(memcmp(o, w, 64) == 0, "mask expand_epi8");
        dump_u8("mask_expand8", _mm512_mask_expand_epi8(S, k, A));
        j = 0;
        for (int i = 0; i < 64; i++) w[i] = ((k >> i) & 1) ? a[j++] : 0;
        _mm512_storeu_si512(o, _mm512_maskz_expand_epi8(k, A));
        CHECK(memcmp(o, w, 64) == 0, "maskz expand_epi8");
        /* compress */
        memcpy(w, s, 64); j = 0;
        for (int i = 0; i < 64; i++) if ((k >> i) & 1) w[j++] = a[i];
        _mm512_storeu_si512(o, _mm512_mask_compress_epi8(S, k, A));
        CHECK(memcmp(o, w, 64) == 0, "mask compress_epi8");
        dump_u8("mask_compress8", _mm512_mask_compress_epi8(S, k, A));
        memset(w, 0, 64); j = 0;
        for (int i = 0; i < 64; i++) if ((k >> i) & 1) w[j++] = a[i];
        _mm512_storeu_si512(o, _mm512_maskz_compress_epi8(k, A));
        CHECK(memcmp(o, w, 64) == 0, "maskz compress_epi8");
    }

    /* words */
    {
        int j = 0;
        for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? a16[j++] : s16[i];
        _mm512_storeu_si512(o16, _mm512_mask_expand_epi16(S16, K32, A16));
        CHECK(memcmp(o16, w16, 64) == 0, "mask expand_epi16");
        dump_u16("mask_expand16", _mm512_mask_expand_epi16(S16, K32, A16));
        j = 0;
        for (int i = 0; i < 32; i++) w16[i] = ((K32 >> i) & 1) ? a16[j++] : 0;
        _mm512_storeu_si512(o16, _mm512_maskz_expand_epi16(K32, A16));
        CHECK(memcmp(o16, w16, 64) == 0, "maskz expand_epi16");
        memcpy(w16, s16, 64); j = 0;
        for (int i = 0; i < 32; i++) if ((K32 >> i) & 1) w16[j++] = a16[i];
        _mm512_storeu_si512(o16, _mm512_mask_compress_epi16(S16, K32, A16));
        CHECK(memcmp(o16, w16, 64) == 0, "mask compress_epi16");
        dump_u16("mask_compress16", _mm512_mask_compress_epi16(S16, K32, A16));
        memset(w16, 0, 64); j = 0;
        for (int i = 0; i < 32; i++) if ((K32 >> i) & 1) w16[j++] = a16[i];
        _mm512_storeu_si512(o16, _mm512_maskz_compress_epi16(K32, A16));
        CHECK(memcmp(o16, w16, 64) == 0, "maskz compress_epi16");
    }

    /* vpermi2b / permutex2var */
    {
        __m512i B = _mm512_loadu_si512(b), IDX = _mm512_loadu_si512(idx);
        for (int i = 0; i < 64; i++) w[i] = (idx[i] & 64) ? b[idx[i] & 63] : a[idx[i] & 63];
        _mm512_storeu_si512(o, _mm512_permutex2var_epi8(A, IDX, B));
        CHECK(memcmp(o, w, 64) == 0, "permutex2var_epi8");
        dump_u8("permutex2var", _mm512_permutex2var_epi8(A, IDX, B));
        _mm512_storeu_si512(o, _mm512_mask_permutex2var_epi8(A, K, IDX, B));
        { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : a[i])) bad++; CHECK(!bad, "mask permutex2var"); }
        _mm512_storeu_si512(o, _mm512_mask2_permutex2var_epi8(A, IDX, K, B));
        { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : idx[i])) bad++; CHECK(!bad, "mask2 permutex2var"); }
        _mm512_storeu_si512(o, _mm512_maskz_permutex2var_epi8(K, A, IDX, B));
        { int bad = 0; for (int i = 0; i < 64; i++) if (o[i] != (((K >> i) & 1) ? w[i] : 0)) bad++; CHECK(!bad, "maskz permutex2var"); }
    }

    printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails != 0;
}
