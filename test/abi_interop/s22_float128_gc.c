/* ABI interop s22: __float128 provider compiled by GCC. */
/* flags: none */
#include <stdarg.h>
__float128 gc_add128(__float128 a, __float128 b) { return a + b; }
__float128 gc_three128(__float128 a, __float128 b, __float128 c) {
    return a + b + c;
}
double gc_vsum128(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { __float128 h = va_arg(ap, __float128); s += (double)h; }
    va_end(ap);
    return s;
}
double gc_vmix128(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        double d = va_arg(ap, double);
        __float128 h = va_arg(ap, __float128);
        int k = va_arg(ap, int);
        s += d + (double)h + k;
    }
    va_end(ap);
    return s;
}
