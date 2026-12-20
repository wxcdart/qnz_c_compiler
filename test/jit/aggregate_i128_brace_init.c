#include <stdint.h>

typedef __int128 I128;
typedef unsigned __int128 U128;
typedef struct { I128 payload; } Record;

__attribute__((noinline)) static Record bump(Record arg, I128 delta) {
    Record result = {arg.payload + delta};
    return result;
}

static int bits_match(U128 value, uint64_t hi, uint64_t lo) {
    return (uint64_t)(value >> 64) == hi && (uint64_t)value == lo;
}

int main(void) {
    I128 q = ((I128)0x12345678 << 64) | 0x9abcdef0;
    Record result = bump((Record){q}, 1);
    if (!bits_match(result.payload, 0x12345678, 0x9abcdef1)) return 1;
    Record designated = {.payload = q};
    if (!bits_match(designated.payload, 0x12345678, 0x9abcdef0)) return 2;

    volatile int s32 = -3;
    volatile uint64_t u64 = UINT64_C(0xfedcba9876543210);
    struct { int guard; Record items[2]; int end; } nested = {
        .guard = 7, .items[0].payload = s32, .items[1].payload = u64, .end = 9
    };
    if (nested.guard != 7 || nested.end != 9) return 3;
    if (!bits_match(nested.items[0].payload, UINT64_MAX, UINT64_MAX - 2)) return 4;
    if (!bits_match(nested.items[1].payload, 0, u64)) return 5;

    volatile double magnitude = 0x1p75;
    struct { U128 payload; } from_fp = {
#if __SIZEOF_POINTER__ == 4
        .payload = magnitude
#else
        .payload = (U128)magnitude
#endif
    };
    if (!bits_match(from_fp.payload, UINT64_C(1) << 11, 0)) return 6;
    return 0;
}
