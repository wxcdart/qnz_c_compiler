/* ABI interop s26: __bf16 provider compiled by ZEROCC. */
/* flags: none */
#include <stdarg.h>
__bf16 zc_addbf(__bf16 a, __bf16 b) { return a + b; }
__bf16 zc_threebf(__bf16 a, __bf16 b, __bf16 c) { return a + b + c; }
double zc_mixbf(float a, __bf16 b, double c, __bf16 d) {
    return (double)a + (double)b + c + (double)d;
}
double zc_vsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { __bf16 v = va_arg(ap, __bf16); s += (double)v; }
    va_end(ap);
    return s;
}
