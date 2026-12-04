/* ABI interop s23: _Float32/_Float32x provider compiled by ZEROCC. */
/* flags: none */
#include <stdarg.h>
_Float32 zc_add32(_Float32 a, _Float32 b) { return a + b; }
_Float32x zc_add32x(_Float32x a, _Float32x b) { return a + b; }
double zc_mix32(_Float32 a, _Float32x b, _Float32 c) {
    return (double)a + (double)b + (double)c;
}
double zc_vmix32(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        _Float32 a = va_arg(ap, _Float32);
        _Float32x b = va_arg(ap, _Float32x);
        int k = va_arg(ap, int);
        s += (double)a + (double)b + k;
    }
    va_end(ap);
    return s;
}
