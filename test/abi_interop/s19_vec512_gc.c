/* ABI interop s19: gc-side __m512 provider. */
// flags: -mavx -mavx512f
#include <immintrin.h>
float gc_vsum(__m512 a, double d, __m512 b, int k, __m256 m) {
    float t[16], u[16], w[8];
    _mm512_storeu_ps(t, a); _mm512_storeu_ps(u, b); _mm256_storeu_ps(w, m);
    float s = 0;
    for (int i = 0; i < 16; i++) s += t[i] * (i + 1) + u[i];
    return s + (float)d + (float)k + w[0] + w[7];
}
float gc_v8(__m512 a, __m512 b, __m512 c, __m512 d, __m512 e, __m512 f, __m512 g, __m512 h) {
    __m512 s = _mm512_add_ps(_mm512_add_ps(_mm512_add_ps(a, b), _mm512_add_ps(c, d)),
                             _mm512_add_ps(_mm512_add_ps(e, f), _mm512_add_ps(g, h)));
    float t[16], r = 0;
    _mm512_storeu_ps(t, s);
    for (int i = 0; i < 16; i++) r += t[i] * (i + 1);
    return r;
}
__m512 gc_vadd(__m512 a, __m512 b) { return _mm512_add_ps(a, b); }
__m512 gc_vpass(__m512 a) { return a; }
__m512d gc_vmul(__m512d a, __m512d b) { return _mm512_mul_pd(a, b); }
