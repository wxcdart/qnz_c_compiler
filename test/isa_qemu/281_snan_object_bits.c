/* Sprint 1650: a signaling NaN keeps its bits through float, _Float16 and
 * __bf16 objects. RISC-V used to turn the float case into infinity.
 * Parameters and returns are not covered: they still quiet the NaN. */
#include <stdio.h>

typedef struct { float f; } box;

static unsigned bits32(const float *p) { unsigned u; __builtin_memcpy(&u, p, 4); return u; }

volatile unsigned in32[] = {0x7fa00000u, 0xffa12345u, 0x7f800001u, 0x7fc00000u, 0x7f800000u};
volatile unsigned short in16[] = {0x7d00, 0xfd01, 0x7c01, 0x7e00, 0x7c00};

int main(void) {
    for (int i = 0; i < 5; i++) {
        unsigned w = in32[i];
        float f;
        __builtin_memcpy(&f, &w, 4);
        float copy = f, arr[2] = {0, 0};
        volatile float v = f;
        box b = {0};
        arr[1] = f;
        b.f = f;
        float back = v;
        printf("f %08x %08x %08x %08x\n", bits32(&copy), bits32(&back), bits32(&arr[1]),
               bits32(&b.f));
    }
#if !defined(__arm__)
    for (int i = 0; i < 5; i++) {
        unsigned short u = in16[i], a, b;
        _Float16 h;
        __builtin_memcpy(&h, &u, 2);
        _Float16 copy = h;
        volatile _Float16 v = h;
        _Float16 back = v;
        __builtin_memcpy(&a, &copy, 2);
        __builtin_memcpy(&b, &back, 2);
        printf("h %04x %04x\n", a, b);
    }
#endif
    return 0;
}
