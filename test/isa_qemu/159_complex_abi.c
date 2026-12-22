/* Sprint 974: floating _Complex placement shapes - named and anonymous
 * variadic float/double/long double, spill past the FP window, returns,
 * scalar-to-complex conversion, and local long double part set/read.
 * Output is identical on all five ISAs (the split-TU GCC differential
 * lives in test/abi_interop/complex_abi). */
#include <stdio.h>
#include <stdarg.h>

static int chk_f(float _Complex v) { return (__real__ v == 1.5f ? 0 : 1) | (__imag__ v == -2.25f ? 0 : 2); }
static int chk_d(double _Complex v) { return (__real__ v == 3.25 ? 0 : 1) | (__imag__ v == -7.5 ? 0 : 2); }
static int chk_ld(long double _Complex v) { return (__real__ v == 9.5L ? 0 : 1) | (__imag__ v == -4.25L ? 0 : 2); }

__attribute__((noinline)) int n_f(float _Complex v, int tag, ...) {
    va_list ap; va_start(ap, tag); int t = va_arg(ap, int); va_end(ap);
    return chk_f(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8);
}
__attribute__((noinline)) int n_ld(long double _Complex v, int tag, ...) {
    va_list ap; va_start(ap, tag); int t = va_arg(ap, int); va_end(ap);
    return chk_ld(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8);
}
__attribute__((noinline)) int a_f(int tag, ...) {
    va_list ap; va_start(ap, tag);
    float _Complex v = va_arg(ap, float _Complex); int t = va_arg(ap, int); va_end(ap);
    return chk_f(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8);
}
__attribute__((noinline)) int a_d(int tag, ...) {
    va_list ap; va_start(ap, tag);
    double _Complex v = va_arg(ap, double _Complex); int t = va_arg(ap, int); va_end(ap);
    return chk_d(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8);
}
__attribute__((noinline)) int a_ld(int tag, ...) {
    va_list ap; va_start(ap, tag);
    long double _Complex v = va_arg(ap, long double _Complex); int t = va_arg(ap, int); va_end(ap);
    return chk_ld(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8);
}
__attribute__((noinline)) int sp_d(double a, double b, double c, double d,
                                   double e, double f, double g,
                                   double _Complex v, int tag, ...) {
    va_list ap; va_start(ap, tag); int t = va_arg(ap, int); va_end(ap);
    return chk_d(v) | (tag == 41 ? 0 : 4) | (t == 73 ? 0 : 8) |
           (a + b + c + d + e + f + g == 28.0 ? 0 : 16);
}
__attribute__((noinline)) float _Complex ret_f(float _Complex v) { return v; }
__attribute__((noinline)) long double _Complex ret_ld(long double _Complex v) { return v; }
__attribute__((noinline)) long double _Complex ret_scalar(void) { return 9.5L; }

int main(void) {
    float _Complex vf; __real__ vf = 1.5f; __imag__ vf = -2.25f;
    double _Complex vd; __real__ vd = 3.25; __imag__ vd = -7.5;
    long double _Complex vld; __real__ vld = 9.5L; __imag__ vld = -4.25L;
    long double _Complex w = vld + vld;
    long double x = 9.5L;
    long double _Complex from_scalar = x;
    printf("%d %d %d %d %d %d %d %d %d\n",
           n_f(vf, 41, 73), n_ld(vld, 41, 73),
           a_f(41, vf, 73), a_d(41, vd, 73), a_ld(41, vld, 73),
           sp_d(1, 2, 3, 4, 5, 6, 7, vd, 41, 73),
           chk_f(ret_f(vf)), chk_ld(ret_ld(vld)),
           ((__real__ w == 19.0L ? 0 : 1) | (__imag__ w == -8.5L ? 0 : 2)) |
           (((__real__ from_scalar == 9.5L ? 0 : 1) |
             (__imag__ from_scalar == 0.0L ? 0 : 2)) << 2) |
           (((__real__ ret_scalar() == 9.5L ? 0 : 1) |
             (__imag__ ret_scalar() == 0.0L ? 0 : 2)) << 4));
    return 0;
}
