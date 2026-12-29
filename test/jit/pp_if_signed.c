/* #if arithmetic is intmax_t unless an operand is unsigned (C99 6.10.1). */
#include <stdio.h>

static int failures;
#define FAIL() (printf("line %d failed\n", __LINE__), failures++)

int main(void) {
#if !(-1 < 0)
    FAIL();
#endif
#if !(-1 > 0u)
    FAIL();
#endif
#if (-4 / 2) != -2 || -7 % 4 != -3
    FAIL();
#endif
#if !(-1 >> 1 < 0) || -8 >> 1 != -4
    FAIL();
#endif
    /* Plain char's sign is the target's. */
#if '\xff' < 0
    if (!((char)-1 < 0)) FAIL();
#else
    if ((char)-1 < 0) FAIL();
#endif
#if 'ab' != 24930
    FAIL();
#endif
#if !((1 ? -1 : 0u) > 0)
    FAIL();
#endif
#if !(0xffffffffffffffff > 0)
    FAIL();
#endif
#if 18446744073709551615ull / 4294967295ul != 4294967297ull
    FAIL();
#endif
#if !(-9223372036854775807 - 1 < 0) || (-9223372036854775807 - 1) / -1 == 0
    FAIL();
#endif
#if 2 >= 3 || 3 <= 2 || !(2 >= 2) || !(-2 <= -1) || !(-1 > -2)
    FAIL();
#endif
#if !(u'a' - 98 > 0) || !(!5 - 1 < 0) || !((1 == 1) - 2 < 0)
    FAIL();
#endif
    return failures != 0;
}
