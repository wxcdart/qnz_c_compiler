/* ABI interop: s23 _Float32 / _Float32x spellings + f32/f32x suffixes.
 * _Float32 is the float ABI (one xmm, low 32 bits), _Float32x is the
 * double ABI; the suffix literals must carry those types across the
 * gcc boundary (a mis-typed literal promotes or truncates silently).
 * flags: none
 * expect: 3.75
 * expect: 3.75
 * expect: 6.00
 * expect: 15.00
 * expect: 6.00
 * expect: 40.00
 */
#include <stdio.h>
_Float32 zc_add32(_Float32, _Float32);
_Float32 gc_add32(_Float32, _Float32);
_Float32x zc_add32x(_Float32x, _Float32x);
_Float32x gc_add32x(_Float32x, _Float32x);
double zc_mix32(_Float32, _Float32x, _Float32);
double gc_vsum32(int, ...);
double zc_vmix32(int, ...);
int main(void) {
    printf("%.2f\n", (double)zc_add32(1.5f32, 2.25f32));
    printf("%.2f\n", (double)gc_add32(1.5f32, 2.25f32));
    printf("%.2f\n", (double)zc_add32x(2.5f32x, 3.5f32x));
    printf("%.2f\n", zc_mix32(1.0f32, 4.0f32x, 10.0f32));
    printf("%.2f\n", gc_vsum32(3, 1.0f32, 2.0f32, 3.0f32));
    printf("%.2f\n", zc_vmix32(6, 1.0f32, 2.0f32x, 10, 3.0f32, 4.0f32x, 20));
    return 0;
}
