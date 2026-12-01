/* ABI interop s16: zerocc-side __m128 provider. */
#include <immintrin.h>
float zc_vsum(__m128 a, double d, __m128 b, int k) {
    float t[4], u[4];
    _mm_storeu_ps(t, a); _mm_storeu_ps(u, b);
    return t[0] + t[1] * 2 + t[2] * 3 + t[3] * 4 + u[0] + u[1] + u[2] + u[3] + (float)d + (float)k - 1.0f - 5.0f + 5.0f - 1.0f;
}
float zc_vmany(__m128 a, __m128 b, __m128 c, __m128 d, __m128 e, __m128 f) {
    __m128 s = _mm_add_ps(_mm_add_ps(_mm_add_ps(a, b), _mm_add_ps(c, d)), _mm_add_ps(e, f));
    float t[4];
    _mm_storeu_ps(t, s);
    return t[0] + t[1] + t[2] + t[3] - 12.0f;
}
__m128 zc_vadd(__m128 a, __m128 b) { return _mm_add_ps(a, b); }
