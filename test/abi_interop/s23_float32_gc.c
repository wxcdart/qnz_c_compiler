/* ABI interop s23: _Float32/_Float32x provider compiled by GCC. */
/* flags: none */
#include <stdarg.h>
_Float32 gc_add32(_Float32 a, _Float32 b) { return a + b; }
_Float32x gc_add32x(_Float32x a, _Float32x b) { return a + b; }
double gc_vsum32(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { _Float32 v = va_arg(ap, _Float32); s += (double)v; }
    va_end(ap);
    return s;
}
