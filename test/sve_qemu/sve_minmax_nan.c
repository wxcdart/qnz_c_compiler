/* SVE f32/f64 min/max reduction, native and fixed-width fallback. */
#include <arm_sve.h>
#include <stdint.h>
#include <string.h>

#define CHECKER(name, FP, U, LANES, whilelt, ptrue, V, ld1, maxv, minv) \
static __attribute__((noinline)) int name(int n, const U *raw, U high, U low) { \
    FP array[LANES]; \
    memcpy(array, raw, sizeof array); \
    V v = ld1(ptrue(), array); \
    svbool_t pg = whilelt(0, n); \
    FP mx = maxv(pg, v), mn = minv(pg, v); \
    U x, y; \
    memcpy(&x, &mx, sizeof x); \
    memcpy(&y, &mn, sizeof y); \
    return ((x ^ high) | (y ^ low)) == 0; \
}

CHECKER(check32, float, uint32_t, 16, svwhilelt_b32_s32, svptrue_b32,
        svfloat32_t, svld1_f32, svmaxv_f32, svminv_f32)
CHECKER(check64, double, uint64_t, 8, svwhilelt_b64_s32, svptrue_b64,
        svfloat64_t, svld1_f64, svmaxv_f64, svminv_f64)

int main(void) {
    static const uint32_t a32[16] = {0x3f800000, 0x7f800567};
    static const uint64_t a64[8] = {0x3ff0000000000000ULL, 0x7ff0000000000567ULL};
    if (!check32(2, a32, 0x7fc00567, 0x7fc00567)) return 1;
    if (!check64(2, a64, 0x7ff8000000000567ULL, 0x7ff8000000000567ULL)) return 2;
    if (!check32(1, a32, a32[0], a32[0]) || !check64(1, a64, a64[0], a64[0])) return 3;
    if (!check32(0, a32, 0xff800000, 0x7f800000) ||
        !check64(0, a64, 0xfff0000000000000ULL, 0x7ff0000000000000ULL)) return 4;

    static const uint32_t q32[16] = {0xffc00123, 0x3f800000};
    static const uint64_t q64[8] = {0xfff8000000000123ULL, 0x3ff0000000000000ULL};
    if (!check32(2, q32, q32[0], q32[0]) || !check64(2, q64, q64[0], q64[0])) return 5;

    static const uint32_t pair32[16] = {0x7fc00123, 0x7f800567, 0x7f800789, 0};
    static const uint64_t pair64[8] = {0x7ff8000000000123ULL, 0x7ff0000000000567ULL,
                                      0x7ff0000000000789ULL, 0};
    /* The left pair selects and quiets its sNaN, then wins over the
     * right pair's quieted sNaN rather than over a raw signaling operand. */
    if (!check32(4, pair32, 0x7fc00567, 0x7fc00567)) return 6;
    if (svcntd() >= 4 && !check64(4, pair64, 0x7ff8000000000567ULL, 0x7ff8000000000567ULL)) return 7;
    static const uint32_t split32[16] = {0x7fc00123, 0x3f800000, 0x7f800567, 0};
    if (!check32(4, split32, 0x7fc00123, 0x7fc00123)) return 8;

    static const uint32_t z32[16] = {0x80000000, 0};
    static const uint64_t z64[8] = {0, 0x8000000000000000ULL};
    if (!check32(2, z32, 0, 0x80000000) ||
        !check64(2, z64, 0, 0x8000000000000000ULL)) return 9;
    static const uint32_t finite[16] = {0xc0400000, 0x3f800000, 0x40000000, 0xc0000000};
    if (!check32(4, finite, 0x40000000, 0xc0400000)) return 10;
    return 0;
}
