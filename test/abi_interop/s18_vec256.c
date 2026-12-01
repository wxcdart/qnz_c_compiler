/* ABI interop s18: __m256 by-value args and returns in YMM (shared main, compiled by BOTH compilers)
 * expect: 221.50
 * expect: 221.50
 * expect: 888.00
 * expect: 888.00
 * expect: 222.00
 * expect: 222.00
 * expect: 20.00
 * expect: 20.00
 */
// flags: -mavx
#include <stdio.h>
#include <immintrin.h>
float zc_vsum(__m256, double, __m256, int, __m128);
float gc_vsum(__m256, double, __m256, int, __m128);
float zc_v8(__m256, __m256, __m256, __m256, __m256, __m256, __m256, __m256);
float gc_v8(__m256, __m256, __m256, __m256, __m256, __m256, __m256, __m256);
__m256 zc_vadd(__m256, __m256); __m256 gc_vadd(__m256, __m256);
__m256 zc_vpass(__m256); __m256 gc_vpass(__m256);
__m256d zc_vmul(__m256d, __m256d); __m256d gc_vmul(__m256d, __m256d);
static float sum8(__m256 v) { float t[8], r = 0; _mm256_storeu_ps(t, v); for (int i = 0; i < 8; i++) r += t[i] * (i + 1); return r; }
int main(void) {
    __m256 a = _mm256_set_ps(8, 7, 6, 5, 4, 3, 2, 1);
    __m256 b = _mm256_set1_ps(0.5f);
    __m128 m = _mm_set_ps(4, 3, 2, 1);
    printf("%.2f\n", zc_vsum(a, 2.5, b, 6, m));
    printf("%.2f\n", gc_vsum(a, 2.5, b, 6, m));
    printf("%.2f\n", zc_v8(a, b, a, b, a, b, a, b) + 0.0f);
    printf("%.2f\n", gc_v8(a, b, a, b, a, b, a, b) + 0.0f);
    printf("%.2f\n", sum8(zc_vadd(a, zc_vpass(b))));
    printf("%.2f\n", sum8(gc_vadd(zc_vpass(a), gc_vpass(b))));
    __m256d x = _mm256_set_pd(4, 3, 2, 1), y = _mm256_set1_pd(2.0);
    double d[4], e[4];
    _mm256_storeu_pd(d, zc_vmul(x, y)); _mm256_storeu_pd(e, gc_vmul(x, y));
    printf("%.2f\n", d[0] + d[1] + d[2] + d[3]);
    printf("%.2f\n", e[0] + e[1] + e[2] + e[3]);
    return 0;
}
