#include <math.h>

static volatile double negative_zero = -0.0;
static volatile double positive_zero = 0.0;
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
    double runtime_min = __builtin_fmin(evaluate(negative_zero), evaluate(positive_zero));
    if (evaluations != 2 || runtime_min != 0.0) return 5;
    double (*volatile libm_min)(double, double) = fmin;
    double library_min = libm_min(negative_zero, positive_zero);
    if (!!signbit(runtime_min) != !!signbit(library_min)) return 6;
    return 0;
}
