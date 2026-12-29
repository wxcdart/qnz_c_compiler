/* Sprint 1393: types of integer constants of 2^31 and above. */
#include <stdio.h>
#include <limits.h>

static int fail;
#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)

int main(void) {
    volatile int i = -1, m = INT_MIN;
    volatile short s = -1;
    CHECK(i == 0xffffffffu);
    CHECK(i == 0xffffffff);
    CHECK(i == 4294967295u);
    CHECK(i != 4294967295);
    CHECK(s == 0xffffffffu);
    CHECK(i < 3000000000);
    CHECK(!(i < 3000000000u));
    CHECK(i < 2147483648);
    CHECK(3000000000 > i);
    CHECK(m == -2147483648);
    CHECK(sizeof(i + 2147483648) == 8);
    CHECK(sizeof(i + 0x80000000) == 4);
    CHECK(sizeof(-2147483648) == 8);
    CHECK(i / 2147483648u == 1);
    CHECK((-2147483648 >> 31) == -1);
    CHECK(-4294967295 / 3 == -1431655765);
    if (!fail)
        puts("ok");
    return fail;
}
