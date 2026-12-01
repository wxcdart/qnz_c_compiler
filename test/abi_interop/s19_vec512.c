/* ABI interop s19: __m512 by-value args and returns in ZMM (shared main, compiled by BOTH compilers)
 * expect: 1521.50
 * expect: 1521.50
 * expect: 6256.00
 * expect: 6256.00
 * expect: 1564.00
 * expect: 1564.00
 * expect: 48.00
 * expect: 48.00
 */
// flags: -mavx -mavx512f
#include <stdio.h>
#include <immintrin.h>
float zc_vsum(__m512, double, __m512, int, __m256);
float gc_vsum(__m512, double, __m512, int, __m256);
float zc_v8(__m512, __m512, __m512, __m512, __m512, __m512, __m512, __m512);
float gc_v8(__m512, __m512, __m512, __m512, __m512, __m512, __m512, __m512);
__m512 zc_vadd(__m512, __m512); __m512 gc_vadd(__m512, __m512);
__m512 zc_vpass(__m512); __m512 gc_vpass(__m512);
__m512d zc_vmul(__m512d, __m512d); __m512d gc_vmul(__m512d, __m512d);
static float sum16(__m512 v) { float t[16], r = 0; _mm512_storeu_ps(t, v); for (int i = 0; i < 16; i++) r += t[i] * (i + 1); return r; }
int main(void) {
    float av[16]; for (int i = 0; i < 16; i++) av[i] = (float)(i + 1);
    __m512 a = _mm512_loadu_ps(av);
    __m512 b = _mm512_set1_ps(0.5f);
    __m256 m = _mm256_set_ps(8, 7, 6, 5, 4, 3, 2, 1);
    printf("%.2f\n", zc_vsum(a, 2.5, b, 6, m));
    printf("%.2f\n", gc_vsum(a, 2.5, b, 6, m));
    printf("%.2f\n", zc_v8(a, b, a, b, a, b, a, b) + 0.0f);
    printf("%.2f\n", gc_v8(a, b, a, b, a, b, a, b) + 0.0f);
    printf("%.2f\n", sum16(zc_vadd(a, zc_vpass(b))));
    printf("%.2f\n", sum16(gc_vadd(zc_vpass(a), gc_vpass(b))));
    __m512d x = _mm512_set1_pd(3.0), y = _mm512_set1_pd(2.0);
    double d[8], e[8], sd = 0, se = 0;
    _mm512_storeu_pd(d, zc_vmul(x, y)); _mm512_storeu_pd(e, gc_vmul(x, y));
    for (int i = 0; i < 8; i++) { sd += d[i]; se += e[i]; }
    printf("%.2f\n", sd);
    printf("%.2f\n", se);
    return 0;
}
