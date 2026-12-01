/* ABI interop s17: zerocc-side provider (8+ FP args). */
#include <immintrin.h>
double zc_f8(double a, double b, double c, double d, double e, double f, double g, double h, double i) {
    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i;
}
float zc_v8(__m128 a, __m128 b, __m128 c, __m128 d, __m128 e, __m128 f, __m128 g, __m128 h) {
    float t[4], u[4];
    _mm_storeu_ps(t, _mm_add_ps(_mm_add_ps(a, b), _mm_add_ps(_mm_add_ps(c, d), _mm_add_ps(e, f))));
    _mm_storeu_ps(u, _mm_add_ps(g, h));
    return t[0] + 2*u[1] + t[2] + u[3];
}
