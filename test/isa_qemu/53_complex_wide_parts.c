/* The 16-byte static objects are already valid on ILP32. Their integer
 * part reads must keep both words, including unsigned high bits. */
#include <stdio.h>

static _Complex long long s = -10000000000LL + 0x123456789iLL;
static _Complex unsigned long long u = 0xfedcba9876543210ULL + 0x89abcdef01234567iULL;
static const struct { _Complex long long z; } holder = { 10000000000LL - 0x123456789iLL };

static long long real(void) { return __real__ s; }
static unsigned long long imag(void) { return __imag__ u; }

int main(void) {
    printf("%lld %lld\n", real(), (long long)__imag__ s);
    printf("%llx %llx\n", (unsigned long long)__real__ u, imag());
    printf("%lld %lld\n", (long long)__real__ holder.z, (long long)__imag__ holder.z);
    return 0;
}
