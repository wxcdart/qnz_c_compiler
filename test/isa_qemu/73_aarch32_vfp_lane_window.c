/* Sprint 585: plain named float/double arguments on aarch32 are placed
 * by AAPCS-VFP over the full s0..s15 lane file - the 9th..16th floats
 * belong in s8..s15, not on the stack - and only a full lane file (or a
 * double with no aligned pair left) stacks, closing VFP for later
 * arguments. The stacked shapes are aarch32-specific; the rest also
 * exercise the other ISAs' FP overflow paths. */
#include <stdarg.h>

#define F8 float a, float b, float c, float d, float e, float f, float g, float h
#define F8_OK (a == 1.0f && b == 2.0f && c == 3.0f && d == 4.0f && e == 5.0f && f == 6.0f && g == 7.0f && h == 8.0f)
#define F8_ARGS 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f

static __attribute__((noinline)) float sixteen_float(F8, float i, float j, float k, float l,
                                                     float m, float n, float o, float p) {
    return (F8_OK && i == 9.0f && j == 10.0f && k == 11.0f && l == 12.0f &&
            m == 13.0f && n == 14.0f && o == 15.0f) ? p : -1.0f;
}

#if defined(__arm__)
static __attribute__((noinline)) float seventeen_float(F8, float i, float j, float k, float l,
                                                       float m, float n, float o, float p, float q) {
    return (F8_OK && i == 9.0f && p == 16.0f) ? q : -1.0f;
}

static __attribute__((noinline)) double fifteen_float_double_float(
        F8, float i, float j, float k, float l, float m, float n, float o, double dd, float p) {
    return (F8_OK && i == 9.0f && o == 15.0f && p == 16.5f) ? dd : -1;
}
#endif

static __attribute__((noinline)) double seven_double_two_float_double(
        double a, double b, double c, double d, double e, double f, double g,
        float h, float i, double j) {
    return (a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 &&
            h == 8.0f && i == 9.0f) ? j : -1;
}

static __attribute__((noinline)) float variadic_ninth_stack(F8, float i, ...) {
    va_list ap;
    va_start(ap, i);
    int w = va_arg(ap, int), x = va_arg(ap, int), y = va_arg(ap, int), z = va_arg(ap, int);
    double extra = va_arg(ap, double);
    va_end(ap);
    return (F8_OK && w == 21 && x == 22 && y == 23 && z == 24) ? i + (float)extra : -1.0f;
}

int main(void) {
    volatile float i = 90.5f;
    if (sixteen_float(F8_ARGS, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.5f) != 16.5f) return 1;
#if defined(__arm__)
    if (seventeen_float(F8_ARGS, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f, 17.5f) != 17.5f) return 2;
    if (fifteen_float_double_float(F8_ARGS, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 100.25, 16.5f) != 100.25) return 3;
#endif
    if (seven_double_two_float_double(1, 2, 3, 4, 5, 6, 7, 8.0f, 9.0f, 100.5) != 100.5) return 4;
    if (variadic_ninth_stack(F8_ARGS, i, 21, 22, 23, 24, 0.5) != 91.0f) return 5;
    return 0;
}
