#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>
#include <stdint.h>

static int clamp(int x) { return x < 0 ? 0 : (x > 255 ? 255 : x); }

int main(void) {
    int16_t a[8], b[8], min[8], cmp[8];
    uint8_t packed[16], x[16], y[16], interleaved[16];
    for (int base = -32768; base < 32768; base += 8) {
        for (int i = 0; i < 8; i++) {
            a[i] = (int16_t)(base + i);
            b[i] = (int16_t)(32767 - (base + i + 32768));
        }
        __m128i va = _mm_loadu_si128((const __m128i *)a);
        __m128i vb = _mm_loadu_si128((const __m128i *)b);
        _mm_storeu_si128((__m128i *)cmp, _mm_cmplt_epi16(va, vb));
        _mm_storeu_si128((__m128i *)min, _mm_min_epi16(va, vb));
        _mm_storeu_si128((__m128i *)packed, _mm_packus_epi16(va, vb));
        for (int i = 0; i < 8; i++) {
            if (cmp[i] != (a[i] < b[i] ? -1 : 0) ||
                min[i] != (a[i] < b[i] ? a[i] : b[i]) ||
                packed[i] != clamp(a[i]) || packed[i + 8] != clamp(b[i])) return 1;
        }
    }
    /* Exercise every byte pair in the low interleave. The high halves are
     * distinguishable sentinels and must not leak into the result. */
    for (int aa = 0; aa < 256; aa++) {
        for (int bb = 0; bb < 256; bb += 8) {
            for (int i = 0; i < 8; i++) {
                x[i] = (uint8_t)aa;
                y[i] = (uint8_t)(bb + i);
                x[i + 8] = (uint8_t)~aa;
                y[i + 8] = (uint8_t)~(bb + i);
            }
            __m128i a8 = _mm_loadu_si128((const __m128i *)x);
            __m128i b8 = _mm_loadu_si128((const __m128i *)y);
            _mm_storeu_si128((__m128i *)interleaved, _mm_unpacklo_epi8(a8, b8));
            for (int i = 0; i < 8; i++)
                if (interleaved[2 * i] != x[i] || interleaved[2 * i + 1] != y[i]) return 2;
        }
    }
    __m128i vx = _mm_loadu_si128((const __m128i *)x);
    _mm_storeu_si128((__m128i *)cmp, _mm_cmplt_epi16(vx, vx));
    for (int i = 0; i < 8; i++) if (cmp[i]) return 3;
    return 0;
}
#else
int main(void) { return 0; }
#endif
