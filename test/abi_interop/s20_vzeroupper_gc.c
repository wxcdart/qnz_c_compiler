/* ABI interop s20: gcc-side provider; probes whether the caller left upper YMM lanes dirty. */
// flags: -mavx
#include <immintrin.h>
float gc_probe(void) {
    float t[4], s = 0;
    __m128 hi;
#define U(n) __asm__ volatile("vextractf128 $1, %%ymm" #n ", %0" : "=x"(hi)); _mm_storeu_ps(t, hi); s += t[0]+t[1]+t[2]+t[3];
    U(0) U(1) U(2) U(3) U(4) U(5)
    return s;
}
volatile float gc_sink[8];
float gc_run(float x) {
    __m256 a = _mm256_set1_ps(x), b = _mm256_set1_ps(x + 1);
    __m256 c = _mm256_add_ps(a, b);
    _mm256_storeu_ps((float *)gc_sink, c);
    return gc_probe();
}
