/* ABI interop: s16 __m128 by-value arguments (shared main, compiled by BOTH compilers)
 * expect: 136.50
 * expect: 136.50
 * expect: 52.00
 * expect: 115.00
 * expect: 115.00
 */
#include <stdio.h>
#include <immintrin.h>
float zc_vsum(__m128 a, double d, __m128 b, int k);
float gc_vsum(__m128 a, double d, __m128 b, int k);
__m128 zc_vadd(__m128 a, __m128 b); __m128 gc_vadd(__m128 a, __m128 b);
float zc_vmany(__m128 a, __m128 b, __m128 c, __m128 d, __m128 e, __m128 f);
float gc_vmany(__m128 a, __m128 b, __m128 c, __m128 d, __m128 e, __m128 f);
int main(void) {
    __m128 a = _mm_set_ps(4.0f, 3.0f, 2.0f, 1.0f);
    __m128 b = _mm_set_ps(40.0f, 30.0f, 20.0f, 10.0f);
    printf("%.2f\n", zc_vsum(a, 2.5, b, 6) + 0.0f);
    printf("%.2f\n", gc_vsum(a, 2.5, b, 6) + 0.0f);
    __m128 one = _mm_set1_ps(1.0f);
    printf("%.2f\n", zc_vmany(one, one, one, one, one, one) + gc_vmany(one, one, one, one, one, one) + 28.0f);
    float t[4];
    _mm_storeu_ps(t, zc_vadd(a, b)); printf("%.2f\n", t[0] + t[1] + t[2] + t[3] + 5.0f);
    _mm_storeu_ps(t, gc_vadd(zc_vadd(a, one), b)); printf("%.2f\n", t[0] + t[1] + t[2] + t[3] + 1.0f);
    return 0;
}
