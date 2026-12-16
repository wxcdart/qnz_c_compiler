#include "cases.h"
static unsigned object_bits(const volatile _Float16 *h) {
    uint16_t b;
    const volatile unsigned char *src = (const volatile unsigned char *)h;
    unsigned char *dst = (unsigned char *)&b;
    for (unsigned i = 0; i < sizeof b; ++i) dst[i] = src[i];
    return b;
}
int main(void) {
    static const uint16_t cases[] = {0x7d00, 0xfc01, 0x7e35, 0x8000, 0x0001, 0x4080};
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        uint16_t n = cases[i];
        _Float16 h;
        __builtin_memcpy(&h, &n, sizeof n);
        volatile _Float16 f = fixed_bits(n);
        volatile _Float16 v = var_bits(n, 99);
        volatile _Float16 a;
        a = fixed_bits(n);
        if (object_bits(&f) != n) return 1;
        if (object_bits(&v) != n) return 2;
        if (object_bits(&a) != n) return 3;
        if (materialize_param(h) != n) return 4;
#ifdef GCC_CALLS_ZEROCC
        if (materialize_anon(17, h) != n) return 5;
#endif
    }
    volatile double midpoint_plus = 0x1.0020000000001p0;
    volatile _Float16 narrowed = midpoint_plus;
    volatile _Float16 sum = fixed_bits(0x3c00);
    sum += 0.5;
    if (object_bits(&narrowed) != 0x3c01) return 6;
    if (object_bits(&sum) != 0x3e00) return 7;
    return 0;
}
