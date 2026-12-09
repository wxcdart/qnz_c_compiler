/* Sprint 456: 64-bit and unsigned-32 integer <-> float/double conversions
 * on 32-bit targets. cvtsi2sd/cvttsd2si handle one signed word, so
 * (double)unsigned, (double)long long, (unsigned)double and
 * (long long)double lost the high bits / sign. Composed from word ops
 * (lower/wide32.c). Also covers the aarch32 vcvt scratch: s0 aliased
 * the allocatable d0 and clobbered a live FP temp. */
#include <stdio.h>
int main(void) {
    volatile unsigned int u = 4294934528u;
    volatile unsigned long long ul = 0xfffffffffff00000ULL;
    volatile long long sl = -5000000001LL;
    volatile double d = 3e9, e = 2999999999.0, g = 2200000000.0;
    volatile float f = 3e9f;
    double a = (double)u, b = (double)ul, c = (double)sl;
    float e2 = (float)u, g2 = (float)ul;
    unsigned x = (unsigned)d, y2 = (unsigned)e, z2 = (unsigned)g;
    unsigned long long y = (unsigned long long)d;
    long long z = (long long)(-d);
    unsigned long long w = (unsigned long long)f;
    double s = d - 2147483648.0;
    printf("%.1f %.1f %lld %.1f %.1f\n", a, b, (long long)c, (double)e2, (double)g2);
    printf("%u %llu %lld %llu %u %u %.1f %d\n", x, y, z, w, y2, z2, s, (int)s);
    return 0;
}
