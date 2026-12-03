/* ABI interop s21: _Float16 provider compiled by ZEROCC. */
// flags: -mavx512f -mavx512fp16
#include <stdarg.h>
_Float16 zc_addh(_Float16 a, _Float16 b) { return a + b; }
_Float16 zc_add9(_Float16 a, _Float16 b, _Float16 c, _Float16 d, _Float16 e,
                 _Float16 f, _Float16 g, _Float16 h, _Float16 i) {
    return a+b+c+d+e+f+g+h+i;
}
double zc_vsumh(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { _Float16 h = va_arg(ap, _Float16); s += (double)h; }
    va_end(ap);
    return s;
}
double zc_vmix(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        double d = va_arg(ap, double);
        _Float16 h = va_arg(ap, _Float16);
        int k = va_arg(ap, int);
        s += d + (double)h + k;
    }
    va_end(ap);
    return s;
}
double zc_vnamed(_Float16 first, ...) {
    va_list ap; va_start(ap, first);
    double s = (double)first;
    s += (double)va_arg(ap, _Float16);
    s += va_arg(ap, double);
    va_end(ap);
    return s;
}
