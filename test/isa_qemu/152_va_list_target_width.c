#include <stdarg.h>

#ifdef __ZEROCC__
typedef __builtin_va_list BuiltinVaList;
_Static_assert(sizeof(BuiltinVaList) == 5 * sizeof(void *),
               "builtin va_list stores five target pointers");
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

int main(void)
{
    return !read_pair(3, 5, 7);
}
