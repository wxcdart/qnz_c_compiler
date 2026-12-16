#include <stdarg.h>
#include "cases.h"

static uint32_t half_bits(_Float16 h) {
    uint16_t b;
    __builtin_memcpy(&b, &h, sizeof b);
    return b;
}

_Float16 var_ret(int which, ...) {
    return which ? (_Float16)2.25 : (_Float16)-3.5;
}

/* Anonymous half in a register save slot (after tag) and another in the
 * overflow area after an 8-byte-aligned double. */
uint32_t anon_args(int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    _Float16 a = va_arg(ap, _Float16);
    int i = va_arg(ap, int);
    double d = va_arg(ap, double);
    _Float16 b = va_arg(ap, _Float16);
    int j = va_arg(ap, int);
    va_end(ap);
    if (tag != 17) return 1;
    if (half_bits(a) != 0x4080) return 2;
    if (i != 19) return 3;
    if (d != 8.25) return 4;
    if (half_bits(b) != 0xc300) return 5;
    if (j != -37) return 6;
    return 0;
}

/* A named half parameter in a variadic prototype consumes a core word,
 * and the following anonymous half reads from the next one. */
uint32_t named_half(_Float16 a, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    _Float16 b = va_arg(ap, _Float16);
    int i = va_arg(ap, int);
    va_end(ap);
    if (half_bits(a) != 0x4080) return 1;
    if (tag != 21) return 2;
    if (half_bits(b) != 0xc300) return 3;
    if (i != 15) return 4;
    return 0;
}

/* Four named ints fill r0-r3, so both halves arrive on the caller stack. */
uint32_t stack_halves(int a, int b, int c, int d, ...) {
    va_list ap;
    va_start(ap, d);
    _Float16 h1 = va_arg(ap, _Float16);
    _Float16 h2 = va_arg(ap, _Float16);
    int i = va_arg(ap, int);
    va_end(ap);
    if (a != 1 || b != 2 || c != 3 || d != 4) return 1;
    if (half_bits(h1) != 0x4080) return 2;
    if (half_bits(h2) != 0xc300) return 3;
    if (i != 9) return 4;
    return 0;
}
