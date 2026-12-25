#include "probe.h"

_Static_assert(sizeof(va_list) == 4 && _Alignof(va_list) == 4, "native ILP32 cursor");

int consume(va_list ap) {
    va_list saved;
    va_copy(saved, ap);
    int first = va_arg(ap, int);
    long long wide = va_arg(ap, long long);
    double fraction = va_arg(ap, double);
    struct words record = va_arg(ap, struct words);
    int last = va_arg(ap, int);
    int copy = va_arg(saved, int);
    va_end(saved);
    return first == 19 && copy == 19 && wide == -1234567890123LL && fraction == 6.25 &&
           record.x == 29 && record.y == -31 && last == 37;
}
