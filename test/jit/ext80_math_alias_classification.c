#include <math.h>

static int check_extended(long double value, int nan, int inf) {
    volatile long double observed = value;
    return !!isnan(observed) == nan && !!isinf(observed) == inf;
}

static int check_other_types(void) {
    volatile double nan = __builtin_nan("");
    volatile float inf = __builtin_inff();
    return isnan(nan) && !isinf(nan) && !isnan(inf) && isinf(inf);
}

int main(void) {
    if (!check_extended(__builtin_nanl(""), 1, 0)) return 1;
    if (!check_extended(__builtin_infl(), 0, 1)) return 2;
    if (!check_extended(-__builtin_infl(), 0, 1)) return 3;
    if (!check_extended(-0.0L, 0, 0)) return 4;
#if __LDBL_MAX_EXP__ > 1024
    if (!check_extended(0x1p+4000L, 0, 0)) return 5;
#endif
    if (!check_other_types()) return 6;
    return 0;
}
