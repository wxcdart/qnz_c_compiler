/* ABI interop s27: decimal providers compiled by GCC. */
/* flags: none */
#include <stdarg.h>

typedef _Decimal32 d32;
typedef _Decimal64 d64;
typedef _Decimal128 d128;
struct D64S { d64 v; int n; };

d64 gc_add64(d64 a, d64 b) { return a + b; }
d32 gc_add32(d32 a, d32 b) { return a + b; }
d128 gc_add128(d128 a, d128 b) { return a + b; }
d64 gc_mix(int n, d64 a, double b, d32 c, d128 d) {
    return a + (d64)b + (d64)c + (d64)d + (d64)n;
}
d64 gc_vsum64(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d64 s = 0.0dd;
    for (int i = 0; i < n; i++) s += va_arg(ap, d64);
    va_end(ap);
    return s;
}
d128 gc_vsum128(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d128 s = 0.0dl;
    for (int i = 0; i < n; i++) s += va_arg(ap, d128);
    va_end(ap);
    return s;
}
