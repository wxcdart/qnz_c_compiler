/* ABI interop s21: zerocc-side _Float16 variadic provider. */
#include <stdarg.h>
double zc_hvsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float16);
    va_end(ap);
    return s;
}
double zc_hvmix(_Float16 first, int n, ...) {
    va_list ap; va_start(ap, n);
    double s = (double)first;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float16);
    va_end(ap);
    return s;
}
