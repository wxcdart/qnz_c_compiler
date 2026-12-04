/* NEON compare / select / shuffle / lane intrinsics, executed under qemu-user. */
#include <arm_neon.h>
#include <stdio.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void) {
    int32_t a[4] = {1, 5, -3, 7}, b[4] = {1, 2, 3, 7}, o[4];
    int32x4_t x = vld1q_s32(a), y = vld1q_s32(b);
    uint32_t m[4];
    vst1q_u32(m, vceqq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] == b[i] ? ~0u : 0));
    vst1q_u32(m, vcgtq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] > b[i] ? ~0u : 0));
    vst1q_u32(m, vcgeq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] >= b[i] ? ~0u : 0));
    vst1q_u32(m, vcltq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] < b[i] ? ~0u : 0));
    vst1q_u32(m, vcleq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] <= b[i] ? ~0u : 0));
    vst1q_s32(o, vbslq_s32(vcgtq_s32(x, y), x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? a[i] : b[i]));
    vst1q_s32(o, vbicq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] & ~b[i]));
    vst1q_s32(o, vmlsq_s32(x, x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] - a[i] * b[i]);
    vst1q_s32(o, vminq_s32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] < b[i] ? a[i] : b[i]));

    /* shuffles */
    vst1q_s32(o, vrev64q_s32(x)); CHECK(o[0] == a[1] && o[1] == a[0] && o[2] == a[3] && o[3] == a[2]);
    vst1q_s32(o, vextq_s32(x, y, 1)); CHECK(o[0] == a[1] && o[1] == a[2] && o[2] == a[3] && o[3] == b[0]);
    vst1q_s32(o, vextq_s32(x, y, 3)); CHECK(o[0] == a[3] && o[1] == b[0] && o[2] == b[1] && o[3] == b[2]);
    float fa[4] = {1, 2, 3, 4}, fb[4] = {10, 20, 30, 40}, fo[4];
    float32x4_t p = vld1q_f32(fa), q = vld1q_f32(fb);
    vst1q_f32(fo, vzip1q_f32(p, q)); CHECK(fo[0] == 1 && fo[1] == 10 && fo[2] == 2 && fo[3] == 20);
    vst1q_f32(fo, vzip2q_f32(p, q)); CHECK(fo[0] == 3 && fo[1] == 30 && fo[2] == 4 && fo[3] == 40);
    vst1q_f32(fo, vuzp1q_f32(p, q)); CHECK(fo[0] == 1 && fo[1] == 3 && fo[2] == 10 && fo[3] == 30);
    vst1q_f32(fo, vuzp2q_f32(p, q)); CHECK(fo[0] == 2 && fo[1] == 4 && fo[2] == 20 && fo[3] == 40);
    vst1q_f32(fo, vrev64q_f32(p));   CHECK(fo[0] == 2 && fo[1] == 1 && fo[2] == 4 && fo[3] == 3);

    /* lanes, reinterpret, 64-bit lane ops */
    CHECK(vgetq_lane_f32(q, 2) == 30.f);
    vst1q_f32(fo, vsetq_lane_f32(-1.f, p, 3)); CHECK(fo[3] == -1.f && fo[0] == 1.f);
    float32x4_t r = vreinterpretq_f32_s32(vdupq_n_s32(0x3f800000));
    vst1q_f32(fo, r); CHECK(fo[0] == 1.f && fo[3] == 1.f);
    uint32_t u[4]; vst1q_u32(u, vreinterpretq_u32_f32(p)); CHECK(u[0] == 0x3f800000u && u[1] == 0x40000000u);
    int64_t l[2] = {1LL << 40, -5}; int64x2_t lv = vld1q_s64(l);
    CHECK(vgetq_lane_s64(lv, 0) == (1LL << 40) && vgetq_lane_s64(lv, 1) == -5);
    double d[2] = {2.5, -4.0}, dout[2];
    float64x2_t dv = vld1q_f64(d);
    CHECK(vgetq_lane_f64(dv, 1) == -4.0);
    vst1q_f64(dout, vmaxq_f64(dv, vdupq_n_f64(0.0))); CHECK(dout[0] == 2.5 && dout[1] == 0.0);
    vst1q_f64(dout, vnegq_f64(dv)); CHECK(dout[0] == -2.5 && dout[1] == 4.0);

    /* vector value across a call boundary and a loop-carried accumulator */
    float32x4_t acc = vdupq_n_f32(0.f);
    for (int i = 0; i < 8; i++) acc = vfmaq_f32(acc, p, q);
    vst1q_f32(fo, acc); for (int i = 0; i < 4; i++) CHECK(fo[i] == 8.f * fa[i] * fb[i]);
    CHECK(vaddvq_f32(acc) == 8.f * (10 + 40 + 90 + 160));
    printf(fails ? "NEON2: %d failures\n" : "NEON2: all ok\n", fails);
    return fails != 0;
}
