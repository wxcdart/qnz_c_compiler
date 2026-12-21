/* The TLS backend must receive float bits, not the low bytes of a double. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static _Thread_local float positive = 1.25f;
_Thread_local float negative = -2.5;
static _Thread_local float zero = -0.0f;

static uint32_t float_bits(const float *value) {
    uint32_t bits;
    memcpy(&bits, value, sizeof(bits));
    return bits;
}

int main(void) {
    uint32_t a = float_bits(&positive);
    uint32_t b = float_bits(&negative);
    uint32_t z = float_bits(&zero);
    printf("%08x %08x %08x\n", (unsigned int)a, (unsigned int)b, (unsigned int)z);
    return a != 0x3fa00000u || b != 0xc0200000u || z != 0x80000000u;
}
