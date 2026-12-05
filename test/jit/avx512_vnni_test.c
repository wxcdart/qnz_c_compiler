/* test/jit/avx512_vnni_test.c - AVX512-VNNI dot products (vpdpbusd[s],
 * vpdpwssd[s]) and AVX512-VPOPCNTDQ (vpopcntd/q), plain/mask/maskz forms.
 * Every lane is checked against a scalar model; output is diffed against gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f,avx512dq,avx512cd,avx512vnni,avx512vpopcntdq")
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <immintrin.h>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)
static void dump_i32(const char *n, __m512i v) { int32_t o[16]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 16; i++) printf(" %d", o[i]); printf("\n"); }
static void dump_i64(const char *n, __m512i v) { int64_t o[8]; _mm512_storeu_si512(o, v); printf("%s:", n); for (int i = 0; i < 8; i++) printf(" %lld", (long long)o[i]); printf("\n"); }

static int32_t sat32(int64_t t) { return t > INT32_MAX ? INT32_MAX : (t < INT32_MIN ? INT32_MIN : (int32_t)t); }

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512cd") || !__builtin_cpu_supports("avx512vnni") || !__builtin_cpu_supports("avx512vpopcntdq")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    uint8_t ua[64]; int8_t sb[64]; int16_t wa[32], wb[32];
    int32_t acc[16], big[16], r[16], m[16];
    uint32_t pd[16]; uint64_t pq[8], rq[8];
    for (int i = 0; i < 64; i++) { ua[i] = (uint8_t)(i * 37 + 200); sb[i] = (int8_t)(i * 29 - 100); }
    for (int i = 0; i < 32; i++) { wa[i] = (int16_t)(i * 4001 - 20000); wb[i] = (int16_t)(32767 - i * 2047); }
    for (int i = 0; i < 16; i++) {
        acc[i] = (i - 8) * 100003;
        big[i] = (i & 1) ? 2147483000 : -2147483000;
        pd[i] = (uint32_t)(i * 0x01010101u) ^ (uint32_t)(i << 28);
    }
    for (int i = 0; i < 8; i++) pq[i] = ((uint64_t)i * 0x0123456789ABCDEFULL) ^ ((uint64_t)(i == 3) << 63) ^ (i == 5 ? ~0ULL : 0);
    pd[2] = 0; pd[3] = 0xFFFFFFFFu; pq[0] = 0;

    __m512i UA = _mm512_loadu_si512(ua), SB = _mm512_loadu_si512(sb);
    __m512i WA = _mm512_loadu_si512(wa), WB = _mm512_loadu_si512(wb);
    __m512i ACC = _mm512_loadu_si512(acc), BIG = _mm512_loadu_si512(big);
    __mmask16 K = 0xA5C3;

    /* vpdpbusd / vpdpbusds */
    int32_t want[16], wants[16], wantbig[16];
    for (int i = 0; i < 16; i++) {
        int64_t t = 0;
        for (int j = 0; j < 4; j++) t += (int64_t)ua[4 * i + j] * sb[4 * i + j];
        want[i] = (int32_t)((uint32_t)acc[i] + (uint32_t)t);
        wants[i] = sat32((int64_t)acc[i] + t);
        wantbig[i] = sat32((int64_t)big[i] + t);
    }
    __m512i R = _mm512_dpbusd_epi32(ACC, UA, SB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, want, sizeof r) == 0, "dpbusd"); dump_i32("dpbusd", R);
    R = _mm512_dpbusds_epi32(ACC, UA, SB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, wants, sizeof r) == 0, "dpbusds"); dump_i32("dpbusds", R);
    R = _mm512_dpbusds_epi32(BIG, UA, SB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, wantbig, sizeof r) == 0, "dpbusds saturate"); dump_i32("dpbusds_sat", R);
    R = _mm512_mask_dpbusd_epi32(ACC, K, UA, SB); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = ((K >> i) & 1) ? want[i] : acc[i];
    CHECK(memcmp(r, m, sizeof r) == 0, "mask dpbusd"); dump_i32("mask_dpbusd", R);
    R = _mm512_maskz_dpbusd_epi32(K, ACC, UA, SB); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = ((K >> i) & 1) ? want[i] : 0;
    CHECK(memcmp(r, m, sizeof r) == 0, "maskz dpbusd"); dump_i32("maskz_dpbusd", R);

    /* vpdpwssd / vpdpwssds */
    for (int i = 0; i < 16; i++) {
        int64_t t = (int64_t)wa[2 * i] * wb[2 * i] + (int64_t)wa[2 * i + 1] * wb[2 * i + 1];
        want[i] = (int32_t)((uint32_t)acc[i] + (uint32_t)t);
        wants[i] = sat32((int64_t)acc[i] + t);
        wantbig[i] = sat32((int64_t)big[i] + t);
    }
    R = _mm512_dpwssd_epi32(ACC, WA, WB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, want, sizeof r) == 0, "dpwssd"); dump_i32("dpwssd", R);
    R = _mm512_dpwssds_epi32(ACC, WA, WB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, wants, sizeof r) == 0, "dpwssds"); dump_i32("dpwssds", R);
    R = _mm512_dpwssds_epi32(BIG, WA, WB); _mm512_storeu_si512(r, R);
    CHECK(memcmp(r, wantbig, sizeof r) == 0, "dpwssds saturate"); dump_i32("dpwssds_sat", R);
    R = _mm512_mask_dpwssds_epi32(ACC, K, WA, WB); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = ((K >> i) & 1) ? wants[i] : acc[i];
    (void)m; /* wants was overwritten for BIG compare above; recompute */
    for (int i = 0; i < 16; i++) {
        int64_t t = (int64_t)wa[2 * i] * wb[2 * i] + (int64_t)wa[2 * i + 1] * wb[2 * i + 1];
        m[i] = ((K >> i) & 1) ? sat32((int64_t)acc[i] + t) : acc[i];
    }
    CHECK(memcmp(r, m, sizeof r) == 0, "mask dpwssds"); dump_i32("mask_dpwssds", R);
    R = _mm512_maskz_dpwssd_epi32(K, ACC, WA, WB); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) {
        int64_t t = (int64_t)wa[2 * i] * wb[2 * i] + (int64_t)wa[2 * i + 1] * wb[2 * i + 1];
        m[i] = ((K >> i) & 1) ? (int32_t)((uint32_t)acc[i] + (uint32_t)t) : 0;
    }
    CHECK(memcmp(r, m, sizeof r) == 0, "maskz dpwssd"); dump_i32("maskz_dpwssd", R);

    /* vpopcntd / vpopcntq */
    __m512i PD = _mm512_loadu_si512(pd), PQ = _mm512_loadu_si512(pq);
    R = _mm512_popcnt_epi32(PD); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = __builtin_popcount(pd[i]);
    CHECK(memcmp(r, m, sizeof r) == 0, "popcnt32"); dump_i32("popcnt32", R);
    R = _mm512_mask_popcnt_epi32(ACC, K, PD); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = ((K >> i) & 1) ? __builtin_popcount(pd[i]) : acc[i];
    CHECK(memcmp(r, m, sizeof r) == 0, "mask popcnt32"); dump_i32("mask_popcnt32", R);
    R = _mm512_maskz_popcnt_epi32(K, PD); _mm512_storeu_si512(r, R);
    for (int i = 0; i < 16; i++) m[i] = ((K >> i) & 1) ? __builtin_popcount(pd[i]) : 0;
    CHECK(memcmp(r, m, sizeof r) == 0, "maskz popcnt32"); dump_i32("maskz_popcnt32", R);
    R = _mm512_popcnt_epi64(PQ); _mm512_storeu_si512(rq, R);
    uint64_t wq[8];
    for (int i = 0; i < 8; i++) wq[i] = (uint64_t)__builtin_popcountll(pq[i]);
    CHECK(memcmp(rq, wq, sizeof rq) == 0, "popcnt64"); dump_i64("popcnt64", R);
    __mmask8 K8 = 0x6B;
    R = _mm512_mask_popcnt_epi64(PQ, K8, PQ); _mm512_storeu_si512(rq, R);
    for (int i = 0; i < 8; i++) wq[i] = ((K8 >> i) & 1) ? (uint64_t)__builtin_popcountll(pq[i]) : pq[i];
    CHECK(memcmp(rq, wq, sizeof rq) == 0, "mask popcnt64"); dump_i64("mask_popcnt64", R);
    R = _mm512_maskz_popcnt_epi64(K8, PQ); _mm512_storeu_si512(rq, R);
    for (int i = 0; i < 8; i++) wq[i] = ((K8 >> i) & 1) ? (uint64_t)__builtin_popcountll(pq[i]) : 0;
    CHECK(memcmp(rq, wq, sizeof rq) == 0, "maskz popcnt64"); dump_i64("maskz_popcnt64", R);

    if (fails) { printf("avx512_vnni_test: %d failure(s)\n", fails); return 1; }
    printf("avx512_vnni_test: OK\n");
    return 0;
}
