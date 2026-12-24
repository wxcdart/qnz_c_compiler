#include <math.h>
#include <stdint.h>

/* The virtual declarations are a separate change. */
#ifndef ZC_CONFIGURED_MATH
extern long long llround(double);
extern long long llroundf(float);
#endif

/* AAPCS32 base PCS carries the two binary64 words in r0/r1. */
extern int64_t __aeabi_d2lz(uint64_t bits);

static long long (*volatile round_double)(double) = llround;
static long long (*volatile round_float)(float) = llroundf;
static volatile uint64_t positive = 0x3ffc000000000000ULL; /* 1.75 */
static volatile uint64_t negative = 0xbffc000000000000ULL; /* -1.75 */
static volatile uint64_t fraction = 0xbfe8000000000000ULL; /* -0.75 */
static volatile uint64_t wide = 0x4270000000001c00ULL; /* 2^40 + 1.75 */
static volatile uint64_t minimum = 0xc3e0000000000000ULL; /* -2^63 */
static volatile uint64_t high = 0x43dfffffffffffffULL; /* 2^63 - 1024 */

int main(void) {
    if (round_double(2.5) != 3LL || round_double(-2.5) != -3LL) return 1;
    if (round_double(1099511627777.75) != 1099511627778LL) return 2;
    if (round_float(2.5f) != 3LL || round_float(-2.5f) != -3LL) return 3;
    if (__aeabi_d2lz(positive) != 1LL || __aeabi_d2lz(negative) != -1LL) return 4;
    if (__aeabi_d2lz(fraction) != 0LL) return 5;
    if (__aeabi_d2lz(wide) != 1099511627777LL) return 6;
    if (__aeabi_d2lz(minimum) != INT64_MIN || __aeabi_d2lz(high) != 9223372036854774784LL) return 7;
    return 0;
}
