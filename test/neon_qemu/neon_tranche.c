/* NEON tranche (Sprint 567) execution test: 64-bit D types, narrow-lane
 * families, long/widen/narrow ops, saturating, shuffles, conversions,
 * reductions. Built with zerocc --target aarch64, run under qemu-user;
 * also compiles against the real <arm_neon.h> for the gcc oracle. */
#include <arm_neon.h>
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHKEQ(got, want) do { long long g_ = (long long)(got), w_ = (long long)(want); \
    if (g_ != w_) { printf("FAIL line %d: got %lld want %lld\n", __LINE__, g_, w_); fails++; } } while (0)

static void t_d_types(void) {
    int32_t a[2] = {7, -3}, b[2] = {5, 11}, o[2];
    int32x2_t x = vld1_s32(a), y = vld1_s32(b);
    vst1_s32(o, vadd_s32(x, y)); CHKEQ(o[0], 12); CHKEQ(o[1], 8);
    vst1_s32(o, vmul_s32(x, y)); CHKEQ(o[0], 35); CHKEQ(o[1], -33);
    vst1_s32(o, vmax_s32(x, y)); CHKEQ(o[0], 7); CHKEQ(o[1], 11);
    vst1_s32(o, vmla_s32(x, y, y)); CHKEQ(o[0], 32); CHKEQ(o[1], 118);
    vst1_s32(o, vdup_n_s32(-4)); CHKEQ(o[0], -4); CHKEQ(o[1], -4);
    vst1_s32(o, vmov_n_s32(9)); CHKEQ(o[1], 9);
    CHKEQ(vget_lane_s32(x, 1), -3);
    vst1_s32(o, vset_lane_s32(42, x, 0)); CHKEQ(o[0], 42); CHKEQ(o[1], -3);
    vst1_s32(o, vdup_lane_s32(x, 1)); CHKEQ(o[0], -3); CHKEQ(o[1], -3);
    int32_t one = 77;
    vst1_s32(o, vld1_lane_s32(&one, x, 1)); CHKEQ(o[0], 7); CHKEQ(o[1], 77);
    int32_t out1 = 0; vst1_lane_s32(&out1, x, 0); CHKEQ(out1, 7);
    vst1_s32(o, vld1_dup_s32(&one)); CHKEQ(o[0], 77); CHKEQ(o[1], 77);
    CHKEQ(vaddv_s32(x), 4); CHKEQ(vmaxv_s32(x), 7); CHKEQ(vminv_s32(x), -3);
    uint32_t m[2]; vst1_u32(m, vcgt_s32(x, y)); CHECK(m[0] == ~0u && m[1] == 0);
    vst1_s32(o, vshl_n_s32(x, 2)); CHKEQ(o[0], 28); CHKEQ(o[1], -12);
    vst1_s32(o, vshr_n_s32(y, 1)); CHKEQ(o[0], 2); CHKEQ(o[1], 5);
    vst1_s32(o, vext_s32(x, y, 1)); CHKEQ(o[0], -3); CHKEQ(o[1], 5);
    vst1_s32(o, vreinterpret_s32_u32(vdup_n_u32(0xfffffffeu))); CHKEQ(o[0], -2);
    int64_t l[1] = {-5}, lo[1];
    vst1_s64(lo, vadd_s64(vld1_s64(l), vdup_n_s64(8))); CHKEQ(lo[0], 3);
    CHKEQ(vget_lane_s64(vld1_s64(l), 0), -5);
    float fa[2] = {1.5f, -2.f}, fb[2] = {4.f, 3.f}, fo[2];
    float32x2_t p = vld1_f32(fa), q = vld1_f32(fb);
    vst1_f32(fo, vadd_f32(p, q)); CHECK(fo[0] == 5.5f && fo[1] == 1.f);
    vst1_f32(fo, vfma_f32(p, q, q)); CHECK(fo[0] == 17.5f && fo[1] == 7.f);
    vst1_f32(fo, vmax_f32(p, q)); CHECK(fo[0] == 4.f && fo[1] == 3.f);
    CHECK(vaddv_f32(p) == -0.5f);
    double da[1] = {2.5}, dout[1];
    vst1_f64(dout, vmul_f64(vld1_f64(da), vdup_n_f64(4.0))); CHECK(dout[0] == 10.0);
    /* combine / low / high / create */
    int32_t co[4];
    vst1q_s32(co, vcombine_s32(x, y));
    CHKEQ(co[0], 7); CHKEQ(co[1], -3); CHKEQ(co[2], 5); CHKEQ(co[3], 11);
    vst1_s32(o, vget_low_s32(vcombine_s32(x, y))); CHKEQ(o[1], -3);
    vst1_s32(o, vget_high_s32(vcombine_s32(x, y))); CHKEQ(o[0], 5);
    vst1_s32(o, vcreate_s32(0x00000002ffffffffULL)); CHKEQ(o[0], -1); CHKEQ(o[1], 2);
}

