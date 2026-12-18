/* ABI interop s27: decimal providers compiled by ZEROCC. */
/* flags: none */
#include <stdarg.h>

typedef _Decimal32 d32;
typedef _Decimal64 d64;
typedef _Decimal128 d128;
struct D64S { d64 v; int n; };

d32 zc_add32(d32 a, d32 b) { return a + b; }
d64 zc_add64(d64 a, d64 b) { return a + b; }
d128 zc_add128(d128 a, d128 b) { return a + b; }
d64 zc_add9(d64 a, d64 b, d64 c, d64 d, d64 e, d64 f, d64 g, d64 h, d64 i) {
    return a + b + c + d + e + f + g + h + i;
}
struct D64S zc_mks(d64 v, int n) {
    struct D64S s;
    s.v = v;
    s.n = n;
    return s;
}
d64 zc_vsum64(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d64 s = 0.0dd;
    for (int i = 0; i < n; i++) s += va_arg(ap, d64);
    va_end(ap);
    return s;
}
d32 zc_vsum32(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d32 s = 0.0df;
    for (int i = 0; i < n; i++) s += va_arg(ap, d32);
    va_end(ap);
    return s;
}
double zc_cvt(d64 a, int n) { return (double)a + (double)n; }
