#include <stdarg.h>
#include "cases.h"
static unsigned object_bits(const volatile _Float16 *h) {
    uint16_t b;
    const volatile unsigned char *src = (const volatile unsigned char *)h;
    unsigned char *dst = (unsigned char *)&b;
    for (unsigned i = 0; i < sizeof b; ++i) dst[i] = src[i];
    return b;
}
_Float16 fixed_bits(unsigned bits) {
    uint16_t b = (uint16_t)bits;
    _Float16 h;
    __builtin_memcpy(&h, &b, sizeof b);
    return h;
}
_Float16 var_bits(unsigned bits, ...) {
    uint16_t b = (uint16_t)bits;
    _Float16 h;
    __builtin_memcpy(&h, &b, sizeof b);
    return h;
}
unsigned materialize_param(_Float16 h) {
    volatile _Float16 local = h;
    return object_bits(&local);
}
unsigned materialize_anon(unsigned tag, ...) {
    va_list ap;
    va_start(ap, tag);
    volatile _Float16 local = va_arg(ap, _Float16);
    va_end(ap);
    return object_bits(&local);
}