static void t_narrow_q(void) {
    int8_t a[16], b[16], o[16];
    for (int i = 0; i < 16; i++) { a[i] = (int8_t)(i * 9 - 70); b[i] = (int8_t)(i + 2); }
    int8x16_t x = vld1q_s8(a), y = vld1q_s8(b);
    vst1q_s8(o, vmulq_s8(x, y));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], (int8_t)(a[i] * b[i]));
    vst1q_s8(o, vmaxq_s8(x, y));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], a[i] > b[i] ? a[i] : b[i]);
    vst1q_s8(o, vminq_s8(x, y));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], a[i] < b[i] ? a[i] : b[i]);
    vst1q_s8(o, vabsq_s8(x));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], a[i] < 0 ? -a[i] : a[i]);
    vst1q_s8(o, vnegq_s8(x));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], (int8_t)-a[i]);
    vst1q_s8(o, vandq_s8(x, y));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], (int8_t)(a[i] & b[i]));
    uint8_t m[16];
    vst1q_u8(m, vcgtq_s8(x, y));
    for (int i = 0; i < 16; i++) CHKEQ(m[i], a[i] > b[i] ? 255 : 0);
    vst1q_u8(m, vceqq_s8(x, x));
    for (int i = 0; i < 16; i++) CHKEQ(m[i], 255);
    vst1q_s8(o, vshlq_n_s8(x, 2));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], (int8_t)(a[i] << 2));
    vst1q_s8(o, vshrq_n_s8(x, 3));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], a[i] >> 3);
    vst1q_s8(o, vmlaq_s8(x, y, y));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], (int8_t)(a[i] + b[i] * b[i]));
    CHKEQ(vgetq_lane_s8(x, 5), a[5]);
    vst1q_s8(o, vsetq_lane_s8(99, x, 3)); CHKEQ(o[3], 99); CHKEQ(o[2], a[2]);
    vst1q_s8(o, vdupq_laneq_s8(x, 0));
    for (int i = 0; i < 16; i++) CHKEQ(o[i], a[0]);
    CHKEQ(vmaxvq_s8(x), a[15]); CHKEQ(vminvq_s8(x), a[0]);
    int sum = 0; for (int i = 0; i < 16; i++) sum += a[i];
    CHKEQ(vaddvq_s8(x), (int8_t)sum);
    CHKEQ(vaddlvq_s8(x), sum);

    uint16_t ua[8] = {60000, 3, 0, 400, 5, 6, 7, 8}, ub[8] = {10000, 5, 1, 1, 1, 1, 1, 1}, uo[8];
    uint16x8_t ux = vld1q_u16(ua), uy = vld1q_u16(ub);
    vst1q_u16(uo, vaddq_u16(ux, uy)); CHKEQ(uo[0], (uint16_t)70000);
    vst1q_u16(uo, vqaddq_u16(ux, uy)); CHKEQ(uo[0], 65535); CHKEQ(uo[1], 8);
    vst1q_u16(uo, vqsubq_u16(ux, uy)); CHKEQ(uo[0], 50000); CHKEQ(uo[1], 0);
    vst1q_u16(uo, vmaxq_u16(ux, uy)); CHKEQ(uo[0], 60000); CHKEQ(uo[1], 5);
    vst1q_u16(uo, vshrq_n_u16(ux, 4)); CHKEQ(uo[0], 60000 >> 4);
    vst1q_u16(uo, vcgeq_u16(ux, uy)); CHKEQ(uo[0], 65535); CHKEQ(uo[1], 0);
    vst1q_u16(uo, vmulq_n_u16(uy, 3)); CHKEQ(uo[0], 30000);
    int16_t ha[8] = {30000, -30000, 100, -100, 5, -5, 0, 12345}, ho[8];
    int16x8_t hx = vld1q_s16(ha);
    vst1q_s16(ho, vqaddq_s16(hx, hx)); CHKEQ(ho[0], 32767); CHKEQ(ho[1], -32768);
    vst1q_s16(ho, vhaddq_s16(hx, vdupq_n_s16(100))); CHKEQ(ho[2], 100);
    vst1q_s16(ho, vabsq_s16(hx)); CHKEQ(ho[1], 30000);
    CHKEQ(vaddvq_s16(hx), (int16_t)(30000 - 30000 + 100 - 100 + 5 - 5 + 0 + 12345));
}

