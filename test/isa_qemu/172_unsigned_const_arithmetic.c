/* Exercise target-width folding before widening or using the result. */
#include <stddef.h>

#define U32_MAX 4294967295U
#define SIZE_SUB (sizeof(char) - 2)

_Static_assert((unsigned long long)(1U - 2) == 4294967295ULL, "unsigned subtraction");
_Static_assert(U32_MAX + 1 == 0, "unsigned addition");
_Static_assert((unsigned long long)(U32_MAX * U32_MAX) == 1, "unsigned multiplication");
_Static_assert(-2 / 2U == 2147483647U, "convert before unsigned division");
_Static_assert(-2 % 7U == 2U, "convert before unsigned remainder");
_Static_assert((1U - 2 + 3) / 2 == 1, "retain the type along a chain");
_Static_assert(((unsigned)0 - 1) / 3 == 1431655765U, "explicit unsigned cast");
_Static_assert((unsigned short)1 - 2 == -1, "small unsigned promotes to signed int");
_Static_assert(-17 / 3 == -5 && -17 % 3 == -2, "signed division and remainder");
_Static_assert(U32_MAX + 1LL == 4294967296LL, "signed wide addition");
_Static_assert(U32_MAX + 1ULL == 4294967296ULL, "unsigned wide addition");
_Static_assert((unsigned long long)SIZE_SUB ==
               (sizeof(size_t) == 4 ? 4294967295ULL : 18446744073709551615ULL),
               "sizeof subtracts modulo target size_t");
_Static_assert((unsigned long long)(4294967295UL + 1) ==
               (sizeof(unsigned long) == 4 ? 0ULL : 4294967296ULL), "unsigned long width");

static unsigned long long widened = (unsigned long long)(1U - 2);
static unsigned char bytes[3 + (U32_MAX + 1)];

int main(void) {
    return widened != 4294967295ULL || sizeof(bytes) != 3;
}
