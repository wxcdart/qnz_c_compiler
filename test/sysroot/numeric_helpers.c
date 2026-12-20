/* Nonconstant inputs require arithmetic helpers at each optimization level. */
#include <stdio.h>

#if ZC_NUMERIC_MODE == 1
typedef __float128 Value;
#elif ZC_NUMERIC_MODE == 2
typedef _Decimal32 Value;
#elif ZC_NUMERIC_MODE == 3
typedef _Decimal64 Value;
#elif ZC_NUMERIC_MODE == 4
typedef _Decimal128 Value;
#else
#error "Select a numeric helper test with ZC_NUMERIC_MODE"
#endif

static volatile Value left = 21;
static volatile Value right = 4;

int main(void) {
    Value x = left;
    Value y = right;
    Value result = (x + y) * y / y - y;
    if (result != (Value)21) return 1;
    puts("numeric helpers: ok");
    return 0;
}
