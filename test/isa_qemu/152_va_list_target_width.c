#include <stdarg.h>

#if defined(__arm__) || (defined(__riscv) && __riscv_xlen == 32)
_Static_assert(sizeof(va_list) == 4 && _Alignof(va_list) == 4, "native ILP32 va_list is one word");
#endif

#ifdef __ZEROCC__
typedef __builtin_va_list BuiltinVaList;
#if defined(__aarch64__)
_Static_assert(sizeof(BuiltinVaList) == 32, "AAPCS64 va_list is 32 bytes");
#elif defined(__arm__) || defined(__riscv)
_Static_assert(sizeof(BuiltinVaList) == sizeof(void *), "native va_list is one word");
#else
_Static_assert(sizeof(BuiltinVaList) == 5 * sizeof(void *),
               "builtin va_list stores five target pointers");
#endif
_Static_assert(sizeof(va_list) == sizeof(BuiltinVaList),
               "stdarg uses the same target-width object");
_Static_assert(_Alignof(va_list) == _Alignof(void *),
               "va_list has target pointer alignment");
#endif

static int read_pair(int first, ...)
{
    va_list args, copy;
    va_start(args, first);
    va_copy(copy, args);
    int left = va_arg(args, int);
    int right = va_arg(copy, int);
    int tail = va_arg(args, int);
    va_end(copy);
    va_end(args);
    return first == 3 && left == 5 && right == 5 && tail == 7;
}

#ifdef __ZEROCC__
static int read_direct(int first, int second, int third, ...)
{
    __builtin_va_list args, copy;
    BuiltinVaList control;
    if (sizeof(args) != sizeof(control) || sizeof(copy) != sizeof(va_list) ||
        __alignof__(args) != __alignof__(control)) {
        return 0;
    }
    va_start(args, third);
    va_copy(copy, args);
    int left = va_arg(args, int);
    int right = va_arg(copy, int);
    int tail = va_arg(args, int);
    va_end(copy);
    va_end(args);
    return first == 3 && second == 5 && third == 7 &&
           left == 11 && right == 11 && tail == 13;
}
#endif

int main(void)
{
#ifdef __ZEROCC__
    if (!read_direct(3, 5, 7, 11, 13)) return 1;
#endif
    return !read_pair(3, 5, 7);
}
