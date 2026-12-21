#include <stdint.h>

struct Signed64 { int64_t field : 64; };
struct Unsigned64 { uint64_t field : 64; };
struct Signed63 { int64_t field : 63; };
struct Signed33 { int64_t field : 33; };
struct Signed1 { int64_t field : 1; };
struct Plain64 { int64_t field; };

int main(void) {
    volatile int64_t input = -123456789LL;
    volatile uint64_t high = UINT64_C(0xfedcba9876543210);
    volatile int64_t one_bit = -1;
    struct Signed64 positional = { input };
    struct Signed64 designated = { .field = input };
    struct Signed64 assigned;
    struct Unsigned64 unsigned_init = { high };
    struct Signed63 narrow63 = { input };
    struct Signed33 narrow33 = { input };
    struct Signed1 narrow1 = { one_bit };
    struct Plain64 plain = { input };
    assigned.field = input;

    if (positional.field != input || designated.field != input) return 1;
    if (assigned.field != input || unsigned_init.field != high) return 2;
    if (narrow63.field != input || narrow33.field != input) return 3;
    if (narrow1.field != one_bit || plain.field != input) return 4;
    return 0;
}
