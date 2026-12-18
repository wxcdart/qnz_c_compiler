/* Sprint 742: AArch32 __bf16 argument read zero (raw emitter) and
 * _Complex _Float16 mixed with plain FP neighbours misplaced.
 * __bf16 now rides one VFP S lane like _Float16 in group placement;
 * _Complex _Float16 is admitted as a core-word competitor so its
 * plain FP neighbours use group S-lane placement on both sides.
 * (__bf16 values move through bit patterns: the ARM reference GCC
 * rejects __bf16 conversions.) */
#if defined(__arm__)
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static double bf_val(__bf16 a) {
    uint16_t u; memcpy(&u, &a, 2);
    uint32_t w = (uint32_t)u << 16; float f; memcpy(&f, &w, 4);
    return f;
}
__attribute__((noinline)) static double f_bf(__bf16 a) { return bf_val(a); }
__attribute__((noinline)) static double f_bf2(float x, __bf16 a, float y) {
    return x + bf_val(a) + y;
}
__attribute__((noinline)) static double f_ch(float x, _Complex _Float16 a,
                                             float y, double d) {
    return x + (double)__real__ a + (double)__imag__ a + y + d;
}

int main(void) {
    union { uint16_t u; __bf16 h; } bu; bu.u = 0x3fc0; /* 1.5f */
    _Complex _Float16 c;
    __real__ c = (_Float16)2.5f;
    __imag__ c = (_Float16)3.5f;
    printf("%g %g %g\n", f_bf(bu.h), f_bf2(1.5f, bu.h, 2.5f),
           f_ch(1.5f, c, 2.5f, 4.5));
    return 0;
}
#else
int main(void) { return 0; }
#endif
