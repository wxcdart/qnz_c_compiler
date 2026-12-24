#include <stddef.h>
#include <stdlib.h>

#if defined(__arm__) || (defined(__riscv) && __riscv_xlen == 32)
typedef unsigned int target_size_t;
#else
typedef unsigned long target_size_t;
#endif

#define IS_SIZE(expr) _Generic((expr), target_size_t: 1, default: 0)

_Static_assert(sizeof(size_t) == sizeof(void *), "size_t width");
_Static_assert(sizeof(size_t) == __SIZEOF_SIZE_T__, "size macro width");
_Static_assert(sizeof(sizeof(char)) == sizeof(size_t), "nested sizeof width");
_Static_assert(IS_SIZE((size_t)0), "header size_t type");
_Static_assert(IS_SIZE((__SIZE_TYPE__)0), "size macro type");
_Static_assert(IS_SIZE(sizeof(char)), "sizeof type operand result type");
_Static_assert(IS_SIZE(sizeof 1), "sizeof expression operand result type");

static int check_sizes(int n)
{
    int fixed = 0;
    char vla[n][2];
    typedef char local_array[n];
    if (!IS_SIZE(sizeof fixed) || !IS_SIZE(sizeof vla) ||
        !IS_SIZE(sizeof(local_array)) || !IS_SIZE(sizeof(char[n]))) return 1;
    if (sizeof fixed != sizeof(int) || sizeof vla != (size_t)(2 * n) ||
        sizeof vla[0] != 2 || sizeof(local_array) != (size_t)n ||
        sizeof(char[n]) != (size_t)n) return 2;
    if (sizeof(char) - 2 < 1 || sizeof vla[0] - 3 < 1 ||
        sizeof(char[n]) - (n + 1) < 1) return 3;
    if ((unsigned long long)(sizeof(char[n]) + (0xffffffffU - n + 1U)) !=
        (sizeof(size_t) == 4 ? 0ULL : 0x100000000ULL)) return 4;
    return 0;
}

int main(int argc, char **argv)
{
    (void)argv;
    return check_sizes(argc + 2);
}
