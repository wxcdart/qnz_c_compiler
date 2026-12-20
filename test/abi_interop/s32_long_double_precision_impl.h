#include <stdarg.h>
struct pair { long double a, b; };
union x87_only { long double a, alias[1]; };
union mixed { long double a; unsigned long bits; };
long double LD_FN(scalar)(long double x) { return x; }
struct pair LD_FN(pair)(struct pair p) { return (struct pair){p.b, p.a}; }
_Complex long double LD_FN(complex)(_Complex long double x) { return x; }
__attribute__((ms_abi)) long double LD_FN(ms)(long double x) { return x; }
union x87_only LD_FN(x87_only)(union x87_only x) { return x; }
union mixed LD_FN(mixed)(union mixed x) { return x; }
int LD_FN(var)(int control, ...) {
    va_list ap;
    va_start(ap, control);
    long double x = va_arg(ap, long double);
    long double y = va_arg(ap, long double);
    union mixed m = va_arg(ap, union mixed);
    double z = va_arg(ap, double);
    va_end(ap);
    return control == 17 && x == 1.0L + 0x1p-24L + 0x1p-54L && y == 0x1p-16445L && m.a == y && z == 3.25;
}
