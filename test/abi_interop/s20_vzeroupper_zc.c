/* ABI interop s20: zerocc-side provider; wide ops then a call, which must be preceded by vzeroupper. */
// flags: -mavx
#include <immintrin.h>
float gc_probe(void);
volatile float zc_sink[8];
float zc_run(float x) {
    __m256 a = _mm256_set1_ps(x), b = _mm256_set1_ps(x + 1);
    __m256 c = _mm256_add_ps(a, b);
    _mm256_storeu_ps((float *)zc_sink, c);
    return gc_probe();
}
