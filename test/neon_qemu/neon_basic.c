/* NEON intrinsic execution test: built with zerocc --target aarch64 and run
 * under qemu-user. Self-checking against scalar models. */
#include <arm_neon.h>
#include <stdio.h>
static int fails;
/* zerocc evaluates float expressions in double, so round the scalar model
 * to float explicitly before comparing (separate scalar issue, not NEON). */
static float rf(float x) { volatile float v = x; return v; }
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void t_int(void) {
    int32_t a[4] = {1, -2, 3, 40}, b[4] = {10, 20, -30, 4}, o[4];
    int32x4_t x = vld1q_s32(a), y = vld1q_s32(b);
    vst1q_s32(o, vaddq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] + b[i]);
    vst1q_s32(o, vsubq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] - b[i]);
    vst1q_s32(o, vmulq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] * b[i]);
    vst1q_s32(o, vmaxq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? a[i] : b[i]));
    vst1q_s32(o, vminq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] < b[i] ? a[i] : b[i]));
    vst1q_s32(o, vnegq_s32(x));     for (int i = 0; i < 4; i++) CHECK(o[i] == -a[i]);
    vst1q_s32(o, vabsq_s32(x));     for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] < 0 ? -a[i] : a[i]));
    vst1q_s32(o, vshlq_n_s32(x, 3)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] * 8);
    vst1q_s32(o, vshrq_n_s32(x, 1)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] >> 1));
    vst1q_s32(o, vmlaq_s32(x, x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] + a[i] * b[i]);
    vst1q_s32(o, vandq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] & b[i]));
    vst1q_s32(o, vorrq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] | b[i]));
    vst1q_s32(o, veorq_s32(x, y));  for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] ^ b[i]));
    vst1q_s32(o, vmvnq_s32(x));     for (int i = 0; i < 4; i++) CHECK(o[i] == ~a[i]);
    CHECK(vaddvq_s32(x) == 42);
    CHECK(vgetq_lane_s32(x, 3) == 40);
    vst1q_s32(o, vsetq_lane_s32(99, x, 1)); CHECK(o[1] == 99 && o[0] == 1 && o[3] == 40);
    vst1q_s32(o, vdupq_n_s32(-7));  for (int i = 0; i < 4; i++) CHECK(o[i] == -7);
}
static void t_uint(void) {
    uint32_t a[4] = {1, 0x80000000u, 3, 0xffffffffu}, b[4] = {10, 2, 0x7fffffffu, 1}, o[4];
    uint32x4_t x = vld1q_u32(a), y = vld1q_u32(b);
    vst1q_u32(o, vaddq_u32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] + b[i]);
    vst1q_u32(o, vmaxq_u32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? a[i] : b[i]));
    vst1q_u32(o, vshrq_n_u32(x, 4)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] >> 4));
    vst1q_u32(o, vcgtq_u32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? 0xffffffffu : 0));
}
static void t_f32(void) {
    float a[4] = {1.5f, -2.f, 3.f, 40.f}, b[4] = {10.f, 20.f, -30.f, 4.f}, c[4] = {1.f, 1.f, 1.f, 1.f}, o[4];
    float32x4_t x = vld1q_f32(a), y = vld1q_f32(b), z = vld1q_f32(c);
    vst1q_f32(o, vaddq_f32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] + b[i]);
    vst1q_f32(o, vsubq_f32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] - b[i]);
    vst1q_f32(o, vmulq_f32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] * b[i]);
    vst1q_f32(o, vdivq_f32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == rf(a[i] / b[i]));
    vst1q_f32(o, vfmaq_f32(z, x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == 1.f + a[i] * b[i]);
    vst1q_f32(o, vnegq_f32(x));    for (int i = 0; i < 4; i++) CHECK(o[i] == -a[i]);
    vst1q_f32(o, vabsq_f32(x));    for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] < 0 ? -a[i] : a[i]));
    vst1q_f32(o, vmaxq_f32(x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? a[i] : b[i]));
    CHECK(vaddvq_f32(x) == 42.5f);
    int32_t m[4]; vst1q_s32(m, vreinterpretq_s32_u32(vcgtq_f32(x, y)));
    for (int i = 0; i < 4; i++) CHECK(m[i] == (a[i] > b[i] ? -1 : 0));
    vst1q_f32(o, vbslq_f32(vcgtq_f32(x, y), x, y)); for (int i = 0; i < 4; i++) CHECK(o[i] == (a[i] > b[i] ? a[i] : b[i]));
    vst1q_f32(o, vcvtq_f32_s32(vcvtq_s32_f32(x))); CHECK(o[0] == 1.f && o[1] == -2.f && o[3] == 40.f);
}
static void t_f64(void) {
    double a[2] = {1.25, -8.}, b[2] = {4., 2.}, o[2];
    float64x2_t x = vld1q_f64(a), y = vld1q_f64(b);
    vst1q_f64(o, vaddq_f64(x, y)); CHECK(o[0] == 5.25 && o[1] == -6.);
    vst1q_f64(o, vmulq_f64(x, y)); CHECK(o[0] == 5. && o[1] == -16.);
    vst1q_f64(o, vdivq_f64(x, y)); CHECK(o[0] == 0.3125 && o[1] == -4.);
}
static void t_small(void) {
    int8_t a[16], b[16], o[16]; int16_t h[8], g[8], p[8]; int64_t q[2] = {5, -6}, r[2] = {7, 9}, s[2];
    for (int i = 0; i < 16; i++) { a[i] = (int8_t)(i * 7 - 50); b[i] = (int8_t)(i + 3); }
    vst1q_s8(o, vaddq_s8(vld1q_s8(a), vld1q_s8(b))); for (int i = 0; i < 16; i++) CHECK(o[i] == (int8_t)(a[i] + b[i]));
    vst1q_s8(o, vsubq_s8(vld1q_s8(a), vld1q_s8(b))); for (int i = 0; i < 16; i++) CHECK(o[i] == (int8_t)(a[i] - b[i]));
    for (int i = 0; i < 8; i++) { h[i] = (int16_t)(i * 1000 - 3000); g[i] = (int16_t)(i + 2); }
    vst1q_s16(p, vaddq_s16(vld1q_s16(h), vld1q_s16(g))); for (int i = 0; i < 8; i++) CHECK(p[i] == (int16_t)(h[i] + g[i]));
    vst1q_s16(p, vmulq_s16(vld1q_s16(h), vld1q_s16(g))); for (int i = 0; i < 8; i++) CHECK(p[i] == (int16_t)(h[i] * g[i]));
    vst1q_s64(s, vaddq_s64(vld1q_s64(q), vld1q_s64(r))); CHECK(s[0] == 12 && s[1] == 3);
    vst1q_s64(s, vsubq_s64(vld1q_s64(q), vld1q_s64(r))); CHECK(s[0] == -2 && s[1] == -15);
}
static float32x4_t pass_through(float32x4_t v, float32x4_t w) { return vaddq_f32(v, vmulq_f32(w, w)); }
static void t_call(void) {
    float a[4] = {1, 2, 3, 4}, b[4] = {1, 2, 3, 4}, o[4];
    vst1q_f32(o, pass_through(vld1q_f32(a), vld1q_f32(b)));
    for (int i = 0; i < 4; i++) CHECK(o[i] == a[i] + b[i] * b[i]);
}
int main(void) {
    t_int(); t_uint(); t_f32(); t_f64(); t_small(); t_call();
    printf(fails ? "NEON: %d failures\n" : "NEON: all ok\n", fails);
    return fails != 0;
}
