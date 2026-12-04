/* _FloatN spelling regressions (ABI audit item 1):
 * 1. Functions returning _Float32/_Float64/_Float32x must return the
 *    FP value - the builtin-typedef registry originally lacked the
 *    _FloatN names, so the return-type resolution in jit/compile.c
 *    defaulted them to int and the return path emitted cvttsd2si
 *    (1.5f32 + 2.25f32 came back as 3).
 * 2. _Float32 variadic arguments are NOT default-promoted to double
 *    (C23): the caller must place the float in the FP stream and
 *    va_arg(ap, _Float32) reads it back as a float (gcc behavior,
 *    cross-checked in test/abi_interop/s23_float32.c). */
#include <stdio.h>
#include <stdarg.h>
_Float32 add32(_Float32 a, _Float32 b) { return a + b; }
_Float64 add64(_Float64 a, _Float64 b) { return a + b; }
_Float32x add32x(_Float32x a, _Float32x b) { return a + b; }
static double vsum32(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float32);
    va_end(ap);
    return s;
}
static double vsum32_ovf(int n, ...) {  /* 8+ args: overflow area too */
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float32);
    va_end(ap);
    return s;
}
int main(void) {
    char out[256]; int n = 0;
    n += sprintf(out + n, "%.2f ", (double)add32(1.5f32, 2.25f32));
    n += sprintf(out + n, "%.2f ", (double)add64(1.5f64, 2.25f64));
    n += sprintf(out + n, "%.2f ", (double)add32x(2.5f32x, 3.5f32x));
    _Float32 x = 1.0f32, y = 2.0f32;
    n += sprintf(out + n, "%.2f ", vsum32(3, x, y, 3.0f32));
    n += sprintf(out + n, "%.2f ", vsum32(2, x + y, 4.0f32));
    n += sprintf(out + n, "%.2f", vsum32_ovf(9, 1.0f32, 2.0f32, 3.0f32, 4.0f32,
                                             5.0f32, 6.0f32, 7.0f32, 8.0f32, 9.0f32));
    printf("%s\n", out);
    const char *want = "3.75 3.75 6.00 6.00 7.00 45.00";
    for (int i = 0; want[i]; i++) if (out[i] != want[i]) { printf("FAIL: %s\n", out); return 1; }
    printf("floatn spelling ok\n");
    return 0;
}
