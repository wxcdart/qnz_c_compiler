/* Sprint 570: a bare L/l suffix must select the long-double variadic ABI
 * without consuming the GP or ordinary double register streams. */
#include <stdarg.h>

static int check(int mode, ...) {
    va_list ap;
    va_start(ap, mode);
    int before = va_arg(ap, int);
    long double a = va_arg(ap, long double);
    double b = va_arg(ap, double);
    long double c = va_arg(ap, long double);
    int after = va_arg(ap, int);
    va_end(ap);
    return before == 17 && a == 1.5L && b == 2.25 && c == -3.5L && after == 29;
}

int main(void) {
    volatile long double a = 1.5L;
    if (!check(0, 17, a, 2.25, (long double)-3.5, 29)) return 1;
    if (!check(0, 17, 1.5L, 2.25, -3.5l, 29)) return 2;
    return 0;
}
