/* ABI interop s24: _Float64 provider compiled by GCC. */
/* flags: none */
#include <stdarg.h>
_Float64 gc_add64(_Float64 a, _Float64 b) { return a + b; }
double gc_vsum64(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { _Float64 v = va_arg(ap, _Float64); s += (double)v; }
    va_end(ap);
    return s;
}
