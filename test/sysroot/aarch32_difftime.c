#include <stdint.h>
#include <time.h>

/* AAPCS32 base PCS returns the binary64 words in r0/r1. */
extern uint64_t __aeabi_l2d(int64_t value);
extern double __floatundidf(uint64_t value);
extern float __floatdisf(int64_t value);
extern float __floatundisf(uint64_t value);

static volatile time_t later = 5000000000LL, earlier = -3;
static volatile int64_t one = 1, minus = -1, wide = 5000000000LL;
static volatile int64_t tie = 9007199254740993LL; /* 2^53 + 1 rounds to even */
static volatile int64_t up = 9007199254740995LL, minimum = INT64_MIN, maximum = INT64_MAX;

static volatile int64_t narrow = 16777219, above = (1LL << 60) + (1LL << 36) + 1;

int main(void) {
    if (difftime(later, earlier) != 5000000003.0 || difftime(earlier, later) != -5000000003.0) return 1;
    if (__aeabi_l2d(0) != 0) return 2;
    if (__aeabi_l2d(one) != 0x3ff0000000000000ULL || __aeabi_l2d(minus) != 0xbff0000000000000ULL) return 3;
    if (__aeabi_l2d(wide) != 0x41f2a05f20000000ULL) return 4;
    if (__aeabi_l2d(tie) != 0x4340000000000000ULL || __aeabi_l2d(up) != 0x4340000000000002ULL) return 5;
    if (__aeabi_l2d(minimum) != 0xc3e0000000000000ULL || __aeabi_l2d(maximum) != 0x43e0000000000000ULL) return 6;
    /* Every 64-bit conversion rounds to nearest even, not toward zero. */
    if (__floatundidf((uint64_t)up) != 9007199254740996.0) return 7;
    if (__floatdisf(narrow) != 16777220.0f || __floatundisf((uint64_t)narrow) != 16777220.0f) return 8;
    if (__floatdisf(above) != 0x1.000002p60f || __floatundisf((uint64_t)above) != 0x1.000002p60f) return 9;
    if (__floatdisf(-above) != -0x1.000002p60f) return 10;
    return 0;
}