static void t_wide_long(void) {
    int16_t a[4] = {1000, -2000, 3000, -4}, b[4] = {3, 4, -5, 6};
    int32_t o[4];
    vst1q_s32(o, vmovl_s16(vld1_s16(a)));
    CHKEQ(o[0], 1000); CHKEQ(o[1], -2000); CHKEQ(o[3], -4);
    vst1q_s32(o, vmull_s16(vld1_s16(a), vld1_s16(b)));
    CHKEQ(o[0], 3000); CHKEQ(o[1], -8000); CHKEQ(o[2], -15000);
    vst1q_s32(o, vmlal_s16(vdupq_n_s32(10), vld1_s16(a), vld1_s16(b)));
    CHKEQ(o[0], 3010);
    int16_t h[8] = {1, 2, 3, 4, 5, 6, 7, 8}, ho[8];
    vst1q_s32(o, vmovl_high_s16(vld1q_s16(h)));
    CHKEQ(o[0], 5); CHKEQ(o[3], 8);
    vst1q_s32(o, vpaddlq_s16(vld1q_s16(h)));
    CHKEQ(o[0], 3); CHKEQ(o[1], 7); CHKEQ(o[3], 15);
    int32_t big[4] = {70000, -70000, 100, -100};
    vst1_s16(ho, vmovn_s32(vld1q_s32(big))); CHKEQ(ho[0], (int16_t)70000);
    vst1_s16(ho, vqmovn_s32(vld1q_s32(big))); CHKEQ(ho[0], 32767); CHKEQ(ho[1], -32768); CHKEQ(ho[2], 100);
    uint16_t uo[4];
    vst1_u16(uo, vqmovun_s32(vld1q_s32(big))); CHKEQ(uo[0], 65535); CHKEQ(uo[1], 0);
    vst1q_s16(ho, vmovn_high_s32(vld1_s16(a), vld1q_s32(big)));
    CHKEQ(ho[0], 1000); CHKEQ(ho[4], (int16_t)70000);
    /* addhn / addw */
    int32_t c[4] = {0x12340000, -0x10000, 0x7fff0000, 5}, d[4] = {0x10000, 0x10000, 0x10000, 7};
    vst1_s16(ho, vaddhn_s32(vld1q_s32(c), vld1q_s32(d)));
    CHKEQ(ho[0], 0x1235); CHKEQ(ho[1], 0); CHKEQ(ho[3], 0);
    vst1q_s32(o, vaddw_s16(vld1q_s32(c), vld1_s16(a)));
    CHKEQ(o[0], 0x12340000 + 1000); CHKEQ(o[1], -0x10000 - 2000);
    int64_t wo[2];
    int32_t wa[2] = {1000, -2000};
    vst1q_s64(wo, vaddw_s32(vdupq_n_s64(10000000000LL), vld1_s32(wa)));
    CHKEQ(wo[0], 10000001000LL);
    /* dot product */
    int8_t da[16], db[16];
    for (int i = 0; i < 16; i++) { da[i] = (int8_t)(i + 1); db[i] = 2; }
    vst1q_s32(o, vdotq_s32(vdupq_n_s32(100), vld1q_s8(da), vld1q_s8(db)));
    CHKEQ(o[0], 100 + 2 * (1 + 2 + 3 + 4));
    CHKEQ(o[3], 100 + 2 * (13 + 14 + 15 + 16));
    /* widening shift / narrow shift */
    vst1q_s32(o, vshll_n_s16(vld1_s16(a), 3)); CHKEQ(o[0], 8000);
    vst1_s16(ho, vshrn_n_s32(vld1q_s32(big), 8)); CHKEQ(ho[0], 70000 >> 8);
    vst1_s16(ho, vqshrn_n_s32(vld1q_s32(big), 1)); CHKEQ(ho[0], 32767);
}

