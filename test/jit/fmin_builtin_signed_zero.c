#include <math.h>

static volatile double negative_zero = -0.0;
static volatile double positive = 2.0;
#ifdef __ZEROCC__
static volatile double positive_zero = 0.0;
#endif
static int evaluations;

static double evaluate(double value) {
    ++evaluations;
    return value;
}

int main(void) {
    _Static_assert(sizeof(__builtin_fmin(0.0, 0.0)) == sizeof(double), "binary64 builtin result");
    if (!signbit(__builtin_fmin(-0.0, +0.0)) || !signbit(__builtin_fmin(+0.0, -0.0))) return 1;
    if (signbit(__builtin_fmin(+0.0, +0.0)) || !signbit(__builtin_fmin(-0.0, -0.0))) return 2;
    if (signbit(__builtin_fmin(-0, +0.0)) || !signbit(__builtin_fmin(-0.0f, +0x0p0))) return 3;
    if (__builtin_fmin(5.0, -2.0) != -2.0 || __builtin_fmin(__builtin_nan(""), 7.0) != 7.0) return 4;
    /* A non-tie has a portable sign even when GCC and libm implement
     * different mixed-zero tie rules. Still require both calls to run. */
    double runtime_min = __builtin_fmin(evaluate(negative_zero), evaluate(positive));
    if (evaluations != 2 || runtime_min != 0.0 || !signbit(runtime_min)) return 5;
#ifdef __ZEROCC__
    /* ZeroCC forwards a nonconstant call to the selected library. Its
     * mixed-zero result must agree with that same library, not a fixed sign. */
    double runtime_tie = __builtin_fmin(negative_zero, positive_zero);
    double (*volatile libm_min)(double, double) = fmin;
    double library_min = libm_min(negative_zero, positive_zero);
    if (runtime_tie != 0.0 || !!signbit(runtime_tie) != !!signbit(library_min)) return 6;
#endif
    return 0;
}
