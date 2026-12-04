/* ABI interop s24: _Float64 provider compiled by ZEROCC. */
/* flags: none */
#include <stdarg.h>
_Float64 zc_add64(_Float64 a, _Float64 b) { return a + b; }
_Float64 zc_three64(_Float64 a, _Float64 b, _Float64 c) { return a + b + c; }
double zc_vmix64(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        _Float64 a = va_arg(ap, _Float64);
        double d = va_arg(ap, double);
        int k = va_arg(ap, int);
        s += (double)a + d + k;
    }
    va_end(ap);
    return s;
}
