/* Integer constant expressions fold in C's converted types (C99 6.3.1), in
 * static initializers and array sizes as well as in code. */
#include <stdio.h>

enum { HALF = -1u >> 1 };

static long long s_shift = -1u >> 1;
static long long s_not = ~0u >> 4;
static long long s_div = (0u - 1) / 2;
static long long s_wrap = 0xffffffffu + 1;
static long long s_shl = 0x80000000u << 1;
static long long s_neg = -(1u);
static long long s_mul = 1u * 0x10000 * 0x10000;
static long long s_dec = 3000000000 * 2;
static int s_cond = (1 ? -1 : 0u) > 0;
static int s_cmp = -1 < 0u;
static int s_size = -1 > sizeof(int);
static int s_sub = 5u - 10 > 0;
static int s_char = '\xff' == (char)0xff;
static int s_oct = '\377' == (char)0xff;
static double s_big = 0xffffffffffffffffULL;
static char g_dim[(5u - 10 > 0) + 1];
static char g_dim2[(char)0x103];

int main(void) {
    int ok = 1;
#define CHECK(e) ((e) ? 1 : (printf("line %d failed\n", __LINE__), ok = 0))
    CHECK(s_shift == 2147483647 && s_not == 268435455 && s_div == 2147483647);
    CHECK(s_wrap == 0 && s_shl == 0 && s_neg == 4294967295LL && s_mul == 0);
    CHECK(s_dec == 6000000000LL && HALF == 2147483647);
    CHECK(s_cond == 1 && s_cmp == 0 && s_size == 1 && s_sub == 1);
    CHECK(s_char == 1 && s_oct == 1 && s_big > 1.8e19);
    CHECK(sizeof g_dim == 2 && sizeof g_dim2 == 3);
    char l_dim[(5u - 10 > 0) + 1];
    char l_dim2[((0u - 1) / 2 == 0x7fffffff) + 1];
    CHECK(sizeof l_dim == 2 && sizeof l_dim2 == 2);
    CHECK(sizeof(3000000000) == 8 && sizeof(0xb2d05e00) == 4);
    char byte = (char)0xff;
    CHECK(byte == '\xff' && ('\377' < 0) == ((char)-1 < 0));
    switch (byte) {
    case '\xff':
        break;
    default:
        CHECK(0);
    }
    return !ok;
}
