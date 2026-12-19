#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>

/* All 65,536 pairs, with different adjacent lane values so a shift
 * leaking a low bit across byte boundaries also fails. */
static __attribute__((noinline)) __m128i average(__m128i x, __m128i y) {
    return _mm_avg_epu8(x, y);
}

int main(void) {
    unsigned char a[16], b[16], c[16];
    for (int x = 0; x < 256; ++x)
        for (int base = 0; base < 256; base += 16) {
            for (int i = 0; i < 16; ++i) {
                a[i] = (x + 17 * i) & 255;
                b[i] = base + i;
            }
            _mm_storeu_si128((__m128i *)c, average(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
            for (int i = 0; i < 16; ++i)
                if (c[i] != (a[i] + b[i] + 1) / 2) return 1;
        }
    return 0;
}
#else
int main(void) { return 0; }
#endif
