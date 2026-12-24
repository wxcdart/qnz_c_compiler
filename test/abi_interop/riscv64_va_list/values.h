#ifndef ZERO_CC_RV64_VA_LIST_VALUES_H
#define ZERO_CC_RV64_VA_LIST_VALUES_H
#include <stdarg.h>
#include <stdint.h>
_Static_assert(sizeof(va_list) == sizeof(void *), "RV64 va_list is one pointer");

struct pair { long a, b; };
struct aligned_pair { _Alignas(16) long a; long b; };
struct big { long a, b, c; };
typedef unsigned __int128 wide;
#define WIDE_VALUE (((wide)0x1122334455667788ULL << 64) | 0x8877665544332211ULL)

static inline int read_args(va_list ap, int kind)
{
    va_list clone;
    va_copy(clone, ap);
    if (kind == 0) {
        for (int i = 0; i != 11; ++i)
            if (va_arg(ap, int) != 101 + i) return 10 + i;
        if (va_arg(ap, double) != 7.25) return 21;
        if (va_arg(clone, int) != 101) return 22;
    } else if (kind == 1) {
        if (va_arg(ap, wide) != WIDE_VALUE) return 31;
        if (va_arg(ap, int) != 321) return 32;
        if (va_arg(clone, wide) != WIDE_VALUE) return 33;
    } else if (kind == 2) {
        struct pair p = va_arg(ap, struct pair);
        struct big b = va_arg(ap, struct big);
        if (p.a != 13 || p.b != 29) return 41;
        if (b.a != 99 || b.b != 998 || b.c != 997) return 42;
        if (va_arg(ap, int) != 321) return 43;
    } else if (kind == 3) {
        if (va_arg(ap, int) != 321) return 51;
        if (va_arg(ap, wide) != WIDE_VALUE) return 52;
        if (va_arg(ap, int) != 654) return 53;
    } else if (kind == 4) {
        struct aligned_pair p = va_arg(ap, struct aligned_pair);
        if (p.a != 27 || p.b != 39) return 54;
        if (va_arg(ap, int) != 321) return 55;
    }
    va_end(clone);
    return 0;
}

#endif
