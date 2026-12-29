/* GNU `a ?: b` in constant expressions, and conditionals in floating
 * static initializers. */
#include <stdio.h>

static int b = 3 ?: 4, b0 = 0 ?: 7, nest = 0 ?: 0 ?: 8;
static long long ll = -1 ?: 5u;
static char arr[1 ?: 4];
static int list[] = {0 ?: 1, 5 ?: 6};
static struct { int a, b; } pair = {.a = 9 ?: 1, .b = 0 ?: 2};
enum { K = 0 ?: 6 };
_Static_assert((5 ?: 1) == 5, "omitted middle operand");

static double d = 3 ?: 4.5, d0 = 0.0 ?: 2.5, d1 = 1 ? 3 : 4.5, d2 = 0 ? 3 : 4.5;
static double d3 = (1 ? 1.5 : 2.5) * 2;
static double dl[] = {2 > 1 ? 0.5 : 0.25, 1.0 < 2.0 ? 8 : 9};

int main(void) {
    int ok = 1;
#define CHECK(e) ((e) ? 1 : (printf("line %d failed\n", __LINE__), ok = 0))
    int a = 3;
    CHECK(b == 3 && b0 == 7 && nest == 8 && ll == 4294967295LL);
    CHECK(sizeof arr == 1 && list[0] == 1 && list[1] == 5);
    CHECK(pair.a == 9 && pair.b == 2 && K == 6);
    CHECK(d == 3 && d0 == 2.5 && d1 == 3 && d2 == 4.5 && d3 == 3);
    CHECK(dl[0] == 0.5 && dl[1] == 8);
    char local[1 ?: 4];
    CHECK(sizeof local == 1 && __builtin_constant_p(1 ?: 2));
    CHECK(_Generic(a ?: 0, int: 1, default: 0) && sizeof(a ?: 1LL) == 8);
    switch (6) {
    case 0 ?: 6:
        break;
    default:
        CHECK(0);
    }
    return !ok;
}
