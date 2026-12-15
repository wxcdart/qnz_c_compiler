/* Sprint 580: SVE core math (shifts, min/max, mla/mls/mad/msb, abs/neg,
 * cls/clz/cnt, mulh, rev). VL-agnostic: lane counts from svcnt*, predicates
 * from svwhilelt, checks cover active lanes plus _z/_m inactive lanes.
 * Runs in emulation (fixed 512-bit) and -msve hardware modes at VL
 * 128/256/512. Edge cases oracle-checked against aarch64 gcc ACLE:
 * shift >= width, float min/max NaN propagation vs maxnm/minnm, -0/+0. */
#include <arm_sve.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static int32_t a32[64], b32[64], o32[64];
static uint32_t u32a[64], u32o[64];
static int64_t a64[64], o64[64];
static uint64_t u64o[64];
static int8_t a8[64], o8[64];
static uint16_t a16[64], o16[64];
static double af[64], of[64];
static float aff[64], off[64];

int main(void) {
    uint64_t nw = svcntw(), nd = svcntd();
    for (int i = 0; i < 64; i++) {
        a32[i] = i - 3; b32[i] = 2 * i + 1; o32[i] = -777;
        u32a[i] = (uint32_t)(0xFFFFFFF0u + (uint32_t)i); u32o[i] = 0;
        a64[i] = i * 100 - 50; o64[i] = -1; u64o[i] = 0;
        a8[i] = (int8_t)(i * 7 - 20); o8[i] = 0;
        a16[i] = (uint16_t)(i * 300); o16[i] = 0;
        af[i] = i * 0.5 - 2.0; of[i] = -99.0;
        aff[i] = (float)i - 1.5f; off[i] = -99.0f;
    }
    svbool_t pg4 = svwhilelt_b32(0, 4);
    svbool_t pgall32 = svptrue_b32();
    svint32_t va = svld1_s32(pgall32, a32);
    svint32_t vb = svld1_s32(pgall32, b32);

    /* shifts: vector, _n, wide, _z/_m/_x, shift >= width */
    svst1_s32(pgall32, o32, svlsl_s32_z(pg4, va, svdup_n_u32(2)));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] << 2 : 0));
    svst1_s32(pgall32, o32, svlsl_n_s32_m(pg4, va, 1));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] << 1 : a32[i]));
    svst1_s32(pg4, o32, svasr_n_s32_x(pg4, svdup_n_s32(-64), 3));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == -8);
    svst1_u32(pgall32, u32o, svlsr_u32_z(pg4, svld1_u32(pgall32, u32a), svdup_n_u32(4)));
    for (uint64_t i = 0; i < nw; i++) CHECK(u32o[i] == (i < 4 ? u32a[i] >> 4 : 0u));
    svst1_s32(pg4, o32, svlsl_s32_z(pg4, svdup_n_s32(1), svdup_n_u32(40)));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == 0);
    svst1_u32(pg4, u32o, svlsr_n_u32_z(pg4, svdup_n_u32(0x80000000u), 40));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 0u);
    svst1_s32(pg4, o32, svasr_n_s32_z(pg4, svdup_n_s32(-16), 40));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == -1);
    svst1_s32(pg4, o32, svasr_n_s32_z(pg4, svdup_n_s32(16), 40));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == 0);
    svst1_s8(svptrue_b8(), o8, svlsl_wide_s8_z(svwhilelt_b8(0, 5),
              svld1_s8(svptrue_b8(), a8), svdup_n_u64(1)));
    for (int i = 0; i < 5; i++) CHECK(o8[i] == (int8_t)(a8[i] << 1));
    CHECK(o8[5] == 0);
    svst1_u16(svptrue_b16(), o16, svlsr_wide_n_u16_z(svwhilelt_b16(0, 6),
              svld1_u16(svptrue_b16(), a16), 2));
    for (int i = 0; i < 6; i++) CHECK(o16[i] == (uint16_t)(a16[i] >> 2));
    svst1_s64(svptrue_b64(), o64, svasr_n_s64_z(svwhilelt_b64(0, 3),
              svld1_s64(svptrue_b64(), a64), 2));
    for (uint64_t i = 0; i < nd; i++) CHECK(o64[i] == (i < 3 ? a64[i] >> 2 : 0));
    svst1_s32(pg4, o32, svasr_wide_n_s32_z(pg4, svdup_n_s32(-64), 100));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == -1);

    /* min/max signed, unsigned, float, _n, _m inactive */
    svst1_s32(pgall32, o32, svmax_s32_z(pg4, va, vb));
    for (uint64_t i = 0; i < nw; i++)
        CHECK(o32[i] == (i < 4 ? (a32[i] > b32[i] ? a32[i] : b32[i]) : 0));
    svst1_s32(pgall32, o32, svmin_n_s32_m(pg4, va, -2));
    for (uint64_t i = 0; i < nw; i++)
        CHECK(o32[i] == (i < 4 ? (a32[i] < -2 ? a32[i] : -2) : a32[i]));
    svst1_u32(pgall32, u32o, svmax_n_u32_z(pg4, svld1_u32(pgall32, u32a), 0xFFFFFFF5u));
    for (uint64_t i = 0; i < nw; i++)
        CHECK(u32o[i] == (i < 4 ? 0xFFFFFFF5u : 0u));
    svst1_f32(pgall32, off, svmin_f32_z(pg4, svld1_f32(pgall32, aff), svdup_n_f32(0.5f)));
    for (uint64_t i = 0; i < nw; i++)
        CHECK(off[i] == (i < 4 ? (aff[i] < 0.5f ? aff[i] : 0.5f) : 0.0f));
    svst1_f64(svptrue_b64(), of, svmax_n_f64_m(svwhilelt_b64(0, 3),
              svld1_f64(svptrue_b64(), af), -1.0));
    for (uint64_t i = 0; i < nd; i++)
        CHECK(of[i] == (i < 3 ? (af[i] > -1.0 ? af[i] : -1.0) : af[i]));
    /* NaN: fmax/fmin propagate, fmaxnm/fminnm return the number */
    float nanf = 0.0f / 0.0f;
    svst1_f32(pg4, off, svmax_f32_z(pg4, svdup_n_f32(nanf), svdup_n_f32(1.5f)));
    for (int i = 0; i < 4; i++) CHECK(off[i] != off[i]);
    svst1_f32(pg4, off, svmax_f32_z(pg4, svdup_n_f32(1.5f), svdup_n_f32(nanf)));
    for (int i = 0; i < 4; i++) CHECK(off[i] != off[i]);
    svst1_f32(pg4, off, svminnm_f32_z(pg4, svdup_n_f32(1.5f), svdup_n_f32(nanf)));
    for (int i = 0; i < 4; i++) CHECK(off[i] == 1.5f);
    svst1_f32(pg4, off, svmaxnm_n_f32_z(pg4, svdup_n_f32(nanf), 2.5f));
    for (int i = 0; i < 4; i++) CHECK(off[i] == 2.5f);
    svst1_f32(pg4, off, svmax_f32_z(pg4, svdup_n_f32(-0.0f), svdup_n_f32(0.0f)));
    for (int i = 0; i < 4; i++) CHECK(fbits(off[i]) == 0u);
    svst1_f32(pg4, off, svmin_f32_z(pg4, svdup_n_f32(-0.0f), svdup_n_f32(0.0f)));
    for (int i = 0; i < 4; i++) CHECK(fbits(off[i]) == 0x80000000u);

    /* mla/mls/mad/msb, _n, lane, _m inactive (mad keeps op1) */
    svst1_s32(pgall32, o32, svmla_s32_z(pg4, va, vb, svdup_n_s32(3)));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] + b32[i] * 3 : 0));
    svst1_s32(pgall32, o32, svmls_n_s32_m(pg4, va, vb, 2));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] - b32[i] * 2 : a32[i]));
    svst1_s32(pgall32, o32, svmad_s32_z(pg4, va, vb, svdup_n_s32(10)));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] * b32[i] + 10 : 0));
    svst1_s32(pgall32, o32, svmsb_n_s32_m(pg4, va, vb, 10));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? 10 - a32[i] * b32[i] : a32[i]));
    svst1_s32(pg4, o32, svmla_lane_s32(va, vb, svdup_n_s32(5), 0));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == a32[i] + b32[i] * 5);
    svst1_f32(pgall32, off, svmla_f32_z(pg4, svld1_f32(pgall32, aff),
              svdup_n_f32(2.0f), svdup_n_f32(0.5f)));
    for (uint64_t i = 0; i < nw; i++) CHECK(off[i] == (i < 4 ? aff[i] + 1.0f : 0.0f));
    svst1_f64(svptrue_b64(), of, svmad_n_f64_z(svwhilelt_b64(0, 3),
              svld1_f64(svptrue_b64(), af), svdup_n_f64(2.0), 1.0));
    for (uint64_t i = 0; i < nd; i++) CHECK(of[i] == (i < 3 ? af[i] * 2.0 + 1.0 : 0.0));
    svst1_s8(svptrue_b8(), o8, svmla_n_s8_z(svwhilelt_b8(0, 5),
              svld1_s8(svptrue_b8(), a8), svdup_n_s8(2), 3));
    for (int i = 0; i < 5; i++) CHECK(o8[i] == (int8_t)(a8[i] + 6));

    /* abs/neg/cls/clz/cnt */
    svst1_s32(pgall32, o32, svabs_s32_z(pg4, va));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? (a32[i] < 0 ? -a32[i] : a32[i]) : 0));
    svst1_s32(pgall32, o32, svneg_s32_m(pg4, va));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? -a32[i] : a32[i]));
    svst1_f32(pg4, off, svabs_f32_z(pg4, svdup_n_f32(-1.5f)));
    for (int i = 0; i < 4; i++) CHECK(off[i] == 1.5f);
    svst1_f64(svwhilelt_b64(0, 2), of, svneg_f64_z(svwhilelt_b64(0, 2), svdup_n_f64(2.5)));
    for (int i = 0; i < 2; i++) CHECK(of[i] == -2.5);
    svst1_u32(pg4, u32o, svcls_s32_z(pg4, svdup_n_s32(-16)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 27u);
    svst1_u32(pg4, u32o, svcls_s32_z(pg4, svdup_n_s32(16)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 26u);
    svst1_u32(pg4, u32o, svclz_u32_z(pg4, svdup_n_u32(0x00F0u)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 24u);
    svst1_u32(pg4, u32o, svclz_s32_z(pg4, svdup_n_s32(0)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 32u);
    svst1_u32(pg4, u32o, svcnt_u32_z(pg4, svdup_n_u32(0xF0F0u)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 8u);
    svst1_u32(pg4, u32o, svcnt_f32_z(pg4, svdup_n_f32(1.0f)));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 7u);
    svst1_u64(svwhilelt_b64(0, 2), u64o, svcnt_u64_z(svwhilelt_b64(0, 2),
              svdup_n_u64(0xFF00FF00FF00FF00ULL)));
    for (int i = 0; i < 2; i++) CHECK(u64o[i] == 32u);

    /* mulh */
    svst1_s32(pg4, o32, svmulh_s32_z(pg4, svdup_n_s32(0x40000000), svdup_n_s32(4)));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == 1);
    svst1_u32(pg4, u32o, svmulh_n_u32_z(pg4, svdup_n_u32(0xFFFFFFFFu), 2u));
    for (int i = 0; i < 4; i++) CHECK(u32o[i] == 1u);
    svst1_s64(svwhilelt_b64(0, 2), o64, svmulh_s64_z(svwhilelt_b64(0, 2),
              svdup_n_s64((int64_t)0x4000000000000000LL), svdup_n_s64(4)));
    for (int i = 0; i < 2; i++) CHECK(o64[i] == 1);
    svst1_s64(svwhilelt_b64(0, 2), o64, svmulh_n_s64_z(svwhilelt_b64(0, 2),
              svdup_n_s64(-1), 2));
    for (int i = 0; i < 2; i++) CHECK(o64[i] == -1);
    svst1_u64(svwhilelt_b64(0, 2), u64o, svmulh_u64_z(svwhilelt_b64(0, 2),
              svdup_n_u64(0xFFFFFFFFFFFFFFFFULL), svdup_n_u64(2)));
    for (int i = 0; i < 2; i++) CHECK(u64o[i] == 1u);

    /* rev: lane 0 takes the last lane within the vector length */
    svst1_s32(pgall32, o32, svrev_s32(va));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == a32[nw - 1 - i]);
    svst1_f64(svptrue_b64(), of, svrev_f64(svld1_f64(svptrue_b64(), af)));
    for (uint64_t i = 0; i < nd; i++) CHECK(of[i] == af[nd - 1 - i]);

    if (fails) printf("sve_core_math: %d failures\n", fails);
    return fails ? 1 : 0;
}
