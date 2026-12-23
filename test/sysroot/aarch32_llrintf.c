#include <math.h>
#include <stdint.h>

/* AAPCS32 base PCS takes the binary32 bits in r0, not the VFP s0 register. */
extern int64_t __aeabi_f2lz(uint32_t bits);

static long long (*volatile round_from_musl)(float) = llrintf;
static volatile uint32_t positive = 0x3fe00000u; /* 1.75f */
static volatile uint32_t negative = 0xbfe00000u; /* -1.75f */
static volatile uint32_t wide = 0x53800000u; /* 2^40 */

int main(void) {
    if (round_from_musl(1.75f) != 2LL || round_from_musl(-1.75f) != -2LL) return 1;
    if (round_from_musl(1099511627776.0f) != 1099511627776LL) return 2;
    if (round_from_musl(-1099511627776.0f) != -1099511627776LL) return 3;
    if (__aeabi_f2lz(positive) != 1LL || __aeabi_f2lz(negative) != -1LL) return 4;
    if (__aeabi_f2lz(wide) != 1099511627776LL) return 5;
    return 0;
}
