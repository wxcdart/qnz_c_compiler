/* Vector-length-agnostic SVE execution test: run under qemu-user at several
 * vector lengths (128/256/512 bit). Self-checking against scalar models. */
#include <arm_sve.h>
#include <stdint.h>
#include <stdio.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define N 37

static void t_loops(void) {
    int32_t a[N], b[N], o[N]; float fa[N], fb[N], fo[N]; double da[N], db[N], dout[N];
    for (int i = 0; i < N; i++) { a[i] = i * 3 - 20; b[i] = 100 - i; fa[i] = (float)i * 0.5f; fb[i] = 2.f; da[i] = i * 0.25; db[i] = 4.0; }
    for (int i = 0; i < N; i++) o[i] = -999;
    for (int64_t i = 0; i < N; i += svcntw()) {
        svbool_t pg = svwhilelt_b32((int32_t)i, N);
        svint32_t x = svld1_s32(pg, a + i), y = svld1_s32(pg, b + i);
        svst1_s32(pg, o + i, svadd_s32_z(pg, svmul_s32_z(pg, x, y), y));
    }
    for (int i = 0; i < N; i++) CHECK(o[i] == a[i] * b[i] + b[i]);
    for (int64_t i = 0; i < N; i += svcntw()) {
        svbool_t pg = svwhilelt_b32((int32_t)i, N);
        svfloat32_t x = svld1_f32(pg, fa + i), y = svld1_f32(pg, fb + i);
        svst1_f32(pg, fo + i, svdiv_f32_z(pg, svsub_f32_z(pg, svmul_f32_z(pg, x, y), y), y));
    }
    for (int i = 0; i < N; i++) { float e = fa[i] * fb[i]; e = e - fb[i]; e = e / fb[i]; CHECK(fo[i] == e); }
    for (int64_t i = 0; i < N; i += svcntd()) {
        svbool_t pg = svwhilelt_b64((int64_t)i, (int64_t)N);
        svst1_f64(pg, dout + i, svadd_f64_z(pg, svld1_f64(pg, da + i), svld1_f64(pg, db + i)));
    }
    for (int i = 0; i < N; i++) CHECK(dout[i] == da[i] + db[i]);
}
static void t_counts(void) {
    CHECK(svcntb() == svcnth() * 2 && svcnth() == svcntw() * 2 && svcntw() == svcntd() * 2);
    CHECK(svcntb() == 16 || svcntb() == 32 || svcntb() == 64);
    /* partial predicate: only the first 3 s32 lanes are active */
    int32_t a[64], o[64];
    for (int i = 0; i < 64; i++) { a[i] = i + 1; o[i] = 7; }
    svbool_t pg = svwhilelt_b32(0, 3);
    svst1_s32(pg, o, svld1_s32(pg, a));
    for (int i = 0; i < 64; i++) CHECK(o[i] == (i < 3 && i < (int)svcntw() ? a[i] : 7));
    /* merging (_m) keeps the first operand in inactive lanes, zeroing (_z) gives 0 */
    svbool_t all = svptrue_b32();
    int32_t one[64];
    for (int i = 0; i < 64; i++) one[i] = 1;
    svint32_t x = svld1_s32(all, a), y = svdup_n_s32(1000);
    svbool_t two = svwhilelt_b32(0, 2);
    svst1_s32(all, o, svadd_s32_m(two, x, y));
    for (int i = 0; i < (int)svcntw(); i++) CHECK(o[i] == (i < 2 ? a[i] + 1000 : a[i]));
    svst1_s32(all, o, svadd_s32_z(two, x, y));
    for (int i = 0; i < (int)svcntw(); i++) CHECK(o[i] == (i < 2 ? a[i] + 1000 : 0));
    svst1_s32(all, o, svmul_s32_m(two, x, y));
    for (int i = 0; i < (int)svcntw(); i++) CHECK(o[i] == (i < 2 ? a[i] * 1000 : a[i]));
}
static void t_reduce(void) {
    int32_t a[64]; float f[64];
    for (int i = 0; i < 64; i++) { a[i] = i + 1; f[i] = (float)(i + 1); }
    for (int n = 0; n <= (int)svcntw(); n++) {
        svbool_t pg = svwhilelt_b32(0, n);
        int32_t e = 0; for (int i = 0; i < n; i++) e += a[i];
        CHECK(svaddv_s32(pg, svld1_s32(pg, a)) == e);
        CHECK(svaddv_f32(pg, svld1_f32(pg, f)) == (float)e);
    }
    /* full-vector sum over a long array via accumulator */
    int32_t buf[200], tot = 0;
    for (int i = 0; i < 200; i++) { buf[i] = i ^ 5; tot += buf[i]; }
    svint32_t acc = svdup_n_s32(0);
    for (int64_t i = 0; i < 200; i += svcntw()) {
        svbool_t pg = svwhilelt_b32((int32_t)i, 200);
        acc = svadd_s32_m(pg, acc, svld1_s32(pg, buf + i));
    }
    CHECK(svaddv_s32(svptrue_b32(), acc) == tot);
}
static void t_cmp_sat(void) {
    int32_t a[64], b[64], o[64];
    for (int i = 0; i < 64; i++) { a[i] = i; b[i] = 10; o[i] = 0; }
    svbool_t all = svptrue_b32();
    svbool_t gt = svcmpgt_s32(all, svld1_s32(all, a), svld1_s32(all, b));
    svst1_s32(all, o, svdup_n_s32(1));           /* baseline */
    svst1_s32(gt, o, svdup_n_s32(5));            /* only lanes with a > 10 */
    for (int i = 0; i < (int)svcntw(); i++) CHECK(o[i] == (a[i] > b[i] ? 5 : 1));
    svbool_t eq = svcmpeq_s32(all, svld1_s32(all, a), svdup_n_s32(2));
    svst1_s32(all, o, svdup_n_s32(0)); svst1_s32(eq, o, svdup_n_s32(9));
    for (int i = 0; i < (int)svcntw(); i++) CHECK(o[i] == (i == 2 ? 9 : 0));
    int32_t big[64], r[64];
    for (int i = 0; i < 64; i++) big[i] = (i & 1) ? 2000000000 : -2000000000;
    svint32_t v = svld1_s32(all, big);
    svst1_s32(all, r, svqadd_s32(v, v));
    for (int i = 0; i < (int)svcntw(); i++) CHECK(r[i] == ((i & 1) ? 2147483647 : (int32_t)(-2147483647 - 1)));
}
static void t_small_elems(void) {
    int8_t a[128], o8[128]; int16_t h[64], o16[64];
    for (int i = 0; i < 128; i++) { a[i] = (int8_t)(i - 60); o8[i] = 0; }
    for (int i = 0; i < 64; i++) { h[i] = (int16_t)(i * 300); o16[i] = 0; }
    svbool_t p8 = svwhilelt_b8(0, 21), p16 = svwhilelt_b16(0, 9);
    svst1_s8(p8, o8, svld1_s8(p8, a));
    for (int i = 0; i < 128; i++) CHECK(o8[i] == (i < 21 && i < (int)svcntb() ? a[i] : 0));
    svst1_s16(p16, o16, svld1_s16(p16, h));
    for (int i = 0; i < 64; i++) CHECK(o16[i] == (i < 9 && i < (int)svcnth() ? h[i] : 0));
    svst1_s8(svptrue_b8(), o8, svdup_n_s8(-3));
    for (int i = 0; i < (int)svcntb(); i++) CHECK(o8[i] == -3);
    int64_t q[32], oq[32];
    for (int i = 0; i < 32; i++) { q[i] = (int64_t)i << 33; oq[i] = 0; }
    svbool_t p64 = svwhilelt_b64(0, 3);
    svst1_s64(p64, oq, svadd_s64_z(p64, svld1_s64(p64, q), svdup_n_s64(1)));
    for (int i = 0; i < 32; i++) CHECK(oq[i] == (i < 3 && i < (int)svcntd() ? q[i] + 1 : 0));
}
int main(void) {
    t_loops(); t_counts(); t_reduce(); t_cmp_sat(); t_small_elems();
    printf(fails ? "SVE: %d failures\n" : "SVE: all ok\n", fails);
    return fails != 0;
}