static void t_shuffle(void) {
    int32_t a[4] = {1, 2, 3, 4}, b[4] = {10, 20, 30, 40}, o[4];
    int32x4_t x = vld1q_s32(a), y = vld1q_s32(b);
    vst1q_s32(o, vtrn1q_s32(x, y)); CHKEQ(o[0], 1); CHKEQ(o[1], 10); CHKEQ(o[2], 3); CHKEQ(o[3], 30);
    vst1q_s32(o, vtrn2q_s32(x, y)); CHKEQ(o[0], 2); CHKEQ(o[1], 20); CHKEQ(o[2], 4); CHKEQ(o[3], 40);
    vst1q_s32(o, vzip1q_s32(x, y)); CHKEQ(o[0], 1); CHKEQ(o[1], 10); CHKEQ(o[2], 2); CHKEQ(o[3], 20);
    vst1q_s32(o, vuzp1q_s32(x, y)); CHKEQ(o[0], 1); CHKEQ(o[1], 3); CHKEQ(o[2], 10); CHKEQ(o[3], 30);
    vst1q_s32(o, vextq_s32(x, y, 2)); CHKEQ(o[0], 3); CHKEQ(o[2], 10); CHKEQ(o[3], 20);
    int8_t ba[16], bo[16];
    for (int i = 0; i < 16; i++) ba[i] = (int8_t)i;
    vst1q_s8(bo, vrev64q_s8(vld1q_s8(ba)));
    CHKEQ(bo[0], 7); CHKEQ(bo[7], 0); CHKEQ(bo[8], 15); CHKEQ(bo[15], 8);
    vst1q_s8(bo, vrev32q_s8(vld1q_s8(ba)));
    CHKEQ(bo[0], 3); CHKEQ(bo[3], 0); CHKEQ(bo[4], 7);
    vst1q_s8(bo, vrev16q_s8(vld1q_s8(ba)));
    CHKEQ(bo[0], 1); CHKEQ(bo[1], 0); CHKEQ(bo[2], 3);
    int16_t ha[8] = {1, 2, 3, 4, 5, 6, 7, 8}, ho[8];
    vst1q_s16(ho, vzip2q_s16(vld1q_s16(ha), vld1q_s16(ha)));
    CHKEQ(ho[0], 5); CHKEQ(ho[1], 5); CHKEQ(ho[7], 8);
    /* table lookup / popcount / clz / rbit */
    uint8_t tbl[16], idx[16], uo[16];
    for (int i = 0; i < 16; i++) { tbl[i] = (uint8_t)(i * 3); idx[i] = (uint8_t)(15 - i); }
    idx[0] = 200;
    vst1q_u8(uo, vqtbl1q_u8(vld1q_u8(tbl), vld1q_u8(idx)));
    CHKEQ(uo[0], 0); CHKEQ(uo[1], 42); CHKEQ(uo[15], 0);
    uint8_t pc[16] = {0, 1, 3, 0xff, 0x55, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80};
    vst1q_u8(uo, vcntq_u8(vld1q_u8(pc)));
    CHKEQ(uo[0], 0); CHKEQ(uo[2], 2); CHKEQ(uo[3], 8); CHKEQ(uo[4], 4); CHKEQ(uo[15], 1);
    vst1q_u8(uo, vrbitq_u8(vld1q_u8(pc)));
    CHKEQ(uo[1], 0x80); CHKEQ(uo[3], 0xff); CHKEQ(uo[15], 1);
    int32_t cz[4] = {0, 1, 0x40000000, -1};
    vst1q_s32(o, vclzq_s32(vld1q_s32(cz)));
    CHKEQ(o[0], 32); CHKEQ(o[1], 31); CHKEQ(o[2], 1); CHKEQ(o[3], 0);
}

