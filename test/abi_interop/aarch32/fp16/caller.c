#include "cases.h"
static uint32_t (*volatile indirect)(float, double, _Float16, float, int) = mixed_half;
static uint64_t dbits(double d) {
    uint64_t bits;
    __builtin_memcpy(&bits, &d, sizeof bits);
    return bits;
}
int main(void) {
    if (narrow_half(2.25) != 0x4080 || narrow_half(-0.0) != 0x8000 || narrow_half(65504.) != 0x7bff || narrow_half(65520.) != 0x7c00) return 1;
    if (narrow_half(0x1p-24) != 1 || narrow_half(0x1p-25) != 0 || narrow_half(0x1.0000000000001p-25) != 1) return 2;
    if (narrow_half(0x1.002p0) != 0x3c00 || narrow_half(0x1.0020000000001p0) != 0x3c01) return 3;
    if (widen_half(0x4080) != 2.25 || widen_half(1) != 0x1p-24 || widen_half(0x7bff) != 65504.) return 4;
    if (dbits(widen_half(0x8000)) != 0x8000000000000000ULL) return 5;
    volatile double input = 2.25;
    if (mixed_half(1.25f, 4.25, (_Float16)input, 5.25f, 139) != 0x4080) return 6;
    if (indirect(1.25f, 4.25, input, 5.25f, 139) != 0x4080) return 7;
    if (spilled_half(FULL_S_VALUES, (_Float16)input, -7.5f, 81.25, -759) != 0x4080) return 8;
    uint16_t raw = 0x7d00;
    _Float16 h;
    __builtin_memcpy(&h, &raw, sizeof raw);
    if (mixed_half(1.25f, 4.25, h, 5.25f, 139) != 0x7d00) return 9;
    if (spilled_half(FULL_S_VALUES, h, -7.5f, 81.25, -759) != 0x7d00) return 10;
    return 0;
}
