/* ABI interop s26: __bf16 provider compiled by GCC. */
/* flags: none */
#include <stdarg.h>
__bf16 gc_addbf(__bf16 a, __bf16 b) { return a + b; }
__bf16 gc_add9bf(__bf16 a, __bf16 b, __bf16 c, __bf16 d, __bf16 e,
                 __bf16 f, __bf16 g, __bf16 h, __bf16 i) {
    return a + b + c + d + e + f + g + h + i;
}
double gc_vsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { __bf16 v = va_arg(ap, __bf16); s += (double)v; }
    va_end(ap);
    return s;
}
double gc_vmix(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        double d = va_arg(ap, double);
        __bf16 v = va_arg(ap, __bf16);
        int k = va_arg(ap, int);
        s += d + (double)v + k;
    }
    va_end(ap);
    return s;
}
