/* ABI interop s18: zc-side __m256 provider. */
// flags: -mavx
#include <immintrin.h>
float zc_vsum(__m256 a, double d, __m256 b, int k, __m128 m) {
    float t[8], u[8], w[4];
    _mm256_storeu_ps(t, a); _mm256_storeu_ps(u, b); _mm_storeu_ps(w, m);
    float s = 0;
    for (int i = 0; i < 8; i++) s += t[i] * (i + 1) + u[i];
    return s + (float)d + (float)k + w[0] + w[3];
}
float zc_v8(__m256 a, __m256 b, __m256 c, __m256 d, __m256 e, __m256 f, __m256 g, __m256 h) {
    __m256 s = _mm256_add_ps(_mm256_add_ps(_mm256_add_ps(a, b), _mm256_add_ps(c, d)),
                             _mm256_add_ps(_mm256_add_ps(e, f), _mm256_add_ps(g, h)));
    float t[8], r = 0;
    _mm256_storeu_ps(t, s);
    for (int i = 0; i < 8; i++) r += t[i] * (i + 1);
    return r;
}
__m256 zc_vadd(__m256 a, __m256 b) { return _mm256_add_ps(a, b); }
__m256 zc_vpass(__m256 a) { return a; }
__m256d zc_vmul(__m256d a, __m256d b) { return _mm256_mul_pd(a, b); }
