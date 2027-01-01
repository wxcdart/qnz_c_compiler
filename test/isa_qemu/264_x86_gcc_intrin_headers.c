/* Sprint 1571: at GCC 4.7 third-party code (BearSSL) includes <x86intrin.h>
 * and <cpuid.h> and uses _mm_extract_epi16 and _rdrand32_step. */
#include <stdio.h>
/* ZeroCC only: the static-musl reference compiler has no private GCC headers. */
#if defined(__x86_64__) && defined(__zerocc__)
#include <cpuid.h>
#include <x86intrin.h>
static int check(void) {
    unsigned a, b, c, d, max, x = 0;
    __cpuid(0, max, b, c, d);
    if (max < 1 || !__get_cpuid(1, &a, &b, &c, &d)) return 1;
    __m128i v = _mm_set_epi32(0x00040003, 0x00020001, 0, 0x1234ffff);
    if (_mm_extract_epi16(v, 0) != 65535 || _mm_extract_epi16(v, 1) != 0x1234) return 2;
    if (c & (1u << 30)) { /* RDRAND */
        int ok = 0;
        for (int i = 0; i < 10 && !ok; i++) ok = _rdrand32_step(&x);
        if (!ok) return 3;
    }
    return 0;
}
#else
static int check(void) { return 0; }
#endif
int main(void) {
    int r = check();
    printf("%d\n", r);
    return r;
}
