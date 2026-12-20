/* Sprint 877: RV32/RV64 float-to-model widening must keep the source sign. */
#include <stdint.h>
#include <stdio.h>

static volatile union { uint32_t word; float f; } values[] = {
    {0xffc12345u}, {0x7fc12345u}, {0x80000000u}, {0x00000000u},
    {0xff800000u}, {0x7f800000u}, {0x80000001u}, {0x00000001u},
    {0xbfc00000u}, {0x3fc00000u},
};

static __attribute__((noinline)) int classify(float v) {
    return __builtin_signbitf(v) != 0;
}

int main(void) {
    for (unsigned i = 0; i < sizeof values / sizeof *values; i++) {
        unsigned negative = (i & 1) == 0;
        if ((__builtin_signbitf(values[i].f) != 0) != negative) return 1;
        if ((__builtin_signbit(values[i].f) != 0) != negative) return 2;
        /* Keep the direct classification check separate from float stores:
         * on RISC-V, a floating arithmetic/conversion result may canonicalize. */
        if (i >= 2 && classify(values[i].f) != negative) return 3;
    }
    puts("ok");
    return 0;
}
