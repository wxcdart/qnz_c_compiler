/* Sprint 578: SVE tranche 1 families. VL-agnostic: lane counts come from
 * svcnt*, predicates from svwhilelt, checks cover active lanes only. Runs
 * in emulation (fixed 512-bit) and -msve hardware modes at VL 128/256/512. */
#include <arm_sve.h>
#include <stdint.h>
#include <stdio.h>

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static int64_t count32(svbool_t pg) {
    svint32_t ones = svsel_s32(pg, svdup_n_s32(1), svdup_n_s32(0));
    return svaddv_s32(svptrue_b32(), ones);
}

int main(void) {
    int32_t a32[64], b32[64], o32[64];
    uint32_t u32a[64], u32o[64];
    int64_t a64[64], o64[64];
    int8_t a8[64], o8[64];
    uint16_t a16[64], o16[64];
    double af[64], of[64];
    float aff[64], off[64];
    uint64_t nw = svcntw(), nd = svcntd();
    for (int i = 0; i < 64; i++) {
        a32[i] = i - 3; b32[i] = 2 * i + 1; o32[i] = -777;
        u32a[i] = (uint32_t)(0xFFFFFFF0u + (uint32_t)i); u32o[i] = 0;
        a64[i] = i * 100 - 50; o64[i] = -1;
        a8[i] = (int8_t)(i * 7 - 20); o8[i] = 0;
        a16[i] = (uint16_t)(i * 300); o16[i] = 0;
        af[i] = i * 0.5 - 2.0; of[i] = -99.0;
        aff[i] = (float)i - 1.5f; off[i] = -99.0f;
    }
    svbool_t pg4 = svwhilelt_b32(0, 4);
    svbool_t pgall32 = svptrue_b32();

    /* arithmetic across widths and predication modes */
    svint32_t va = svld1_s32(pgall32, a32);
    svint32_t vb = svld1_s32(pgall32, b32);
    svst1_s32(pgall32, o32, svadd_s32_z(pg4, va, vb));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] + b32[i] : 0));
    svst1_s32(pgall32, o32, svsub_s32_m(pg4, va, vb));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] - b32[i] : a32[i]));
    svst1_s32(pgall32, o32, svmul_n_s32_z(pg4, va, 3));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? a32[i] * 3 : 0));
    svst1_s8(svptrue_b8(), o8, svmul_s8_z(svwhilelt_b8(0, 5), svld1_s8(svptrue_b8(), a8), svdup_n_s8(3)));
    for (int i = 0; i < 5; i++) CHECK(o8[i] == (int8_t)(a8[i] * 3));
    svst1_u16(svptrue_b16(), o16, svadd_u16_x(svwhilelt_b16(0, 6), svld1_u16(svptrue_b16(), a16), svdup_n_u16(7)));
    for (int i = 0; i < 6; i++) CHECK(o16[i] == (uint16_t)(a16[i] + 7));
    svst1_s64(svptrue_b64(), o64, svsub_n_s64_z(svwhilelt_b64(0, 3), svld1_s64(svptrue_b64(), a64), 10));
    for (uint64_t i = 0; i < nd; i++) CHECK(o64[i] == (i < 3 ? a64[i] - 10 : 0));
    svst1_f64(svptrue_b64(), of, svdiv_f64_z(svwhilelt_b64(0, 3), svld1_f64(svptrue_b64(), af), svdup_n_f64(2.0)));
    for (uint64_t i = 0; i < nd; i++) CHECK(of[i] == (i < 3 ? af[i] / 2.0 : 0.0));
    svst1_f32(pgall32, off, svmul_n_f32_m(pg4, svld1_f32(pgall32, aff), 2.0f));
    for (uint64_t i = 0; i < nw; i++) CHECK(off[i] == (i < 4 ? aff[i] * 2.0f : aff[i]));

    /* logical family incl. bic */
    svst1_s32(pgall32, o32, svand_s32_z(pg4, va, vb));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? (a32[i] & b32[i]) : 0));
    svst1_s32(pgall32, o32, svbic_s32_m(pg4, va, vb));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? (a32[i] & ~b32[i]) : a32[i]));
    svst1_s32(pgall32, o32, sveor_n_s32_z(pg4, va, 0x5a));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? (a32[i] ^ 0x5a) : 0));
    svst1_u32(pgall32, u32o, svorr_u32_z(pg4, svld1_u32(pgall32, u32a), svdup_n_u32(0xfu)));
    for (uint64_t i = 0; i < nw; i++) CHECK(u32o[i] == (i < 4 ? (u32a[i] | 0xfu) : 0u));

    /* compare family: a32 = i-3, so lanes 0..3 are -3,-2,-1,0 */
    CHECK(count32(svcmpeq_n_s32(pg4, va, -1)) == 1);
    CHECK(count32(svcmpne_n_s32(pg4, va, -1)) == 3);
    CHECK(count32(svcmpgt_n_s32(pg4, va, -2)) == 2);
    CHECK(count32(svcmpge_n_s32(pg4, va, -2)) == 3);
    CHECK(count32(svcmplt_n_s32(pg4, va, -1)) == 2);
    CHECK(count32(svcmple_n_s32(pg4, va, -1)) == 3);
    CHECK(count32(svcmpgt_s32(pg4, va, vb)) == 0);
    /* unsigned: u32a lanes are 0xFFFFFFF0.. above 0xFFFFFFF5 for i>=6 */
    svuint32_t vu = svld1_u32(pgall32, u32a);
    CHECK(count32(svcmpgt_n_u32(pgall32, vu, 0xFFFFFFF5u)) == (int64_t)(nw > 6 ? nw - 6 : 0));
    CHECK(count32(svcmplt_n_u32(pgall32, vu, 0xFFFFFFF5u)) == (int64_t)(nw < 5 ? nw : 5));
    /* float compares */
    svfloat32_t vf = svld1_f32(pgall32, aff);
    CHECK(count32(svcmplt_n_f32(pg4, vf, 0.0f)) == 2);
    CHECK(count32(svcmpge_n_f32(pg4, vf, 0.5f)) == 2);
    CHECK(count32(svcmpeq_n_f64(svwhilelt_b64(0, 4), svld1_f64(svptrue_b64(), af), -1.0)) == (nd > 2 ? 1 : 0));

    /* while family */
    CHECK(count32(svwhilelt_b32(0, 3)) == 3);
    CHECK(count32(svwhilele_b32(0, 3)) == 4);
    CHECK(count32(svwhilegt_b32(0, 3)) == (int64_t)nw - 4);
    CHECK(count32(svwhilege_b32(0, 3)) == (int64_t)nw - 3);
    CHECK(count32(svwhilelt_b32_u32(0u, 2u)) == 2);
    CHECK(count32(svwhilege_b32_u64(0u, 2u)) == (int64_t)nw - 2);
    CHECK(count32(svwhilele_b32_s64(0, 1)) == 2);

    /* sel / dup / reinterpret */
    svst1_s32(pgall32, o32, svsel_s32(pg4, svdup_n_s32(11), svdup_n_s32(22)));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? 11 : 22));
    svst1_s32(pgall32, o32, svdup_s32_z(pg4, 9));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? 9 : 0));
    svst1_s32(pgall32, o32, svdup_s32_m(va, pg4, 9));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == (i < 4 ? 9 : a32[i]));
    svst1_s32(pg4, o32, svdup_lane_s32(va, 2));
    for (int i = 0; i < 4; i++) CHECK(o32[i] == a32[2]);
    svst1_s32(pgall32, o32, svreinterpret_s32_f32(svdup_n_f32(1.0f)));
    for (uint64_t i = 0; i < nw; i++) CHECK(o32[i] == 0x3f800000);
    svst1_f32(pgall32, off, svreinterpret_f32_s32(svdup_n_s32(0x40000000)));
    for (uint64_t i = 0; i < nw; i++) CHECK(off[i] == 2.0f);

    /* reductions */
    CHECK(svaddv_s32(pg4, va) == -6);
    CHECK(svmaxv_s32(pg4, va) == 0);
    CHECK(svminv_s32(pg4, va) == -3);
    CHECK(svaddv_s8(svwhilelt_b8(0, 4), svld1_s8(svptrue_b8(), a8)) ==
          (int64_t)a8[0] + a8[1] + a8[2] + a8[3]);
    CHECK(svmaxv_u16(svwhilelt_b16(0, 4), svld1_u16(svptrue_b16(), a16)) == a16[3]);
    CHECK(svminv_u32(pg4, vu) == 0xFFFFFFF0u);
    CHECK(svaddv_u64(svwhilelt_b64(0, 2), svreinterpret_u64_s64(svld1_s64(svptrue_b64(), a64))) ==
          (uint64_t)(a64[0] + a64[1]));
    CHECK(svaddv_f32(pg4, vf) == 0.0f);
    CHECK(svmaxv_f64(svwhilelt_b64(0, 4), svld1_f64(svptrue_b64(), af)) == af[(nd < 4 ? nd : 4) - 1]);
    CHECK(svminv_f64(svwhilelt_b64(0, 4), svld1_f64(svptrue_b64(), af)) == -2.0);

    /* predicate logic */
    svbool_t p_a = svwhilelt_b32(0, 3);   /* lanes 0,1,2 */
    svbool_t p_b = svwhilelt_b32(1, 4);   /* lanes 0,1,2 (1<4,2<4,3<4) */
    CHECK(count32(svand_b_z(pgall32, p_a, p_b)) == 3);
    CHECK(count32(svbic_b_z(pgall32, p_a, svwhilelt_b32(0, 1))) == 2);
    CHECK(count32(svnand_b_z(pg4, p_a, p_b)) == 1);
    CHECK(count32(svnor_b_z(pg4, p_a, p_b)) == 1);
    CHECK(count32(svorn_b_z(pg4, p_a, svwhilelt_b32(0, 1))) == 4);
    CHECK(count32(svnot_b_z(pg4, p_a)) == 1);
    CHECK(count32(svsel_b(pg4, p_a, svpfalse_b())) == 3);
    CHECK(count32(sveor_b_z(pgall32, p_a, p_a)) == 0);
    CHECK(count32(svorr_b_z(pgall32, p_a, svwhilelt_b32(0, 5))) == (int64_t)(nw < 5 ? nw : 5));

    /* cnt patterns */
    CHECK(svcntw_pat(SV_VL2) == 2);
    CHECK(svcntb_pat(SV_ALL) == svcntb());
    CHECK(svcntd() * 2 == svcntw());

    if (fails) printf("sve_tranche1: %d failures\n", fails);
    return fails ? 1 : 0;
}
