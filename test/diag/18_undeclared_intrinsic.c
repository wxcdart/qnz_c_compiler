#include <immintrin.h>
/* _mm512_nonexistent_epi8 is not an intrinsic: must be an error, not a gnu89 implicit-int call. */
int main(void) {
    __m512i a = _mm512_setzero_si512();
    __m512i b = _mm512_nonexistent_epi8(a, a);
    return (int)_mm512_reduce_add_epi32(b);
}
