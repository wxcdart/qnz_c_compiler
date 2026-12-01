/* ABI interop s17: FP/vector args in xmm0-7 (shared main, compiled by BOTH compilers)
 * expect: 285.00
 * expect: 285.00
 * expect: 12.00
 * expect: 12.00
 */
#include <stdio.h>
#include <immintrin.h>
double zc_f8(double,double,double,double,double,double,double,double,double);
double gc_f8(double,double,double,double,double,double,double,double,double);
float zc_v8(__m128,__m128,__m128,__m128,__m128,__m128,__m128,__m128);
float gc_v8(__m128,__m128,__m128,__m128,__m128,__m128,__m128,__m128);
int main(void) {
    printf("%.2f\n", zc_f8(1,2,3,4,5,6,7,8,9));
    printf("%.2f\n", gc_f8(1,2,3,4,5,6,7,8,9));
    __m128 x = _mm_set_ps(4.0f, 3.0f, 2.0f, 1.0f);
    __m128 z = _mm_setzero_ps();
    printf("%.2f\n", zc_v8(x, z, z, z, z, z, z, x));
    printf("%.2f\n", gc_v8(x, z, z, z, z, z, z, x));
    return 0;
}
