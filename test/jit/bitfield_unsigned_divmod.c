/* Sprint 1552: pins bit-field div/mod signedness (Sprint 1539 moved the
 * unsigned mark on OP_DIV/OP_MOD ahead of the bit-field reduce). Wide
 * (>32-bit) unsigned fields must divide unsigned, signed fields signed. */
#include <stdio.h>

struct S { unsigned long long a : 40; unsigned long long b : 40; long long c : 40; };

static int fails;
#define CHECK(expr, want) do { long long g_ = (long long)(expr); \
    if (g_ != (long long)(want)) { printf("FAIL %s: got %lld want %lld\n", #expr, g_, (long long)(want)); fails++; } } while (0)

int main(void) {
    struct S s = {0xF000000001ULL, 7, -5};
    volatile unsigned long long d = 3;
    volatile unsigned vu = 7;
    volatile int vi = 7;
    unsigned u = 0xFFFFFFF0u;
    CHECK(s.a / s.b, 147256021577LL);
    CHECK(s.a % s.b, 2);
    CHECK(s.a / d, 343597383680LL);
    CHECK(s.a % d, 1);
    CHECK(s.c / 2, -2);
    CHECK(s.c % 3, -2);
    CHECK(u / vu, 613566754);
    CHECK(u % vu, 2);
    CHECK((unsigned)-3 / 5u, 858993458);
    (void)vi;
    if (fails) return 1;
    printf("bitfield_unsigned_divmod ok\n");
    return 0;
}
