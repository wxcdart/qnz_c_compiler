#include "cases.h"
static unsigned half_bits(const _Float16 *x) {
    uint16_t bits;
    __builtin_memcpy(&bits, x, sizeof bits);
    return bits;
}
uint32_t narrow_half(double x) {
    _Float16 h = (_Float16)x;
    return half_bits(&h);
}
double widen_half(unsigned x) {
    uint16_t bits = (uint16_t)x;
    _Float16 h;
    __builtin_memcpy(&h, &bits, sizeof bits);
    return (double)h;
}
uint32_t mixed_half(float a, double d, _Float16 h, float f, int i) {
    if (a != 1.25f || d != 4.25 || f != 5.25f || i != 139) return 0x10000u;
    unsigned bits = half_bits(&h);
    if (bits == 0x4080 && (double)h != 2.25) return 0x20000u;
    return bits;
}
uint32_t spilled_half(FULL_S_ARGS, _Float16 h, float f, double d, int i) {
    if (a0 != 1.0f || a1 != 2.0f || a2 != 3.0f || a3 != 4.0f ||
        a4 != 5.0f || a5 != 6.0f || a6 != 7.0f || a7 != 8.0f ||
        a8 != 9.0f || a9 != 10.0f || a10 != 11.0f || a11 != 12.0f ||
        a12 != 13.0f || a13 != 14.0f || a14 != 15.0f || a15 != 16.0f ||
        f != -7.5f || d != 81.25 || i != -759) return 0x10000u;
    return half_bits(&h);
}
