/* Sprint 585: on aarch32 the 9th/10th floats belong in s8/s9
 * (AAPCS-VFP s0..s15), not on the stack; see 73 for the full lane file.
 * Sprint 584: named float arguments past the fa register window keep their
 * raw single-precision bits through the integer argument stream (RV32: the
 * remaining a-registers, then the stack), and mixed float/double/int
 * interleavings keep every argument at its own boundary. Exercise GP
 * overflow, stack overflow, interleaving and float returns. */
#define F8 float a, float b, float c, float d, float e, float f, float g, float h
#define F8_OK (a == 1.0f && b == 2.0f && c == 3.0f && d == 4.0f && e == 5.0f && f == 6.0f && g == 7.0f && h == 8.0f)
#define F8_ARGS 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f

static __attribute__((noinline)) float ninth_float(F8, float i) {
    return F8_OK ? i : -1.0f;
}

static __attribute__((noinline)) float ninth_tenth_float(F8, float i, float j) {
    return F8_OK ? i + j : -1.0f;
}

static __attribute__((noinline)) float stack_float(int p, int q, int r, int s, int t, int u, int v, int w,
                                                   F8, float i) {
    return (p == 11 && q == 12 && r == 13 && s == 14 && t == 15 && u == 16 && v == 17 && w == 18 && F8_OK)
               ? i
               : -1.0f;
}

static __attribute__((noinline)) float interleaved(float f1, int i1, float f2, int i2, float f3, int i3,
                                                   float f4, int i4, float f5, int i5, float f6, int i6,
                                                   float f7, int i7, float f8, int i8, float f9, double d) {
    return (f1 == 1.0f && i1 == 11 && f2 == 2.0f && i2 == 12 && f3 == 3.0f && i3 == 13 &&
            f4 == 4.0f && i4 == 14 && f5 == 5.0f && i5 == 15 && f6 == 6.0f && i6 == 16 &&
            f7 == 7.0f && i7 == 17 && f8 == 8.0f && i8 == 18 && f9 == 9.0f && d == 1000.0)
               ? f9
               : -1.0f;
}

#include <stdarg.h>

static __attribute__((noinline)) float variadic_ninth(F8, float i, ...) {
    va_list ap;
    va_start(ap, i);
    double extra = va_arg(ap, double);
    va_end(ap);
    return F8_OK ? i + (float)extra : -1.0f;
}

static __attribute__((noinline)) double variadic_ninth_double(double a, double b, double c, double d,
                                                              double e, double f, double g, double h,
                                                              double i, ...) {
    va_list ap;
    va_start(ap, i);
    double extra = va_arg(ap, double);
    va_end(ap);
    return (a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 && h == 8)
               ? i + extra
               : -1;
}

int main(void) {
    volatile float i = 90.5f, j = 9.5f;
    if (ninth_float(F8_ARGS, i) != 90.5f) return 1;
    if (ninth_tenth_float(F8_ARGS, i, j) != 100.0f) return 2;
    if (stack_float(11, 12, 13, 14, 15, 16, 17, 18, F8_ARGS, i) != 90.5f) return 3;
    if (interleaved(1.0f, 11, 2.0f, 12, 3.0f, 13, 4.0f, 14, 5.0f, 15, 6.0f, 16,
                    7.0f, 17, 8.0f, 18, 9.0f, 1000.0) != 9.0f) return 4;
    if (variadic_ninth(F8_ARGS, i, 0.5) != 91.0f) return 5;
    if (variadic_ninth_double(1, 2, 3, 4, 5, 6, 7, 8, 9.25, 0.5) != 9.75) return 6;
    return 0;
}
