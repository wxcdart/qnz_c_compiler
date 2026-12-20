#include <stdarg.h>

int fixed_check(int head, long long wide, int tail)
{
    return head == 42 && wide == 0x1122334455667788LL && tail == 23;
}

int split_check(int a, int b, int c, int d, int e, int f, int g,
                long long wide, int tail)
{
    return a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 &&
           g == 7 && wide == 0x1122334455667788LL && tail == 23;
}

int variadic_check(int head, ...)
{
    va_list ap;
    va_start(ap, head);
    long long wide = va_arg(ap, long long);
    int tail = va_arg(ap, int);
    va_end(ap);
    return fixed_check(head, wide, tail);
}
