#include <fenv.h>
#include <math.h>

static int evaluations;
static double infinity_once(void) {
    ++evaluations;
    return INFINITY;
}

int main(void) {
    volatile double x = 0x1.0000002p0;
    volatile double y = 0x1.ffffffcp-1;
    volatile double tiny = 0x0.0000000000001p-1022;
    volatile float float_inf = INFINITY;
    volatile long double long_zero = -0.0L;
    volatile double nan = NAN;
    if (feclearexcept(FE_ALL_EXCEPT)) return 1;
    if (isfinite(infinity_once()) || evaluations != 1) return 2;
    if (isfinite(float_inf) || isfinite(nan) || !isfinite(long_zero) || !isfinite(tiny)) return 3;
    if (fetestexcept(FE_INVALID)) return 4;
    if (fma(x, y, -1.0) != -0x1p-54) return 5;
    if (fesetround(FE_TONEAREST)) return 6;
    volatile double tie = 2.5, negative_tie = -3.5;
    long (*round_long)(double) = lrint;
    long long (*round_long_long)(double) = llrint;
    if (round_long(tie) != 2 || round_long_long(negative_tie) != -4) return 7;
    return 0;
}
