#include "cases.h"

typedef float (*FloatFn)(int, ...);
typedef double (*DoubleFn)(int, ...);

int main(void) {
    FloatFn volatile indirect_float = variadic_float;
    DoubleFn volatile indirect_double = variadic_double;
    unsigned result = 0;
    if (variadic_float(1) != -0x1.23456p+7f) result |= 1;
    if (variadic_double(1) != 0x1.23456789abcdep-13) result |= 2;
    if (indirect_float(2) != 9.0f) result |= 4;
    if (indirect_double(2) != -13.0) result |= 8;
    if (fixed_float(3) != 3.25f) result |= 16;
    if (fixed_double(4) != 3.875) result |= 32;
    if (variadic_int(5) != 22) result |= 64;
    return (int)result;
}
