/* Sprint 661: unmasked avx512ifma low-half multiply-accumulate. */
#if defined(__AVX512IFMA__)
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>

static volatile uint64_t bit52 = UINT64_C(1) << 52;

__attribute__((noinline)) static __m512i madd(__m512i acc, __m512i a, __m512i b) {
    return _mm512_madd52lo_epu64(acc, a, b);
}

int main(void) {
    uint64_t high = bit52, mask = high - 1;
    uint64_t a[8] = {high + 7, high + 1, mask, high + 3, high + 4, high + 5, high + 6, high + 8};
    uint64_t b[8] = {high + 3, high + 9, mask, high + 7, high + 6, high + 5, high + 4, high + 2};
    uint64_t acc[8] = {100, 200, 300, 400, 500, 600, 700, UINT64_MAX};
    uint64_t out[8];
    __m512i r = madd(_mm512_loadu_si512(acc), _mm512_loadu_si512(a), _mm512_loadu_si512(b));
    _mm512_storeu_si512(out, r);
    for (unsigned i = 0; i < 8; ++i) {
        /* Unsigned wrap at 64 bits preserves the product's low 52 bits. */
        uint64_t expected = acc[i] + (((a[i] & mask) * (b[i] & mask)) & mask);
        if (out[i] != expected) return 1;
    }
    puts("ifma52lo: 8 lanes ok");
    return 0;
}
#else
/* Normal native and optimizer jobs don't request IFMA. The dedicated
 * EVEX gate forces the real code and checks the host before execution. */
int main(void) { return 0; }
#endif
