/* va_arg(ap, __m128) on x86-64 System V: vectors from the xmm save area and the
 * overflow area, mixed with int/double args, and a va_list handed to a helper. */
#include <stdio.h>
#include <stdarg.h>
#include <immintrin.h>

static void show(const char *tag, __m128 v) {
    float t[4]; _mm_storeu_ps(t, v);
    printf("%s %g %g %g %g\n", tag, t[0], t[1], t[2], t[3]);
}
__attribute__((noinline)) static __m128 sum_vec(int n, ...) {
    va_list ap; va_start(ap, n);
    __m128 s = _mm_setzero_ps();
    for (int i = 0; i < n; i++) s = _mm_add_ps(s, va_arg(ap, __m128));
    va_end(ap);
    return s;
}
__attribute__((noinline)) static double mixed(int n, ...) {
    va_list ap; va_start(ap, n);
    double acc = 0;
    for (int i = 0; i < n; i++) {
        int k = va_arg(ap, int);
        double d = va_arg(ap, double);
        __m128 v = va_arg(ap, __m128);
        long l = va_arg(ap, long);
        float t[4]; _mm_storeu_ps(t, v);
        acc += k * d + t[0] + 10 * t[1] + 100 * t[2] + 1000 * t[3] + l;
    }
    va_end(ap);
    return acc;
}
static __m128 vhelper(int n, va_list ap) {
    __m128 s = _mm_setzero_ps();
    for (int i = 0; i < n; i++) s = _mm_add_ps(s, va_arg(ap, __m128));
    return s;
}
__attribute__((noinline)) static __m128 via_list(int n, ...) {
    va_list ap; va_start(ap, n);
    __m128 r = vhelper(n, ap);
    va_end(ap);
    return r;
}
__attribute__((noinline)) static int named_then(__m128 a, int n, ...) {
    va_list ap; va_start(ap, n);
    float t[4]; int tot = (int)(_mm_cvtss_f32(a));
    for (int i = 0; i < n; i++) { __m128 v = va_arg(ap, __m128); _mm_storeu_ps(t, v); tot += (int)(t[0] + t[3]); }
    va_end(ap);
    return tot;
}
int main(void) {
    __m128 a = _mm_set_ps(4, 3, 2, 1), b = _mm_set_ps(8, 7, 6, 5), c = _mm_set1_ps(2);
    show("2", sum_vec(2, a, b));
    show("8", sum_vec(8, a, b, c, a, b, c, a, b));            /* all in registers */
    show("9", sum_vec(9, a, b, c, a, b, c, a, b, c));          /* one in the overflow area */
    show("12", sum_vec(12, a, b, c, a, b, c, a, b, c, a, b, c));
    printf("mixed %g\n", mixed(1, 3, 1.5, a, 7L));
    printf("mixed3 %g\n", mixed(3, 1, 0.5, a, 1L, 2, 1.5, b, 2L, 3, 2.5, c, 3L));
    show("list", via_list(5, a, b, c, a, b));
    show("list10", via_list(10, a, b, c, a, b, c, a, b, c, a));
    printf("named %d\n", named_then(a, 3, b, c, a));
    return 0;
}
