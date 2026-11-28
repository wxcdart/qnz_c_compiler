/* test/jit/avx512_ext_test.c - AVX-512 min/max (signed+unsigned epi32) and
 * permutexvar (epi32/ps) with mask/maskz variants (Sprint 277).
 * Runs through the scalar emulation unless -mavx512f is given; the
 * encodings are covered by tools/verify/avx512_diff.py. */
#include <stdio.h>
#include <string.h>
#include <immintrin.h>

#ifndef __ZEROCC__
#define _mm512_broadcastss_ps(p) _mm512_set1_ps(*(p))
#define _mm512_broadcastsd_pd(p) _mm512_set1_pd(*(p))
#define _mm512_add_bcast_ps(a, p) _mm512_add_ps((a), _mm512_set1_ps(*(p)))
#define _mm512_sub_bcast_ps(a, p) _mm512_sub_ps((a), _mm512_set1_ps(*(p)))
#define _mm512_mul_bcast_ps(a, p) _mm512_mul_ps((a), _mm512_set1_ps(*(p)))
#define _mm512_div_bcast_ps(a, p) _mm512_div_ps((a), _mm512_set1_ps(*(p)))
#define _mm512_add_bcast_pd(a, p) _mm512_add_pd((a), _mm512_set1_pd(*(p)))
#define _mm512_sub_bcast_pd(a, p) _mm512_sub_pd((a), _mm512_set1_pd(*(p)))
#define _mm512_mul_bcast_pd(a, p) _mm512_mul_pd((a), _mm512_set1_pd(*(p)))
#define _mm512_div_bcast_pd(a, p) _mm512_div_pd((a), _mm512_set1_pd(*(p)))
__attribute__((target("avx512f,avx512dq,avx512cd")))
#endif
static int run_ext_tests(void) {
    int a[16] = {0, 1, -1, 2147483647, (int)0x80000000, 5, -5, 100,
                 -100, 7, 7, (int)0xFFFFFFF0, 0x7FFFFFF0, 3, -3, 42};
    int b[16] = {0, -1, 1, (int)0x80000000, 2147483647, 5, 6, -100,
                 100, 8, 6, 16, -16, (int)0x80000000, 3, 42};
    int out[16];
    unsigned int ua[16], ub[16];
    memcpy(ua, a, sizeof(a));
    memcpy(ub, b, sizeof(b));

    __m512i va = _mm512_loadu_si512((const __m512i *)a);
    __m512i vb = _mm512_loadu_si512((const __m512i *)b);

    _mm512_storeu_si512((__m512i *)out, _mm512_min_epi32(va, vb));
    for (int i = 0; i < 16; i++) {
        int e = a[i] < b[i] ? a[i] : b[i];
        if (out[i] != e) { printf("FAIL min_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)out, _mm512_max_epi32(va, vb));
    for (int i = 0; i < 16; i++) {
        int e = a[i] > b[i] ? a[i] : b[i];
        if (out[i] != e) { printf("FAIL max_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)out, _mm512_min_epu32(va, vb));
    for (int i = 0; i < 16; i++) {
        unsigned e = ua[i] < ub[i] ? ua[i] : ub[i];
        if ((unsigned)out[i] != e) { printf("FAIL min_epu32[%d] got %u expected %u\n", i, (unsigned)out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)out, _mm512_max_epu32(va, vb));
    for (int i = 0; i < 16; i++) {
        unsigned e = ua[i] > ub[i] ? ua[i] : ub[i];
        if ((unsigned)out[i] != e) { printf("FAIL max_epu32[%d] got %u expected %u\n", i, (unsigned)out[i], e); return 1; }
    }

    /* masked / zero-masked */
    __mmask16 k = 0xA5A5;
    int src[16];
    for (int i = 0; i < 16; i++) src[i] = 1000 + i;
    __m512i vsrc = _mm512_loadu_si512((const __m512i *)src);
    _mm512_storeu_si512((__m512i *)out, _mm512_mask_min_epi32(vsrc, k, va, vb));
    for (int i = 0; i < 16; i++) {
        int e = ((k >> i) & 1) ? (a[i] < b[i] ? a[i] : b[i]) : src[i];
        if (out[i] != e) { printf("FAIL mask_min_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)out, _mm512_maskz_max_epu32(k, va, vb));
    for (int i = 0; i < 16; i++) {
        unsigned e = ((k >> i) & 1) ? (ua[i] > ub[i] ? ua[i] : ub[i]) : 0u;
        if ((unsigned)out[i] != e) { printf("FAIL maskz_max_epu32[%d] got %u expected %u\n", i, (unsigned)out[i], e); return 1; }
    }

    /* permutexvar: indices use only the low 4 bits */
    int idx[16] = {15, 14, 13, 12, 0, 1, 2, 3, 16, 17, 31, 32, 7, 7, 7, 7};
    __m512i vidx = _mm512_loadu_si512((const __m512i *)idx);
    _mm512_storeu_si512((__m512i *)out, _mm512_permutexvar_epi32(vidx, va));
    for (int i = 0; i < 16; i++) {
        int e = a[idx[i] & 15];
        if (out[i] != e) { printf("FAIL permutexvar_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }
    float fa[16], fo[16];
    for (int i = 0; i < 16; i++) fa[i] = (float)i * 1.5f - 3.0f;
    __m512 vf = _mm512_loadu_ps(fa);
    _mm512_storeu_ps(fo, _mm512_permutexvar_ps(vidx, vf));
    for (int i = 0; i < 16; i++) {
        float e = fa[idx[i] & 15];
        if (fo[i] != e) { printf("FAIL permutexvar_ps[%d] got %f expected %f\n", i, fo[i], e); return 1; }
    }

    /* float min/max */
    float fb[16];
    for (int i = 0; i < 16; i++) fb[i] = (float)(15 - i) * 1.2f - 2.0f;
    __m512 vfb = _mm512_loadu_ps(fb);
    _mm512_storeu_ps(fo, _mm512_min_ps(vf, vfb));
    for (int i = 0; i < 16; i++) {
        float e = (fb[i] < fa[i]) ? fb[i] : fa[i];
        if (fo[i] != e) { printf("FAIL min_ps[%d] got %f expected %f\n", i, fo[i], e); return 1; }
    }
    _mm512_storeu_ps(fo, _mm512_max_ps(vf, vfb));
    for (int i = 0; i < 16; i++) {
        float e = (fb[i] > fa[i]) ? fb[i] : fa[i];
        if (fo[i] != e) { printf("FAIL max_ps[%d] got %f expected %f\n", i, fo[i], e); return 1; }
    }

    /* double min/max */
    double da[8], db[8], d_out[8];
    for (int i = 0; i < 8; i++) {
        da[i] = (double)i * 2.5 - 5.0;
        db[i] = (double)(7 - i) * 2.0 - 4.0;
    }
    __m512d vda = _mm512_loadu_pd(da);
    __m512d vdb = _mm512_loadu_pd(db);
    _mm512_storeu_pd(d_out, _mm512_min_pd(vda, vdb));
    for (int i = 0; i < 8; i++) {
        double e = (db[i] < da[i]) ? db[i] : da[i];
        if (d_out[i] != e) { printf("FAIL min_pd[%d] got %f expected %f\n", i, d_out[i], e); return 1; }
    }
    _mm512_storeu_pd(d_out, _mm512_max_pd(vda, vdb));
    for (int i = 0; i < 8; i++) {
        double e = (db[i] > da[i]) ? db[i] : da[i];
        if (d_out[i] != e) { printf("FAIL max_pd[%d] got %f expected %f\n", i, d_out[i], e); return 1; }
    }

    /* 64-bit integer min/max */
    long long q1[8] = {-10, 20, -30, 40, -50, 60, -70, 80};
    long long q2[8] = {15, -25, 35, -45, 55, -65, 75, -85};
    long long q_out[8];
    unsigned long long uq1[8], uq2[8];
    memcpy(uq1, q1, sizeof(q1));
    memcpy(uq2, q2, sizeof(q2));
    __m512i vq1 = _mm512_loadu_si512((const __m512i *)q1);
    __m512i vq2 = _mm512_loadu_si512((const __m512i *)q2);
    _mm512_storeu_si512((__m512i *)q_out, _mm512_min_epi64(vq1, vq2));
    for (int i = 0; i < 8; i++) {
        long long e = (q1[i] < q2[i]) ? q1[i] : q2[i];
        if (q_out[i] != e) { printf("FAIL min_epi64[%d] got %lld expected %lld\n", i, q_out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)q_out, _mm512_max_epi64(vq1, vq2));
    for (int i = 0; i < 8; i++) {
        long long e = (q1[i] > q2[i]) ? q1[i] : q2[i];
        if (q_out[i] != e) { printf("FAIL max_epi64[%d] got %lld expected %lld\n", i, q_out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)q_out, _mm512_min_epu64(vq1, vq2));
    for (int i = 0; i < 8; i++) {
        unsigned long long e = (uq1[i] < uq2[i]) ? uq1[i] : uq2[i];
        if ((unsigned long long)q_out[i] != e) { printf("FAIL min_epu64[%d] got %llu expected %llu\n", i, (unsigned long long)q_out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)q_out, _mm512_max_epu64(vq1, vq2));
    for (int i = 0; i < 8; i++) {
        unsigned long long e = (uq1[i] > uq2[i]) ? uq1[i] : uq2[i];
        if ((unsigned long long)q_out[i] != e) { printf("FAIL max_epu64[%d] got %llu expected %llu\n", i, (unsigned long long)q_out[i], e); return 1; }
    }

    /* conflict detection */
    int cd_in[16] = {1, 2, 1, 3, 2, 1, 4, 1, 5, 2, 3, 1, 6, 4, 2, 1};
    int cd_out[16];
    __m512i vcd = _mm512_loadu_si512((const __m512i *)cd_in);
    _mm512_storeu_si512((__m512i *)cd_out, _mm512_conflict_epi32(vcd));
    for (int i = 0; i < 16; i++) {
        int expected = 0;
        for (int j = 0; j < i; j++) {
            if (cd_in[j] == cd_in[i]) expected |= (1 << j);
        }
        if (cd_out[i] != expected) {
            printf("FAIL conflict_epi32[%d] got 0x%x expected 0x%x\n", i, cd_out[i], expected);
            return 1;
        }
    }

    long long cdq_in[8] = {10, 20, 10, 30, 20, 10, 40, 10};
    long long cdq_out[8];
    __m512i vcdq = _mm512_loadu_si512((const __m512i *)cdq_in);
    _mm512_storeu_si512((__m512i *)cdq_out, _mm512_conflict_epi64(vcdq));
    for (int i = 0; i < 8; i++) {
        long long expected = 0;
        for (int j = 0; j < i; j++) {
            if (cdq_in[j] == cdq_in[i]) expected |= (1LL << j);
        }
        if (cdq_out[i] != expected) {
            printf("FAIL conflict_epi64[%d] got 0x%llx expected 0x%llx\n", i, (unsigned long long)cdq_out[i], (unsigned long long)expected);
            return 1;
        }
    }

    /* expand & compress (epi32) */
    __mmask16 exp_k = 0x0F0F; /* lanes 0..3 and 8..11 active (8 elements total) */
    int exp_src[16];
    for (int i = 0; i < 16; i++) exp_src[i] = 777;
    __m512i vexp_src = _mm512_loadu_si512((const __m512i *)exp_src);
    _mm512_storeu_si512((__m512i *)out, _mm512_mask_expand_epi32(vexp_src, exp_k, va));
    int cur_idx = 0;
    for (int i = 0; i < 16; i++) {
        int e = ((exp_k >> i) & 1) ? a[cur_idx++] : 777;
        if (out[i] != e) { printf("FAIL mask_expand_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)out, _mm512_maskz_expand_epi32(exp_k, va));
    cur_idx = 0;
    for (int i = 0; i < 16; i++) {
        int e = ((exp_k >> i) & 1) ? a[cur_idx++] : 0;
        if (out[i] != e) { printf("FAIL maskz_expand_epi32[%d] got %d expected %d\n", i, out[i], e); return 1; }
    }

    _mm512_storeu_si512((__m512i *)out, _mm512_maskz_compress_epi32(exp_k, va));
    int comp_idx = 0;
    for (int i = 0; i < 16; i++) {
        if ((exp_k >> i) & 1) {
            if (out[comp_idx] != a[i]) {
                printf("FAIL maskz_compress_epi32[%d] got %d expected %d\n", comp_idx, out[comp_idx], a[i]);
                return 1;
            }
            comp_idx++;
        }
    }
    while (comp_idx < 16) {
        if (out[comp_idx] != 0) {
            printf("FAIL maskz_compress_epi32 trailing[%d] got %d expected 0\n", comp_idx, out[comp_idx]);
            return 1;
        }
        comp_idx++;
    }

    /* expand & compress (epi64) */
    __mmask8 exp_k8 = 0x55; /* alternating lanes 0, 2, 4, 6 active (4 elements total) */
    _mm512_storeu_si512((__m512i *)q_out, _mm512_maskz_expand_epi64(exp_k8, vq1));
    cur_idx = 0;
    for (int i = 0; i < 8; i++) {
        long long e = ((exp_k8 >> i) & 1) ? q1[cur_idx++] : 0LL;
        if (q_out[i] != e) { printf("FAIL maskz_expand_epi64[%d] got %lld expected %lld\n", i, q_out[i], e); return 1; }
    }
    _mm512_storeu_si512((__m512i *)q_out, _mm512_maskz_compress_epi64(exp_k8, vq1));
    comp_idx = 0;
    for (int i = 0; i < 8; i++) {
        if ((exp_k8 >> i) & 1) {
            if (q_out[comp_idx] != q1[i]) {
                printf("FAIL maskz_compress_epi64[%d] got %lld expected %lld\n", comp_idx, q_out[comp_idx], q1[i]);
                return 1;
            }
            comp_idx++;
        }
    }
    while (comp_idx < 8) {
        if (q_out[comp_idx] != 0) {
            printf("FAIL maskz_compress_epi64 trailing[%d] got %lld expected 0\n", comp_idx, q_out[comp_idx]);
            return 1;
        }
        comp_idx++;
    }

    /* gather & scatter tests (Sprint 280) */
    float table_f[32];
    int table_i[32];
    double table_d[16];
    long long table_q[16];
    for (int i = 0; i < 32; i++) {
        table_f[i] = (float)i * 3.14f;
        table_i[i] = 100 + i * 7;
    }
    for (int i = 0; i < 16; i++) {
        table_d[i] = (double)i * 2.718;
        table_q[i] = 1000LL + (long long)i * 123LL;
    }

    int g_idx32[16] = {5, 3, 0, 7, 12, 15, 2, 8, 1, 4, 6, 9, 11, 14, 10, 13};
    __m512i vg_idx32 = _mm512_loadu_si512((const __m512i *)g_idx32);

    /* i32gather_ps */
    __m512 vg_fps = _mm512_i32gather_ps(vg_idx32, table_f, 4);
    _mm512_storeu_ps(fo, vg_fps);
    for (int i = 0; i < 16; i++) {
        float expected = table_f[g_idx32[i]];
        if (fo[i] != expected) {
            printf("FAIL i32gather_ps[%d] got %f expected %f\n", i, fo[i], expected);
            return 1;
        }
    }

    /* i32gather_epi32 */
    __m512i vg_i32 = _mm512_i32gather_epi32(vg_idx32, table_i, 4);
    _mm512_storeu_si512((__m512i *)out, vg_i32);
    for (int i = 0; i < 16; i++) {
        int expected = table_i[g_idx32[i]];
        if (out[i] != expected) {
            printf("FAIL i32gather_epi32[%d] got %d expected %d\n", i, out[i], expected);
            return 1;
        }
    }

    /* mask_i32gather_ps */
    __mmask16 g_mask16 = 0x0F0F;
    __m512 vg_src_f = _mm512_set1_ps(-999.0f);
    __m512 vg_fps_m = _mm512_mask_i32gather_ps(vg_src_f, g_mask16, vg_idx32, table_f, 4);
    _mm512_storeu_ps(fo, vg_fps_m);
    for (int i = 0; i < 16; i++) {
        float expected = ((g_mask16 >> i) & 1) ? table_f[g_idx32[i]] : -999.0f;
        if (fo[i] != expected) {
            printf("FAIL mask_i32gather_ps[%d] got %f expected %f\n", i, fo[i], expected);
            return 1;
        }
    }

    /* i64gather_pd & i64gather_epi64 */
    long long g_idx64[8] = {7, 2, 5, 1, 0, 6, 3, 4};
    __m512i vg_idx64 = _mm512_loadu_si512((const __m512i *)g_idx64);
    __m512d vg_fpd = _mm512_i64gather_pd(vg_idx64, table_d, 8);
    _mm512_storeu_pd(d_out, vg_fpd);
    for (int i = 0; i < 8; i++) {
        double expected = table_d[g_idx64[i]];
        if (d_out[i] != expected) {
            printf("FAIL i64gather_pd[%d] got %f expected %f\n", i, d_out[i], expected);
            return 1;
        }
    }

    __m512i vg_i64 = _mm512_i64gather_epi64(vg_idx64, table_q, 8);
    _mm512_storeu_si512((__m512i *)q_out, vg_i64);
    for (int i = 0; i < 8; i++) {
        long long expected = table_q[g_idx64[i]];
        if (q_out[i] != expected) {
            printf("FAIL i64gather_epi64[%d] got %lld expected %lld\n", i, q_out[i], expected);
            return 1;
        }
    }

    /* scatter tests */
    float target_f[32];
    int target_i[32];
    double target_d[16];
    long long target_q[16];
    memset(target_f, 0, sizeof(target_f));
    memset(target_i, 0, sizeof(target_i));
    memset(target_d, 0, sizeof(target_d));
    memset(target_q, 0, sizeof(target_q));

    _mm512_i32scatter_ps(target_f, vg_idx32, vg_fps, 4);
    for (int i = 0; i < 16; i++) {
        if (target_f[g_idx32[i]] != table_f[g_idx32[i]]) {
            printf("FAIL i32scatter_ps[%d] got %f expected %f\n", i, target_f[g_idx32[i]], table_f[g_idx32[i]]);
            return 1;
        }
    }

    _mm512_i32scatter_epi32(target_i, vg_idx32, vg_i32, 4);
    for (int i = 0; i < 16; i++) {
        if (target_i[g_idx32[i]] != table_i[g_idx32[i]]) {
            printf("FAIL i32scatter_epi32[%d] got %d expected %d\n", i, target_i[g_idx32[i]], table_i[g_idx32[i]]);
            return 1;
        }
    }

    _mm512_i64scatter_pd(target_d, vg_idx64, vg_fpd, 8);
    for (int i = 0; i < 8; i++) {
        if (target_d[g_idx64[i]] != table_d[g_idx64[i]]) {
            printf("FAIL i64scatter_pd[%d] got %f expected %f\n", i, target_d[g_idx64[i]], table_d[g_idx64[i]]);
            return 1;
        }
    }

    _mm512_i64scatter_epi64(target_q, vg_idx64, vg_i64, 8);
    for (int i = 0; i < 8; i++) {
        if (target_q[g_idx64[i]] != table_q[g_idx64[i]]) {
            printf("FAIL i64scatter_epi64[%d] got %lld expected %lld\n", i, target_q[g_idx64[i]], table_q[g_idx64[i]]);
            return 1;
        }
    }

    /* Broadcast & Rounding (Sprint 281) */
    float bcast_f = 42.5f;
    double bcast_d = 84.25;
    float bcast_f_out[16];
    double bcast_d_out[8];
    _mm512_storeu_ps(bcast_f_out, _mm512_broadcastss_ps(&bcast_f));
    for (int i = 0; i < 16; i++) {
        if (bcast_f_out[i] != bcast_f) {
            printf("FAIL broadcastss_ps[%d] got %f expected %f\n", i, bcast_f_out[i], bcast_f);
            return 1;
        }
    }
    _mm512_storeu_pd(bcast_d_out, _mm512_broadcastsd_pd(&bcast_d));
    for (int i = 0; i < 8; i++) {
        if (bcast_d_out[i] != bcast_d) {
            printf("FAIL broadcastsd_pd[%d] got %f expected %f\n", i, bcast_d_out[i], bcast_d);
            return 1;
        }
    }

    /* Rounding arithmetic */
    __m512 r_fa = _mm512_broadcastss_ps(&bcast_f);
    float bcast_f2 = 1.25f;
    __m512 r_fb = _mm512_broadcastss_ps(&bcast_f2);
    _mm512_storeu_ps(bcast_f_out, _mm512_add_round_ps(r_fa, r_fb, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC));
    if (bcast_f_out[0] != 43.75f) { printf("FAIL add_round_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_sub_round_ps(r_fa, r_fb, _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC));
    if (bcast_f_out[0] != 41.25f) { printf("FAIL sub_round_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_mul_round_ps(r_fa, r_fb, _MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC));
    if (bcast_f_out[0] != 53.125f) { printf("FAIL mul_round_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_div_round_ps(r_fa, r_fb, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC));
    if (bcast_f_out[0] != 34.0f) { printf("FAIL div_round_ps got %f\n", bcast_f_out[0]); return 1; }

    /* Double rounding */
    __m512d r_da = _mm512_broadcastsd_pd(&bcast_d);
    double bcast_d2 = 2.0;
    __m512d r_db = _mm512_broadcastsd_pd(&bcast_d2);
    _mm512_storeu_pd(bcast_d_out, _mm512_add_round_pd(r_da, r_db, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC));
    if (bcast_d_out[0] != 86.25) { printf("FAIL add_round_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_sub_round_pd(r_da, r_db, _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC));
    if (bcast_d_out[0] != 82.25) { printf("FAIL sub_round_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_mul_round_pd(r_da, r_db, _MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC));
    if (bcast_d_out[0] != 168.5) { printf("FAIL mul_round_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_div_round_pd(r_da, r_db, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC));
    if (bcast_d_out[0] != 42.125) { printf("FAIL div_round_pd got %f\n", bcast_d_out[0]); return 1; }

    /* Embedded broadcast arithmetic */
    _mm512_storeu_ps(bcast_f_out, _mm512_add_bcast_ps(r_fa, &bcast_f2));
    if (bcast_f_out[0] != 43.75f) { printf("FAIL add_bcast_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_sub_bcast_ps(r_fa, &bcast_f2));
    if (bcast_f_out[0] != 41.25f) { printf("FAIL sub_bcast_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_mul_bcast_ps(r_fa, &bcast_f2));
    if (bcast_f_out[0] != 53.125f) { printf("FAIL mul_bcast_ps got %f\n", bcast_f_out[0]); return 1; }
    _mm512_storeu_ps(bcast_f_out, _mm512_div_bcast_ps(r_fa, &bcast_f2));
    if (bcast_f_out[0] != 34.0f) { printf("FAIL div_bcast_ps got %f\n", bcast_f_out[0]); return 1; }

    _mm512_storeu_pd(bcast_d_out, _mm512_add_bcast_pd(r_da, &bcast_d2));
    if (bcast_d_out[0] != 86.25) { printf("FAIL add_bcast_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_sub_bcast_pd(r_da, &bcast_d2));
    if (bcast_d_out[0] != 82.25) { printf("FAIL sub_bcast_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_mul_bcast_pd(r_da, &bcast_d2));
    if (bcast_d_out[0] != 168.5) { printf("FAIL mul_bcast_pd got %f\n", bcast_d_out[0]); return 1; }
    _mm512_storeu_pd(bcast_d_out, _mm512_div_bcast_pd(r_da, &bcast_d2));
    if (bcast_d_out[0] != 42.125) { printf("FAIL div_bcast_pd got %f\n", bcast_d_out[0]); return 1; }

    printf("AVX-512 ext (min/max/permutexvar/conflict/expand/compress/gather/scatter/bcast/round) OK\n");
    return 0;
}

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f")) {
        printf("AVX-512 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    return run_ext_tests();
}