static void t_convert_fp(void) {
    float fa[4] = {1.9f, -1.9f, 2.5f, -2.5f}, fo[4];
    float32x4_t p = vld1q_f32(fa);
    int32_t o[4]; uint32_t uo[4];
    vst1q_s32(o, vcvtq_s32_f32(p)); CHKEQ(o[0], 1); CHKEQ(o[1], -1);
    vst1q_s32(o, vcvtmq_s32_f32(p)); CHKEQ(o[0], 1); CHKEQ(o[1], -2);
    vst1q_s32(o, vcvtpq_s32_f32(p)); CHKEQ(o[0], 2); CHKEQ(o[1], -1);
    vst1q_s32(o, vcvtnq_s32_f32(p)); CHKEQ(o[2], 2); CHKEQ(o[3], -2);
    vst1q_s32(o, vcvtaq_s32_f32(p)); CHKEQ(o[2], 3); CHKEQ(o[3], -3);
    vst1q_u32(uo, vcvtq_u32_f32(p)); CHKEQ(uo[0], 1); CHKEQ(uo[1], 0);
    vst1q_f32(fo, vcvtq_f32_u32(vdupq_n_u32(3))); CHECK(fo[0] == 3.f);
    vst1q_f32(fo, vrndnq_f32(p)); CHECK(fo[2] == 2.f && fo[3] == -2.f);
    vst1q_f32(fo, vrndmq_f32(p)); CHECK(fo[0] == 1.f && fo[1] == -2.f);
    vst1q_f32(fo, vrndaq_f32(p)); CHECK(fo[2] == 3.f && fo[3] == -3.f);
    float sq[4] = {4.f, 9.f, 2.f, 0.25f};
    vst1q_f32(fo, vsqrtq_f32(vld1q_f32(sq)));
    CHECK(fo[0] == 2.f && fo[1] == 3.f && fo[3] == 0.5f);
    CHECK(fo[2] > 1.41f && fo[2] < 1.42f);
    vst1q_f32(fo, vrecpeq_f32(vld1q_f32(sq))); CHECK(fo[0] > 0.24f && fo[0] < 0.26f);
    double da[2] = {1.5, -2.5}, dout[2];
    float64x2_t dp = vld1q_f64(da);
    vst1q_f64(dout, vfmaq_f64(vdupq_n_f64(1.0), dp, dp));
    CHECK(dout[0] == 3.25 && dout[1] == 7.25);
    vst1q_f64(dout, vabsq_f64(dp)); CHECK(dout[1] == 2.5);
    int64_t lo[2];
    vst1q_s64(lo, vcvtq_s64_f64(dp)); CHKEQ(lo[0], 1); CHKEQ(lo[1], -2);
    vst1q_f64(dout, vcvtq_f64_s64(vdupq_n_s64(-7))); CHECK(dout[0] == -7.0);
    float32x2_t half = vcvt_f32_f64(dp);
    float hf[2]; vst1_f32(hf, half); CHECK(hf[0] == 1.5f && hf[1] == -2.5f);
    vst1q_f64(dout, vcvt_f64_f32(half)); CHECK(dout[0] == 1.5);
    /* pairwise / reductions f32 */
    float pa[4] = {1, 2, 3, 4}, pb[4] = {10, 20, 30, 40};
    vst1q_f32(fo, vpaddq_f32(vld1q_f32(pa), vld1q_f32(pb)));
    CHECK(fo[0] == 3 && fo[1] == 7 && fo[2] == 30 && fo[3] == 70);
    vst1q_f32(fo, vpmaxq_f32(vld1q_f32(pa), vld1q_f32(pb)));
    CHECK(fo[0] == 2 && fo[3] == 40);
    CHECK(vmaxvq_f32(vld1q_f32(pa)) == 4.f);
    CHECK(vminvq_f32(vld1q_f32(pa)) == 1.f);
    /* scalar / lane operand forms */
    vst1q_f32(fo, vfmaq_n_f32(vdupq_n_f32(1.f), vld1q_f32(pa), 2.f));
    CHECK(fo[0] == 3.f && fo[3] == 9.f);
    vst1q_f32(fo, vmulq_laneq_f32(vld1q_f32(pa), vld1q_f32(pb), 2));
    CHECK(fo[0] == 30.f && fo[3] == 120.f);
    int32_t ia[4] = {1, 2, 3, 4}, io[4];
    vst1q_s32(io, vmlaq_n_s32(vdupq_n_s32(10), vld1q_s32(ia), 3));
    CHKEQ(io[0], 13); CHKEQ(io[3], 22);
    vst1q_s32(io, vmulq_laneq_s32(vld1q_s32(ia), vld1q_s32(ia), 3));
    CHKEQ(io[0], 4); CHKEQ(io[3], 16);
    /* vector shift with signed counts */
    int32_t sh[4] = {1, 2, -1, -3};
    vst1q_s32(io, vshlq_s32(vld1q_s32(ia), vld1q_s32(sh)));
    CHKEQ(io[0], 2); CHKEQ(io[1], 8); CHKEQ(io[2], 1); CHKEQ(io[3], 0);
    /* insert shifts */
    vst1q_s32(io, vsliq_n_s32(vdupq_n_s32(0x12345678), vdupq_n_s32(0x0f0f0f0f), 8));
    CHKEQ(io[0], 0x0f0f0f78);
    vst1q_s32(io, vsriq_n_s32(vdupq_n_s32(0x12345678), vdupq_n_s32(0x0f0f0f0f), 8));
    CHKEQ(io[0], 0x120f0f0f);
    /* saturating shift / rounding shift */
    vst1q_s32(io, vqshlq_n_s32(vdupq_n_s32(0x40000000), 2)); CHKEQ(io[0], 0x7fffffff);
    vst1q_s32(io, vrshrq_n_s32(vdupq_n_s32(7), 1)); CHKEQ(io[0], 4);
    /* doubling mul high */
    int16_t dm[4] = {16384, -32768, 1000, 0}, dn[4] = {16384, -32768, 1000, 5}, dmo[4];
    vst1_s16(dmo, vqdmulh_s16(vld1_s16(dm), vld1_s16(dn)));
    CHKEQ(dmo[0], 8192); CHKEQ(dmo[1], 32767);
    /* abs diff */
    vst1q_s32(io, vabdq_s32(vld1q_s32(ia), vdupq_n_s32(3)));
    CHKEQ(io[0], 2); CHKEQ(io[3], 1);
    vst1q_s32(io, vabaq_s32(vdupq_n_s32(10), vld1q_s32(ia), vdupq_n_s32(3)));
    CHKEQ(io[0], 12);
    /* tst / zero compares */
    uint32_t m[4];
    vst1q_u32(m, vtstq_s32(vld1q_s32(ia), vdupq_n_s32(1)));
    CHECK(m[0] == ~0u && m[1] == 0 && m[2] == ~0u);
    vst1q_u32(m, vceqzq_s32(vdupq_n_s32(0))); CHECK(m[0] == ~0u);
    vst1q_u32(m, vcgtzq_f32(vld1q_f32(pa))); CHECK(m[0] == ~0u);
}

int main(void) {
    t_d_types(); t_narrow_q(); t_wide_long(); t_shuffle(); t_convert_fp();
    printf(fails ? "NEON3: %d failures\n" : "NEON3: all ok\n", fails);
    return fails != 0;
}
