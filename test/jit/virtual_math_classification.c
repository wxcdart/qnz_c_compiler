#include <math.h>

_Static_assert(FP_NAN == 0 && FP_INFINITE == 1 && FP_ZERO == 2 &&
               FP_SUBNORMAL == 3 && FP_NORMAL == 4, "classification codes");

static volatile unsigned evaluations;
static volatile float negative_zero = -0.0f;
static volatile float small_float = 0x1p-149f;
static volatile double small_double = -0x1p-1074;
static volatile double lowest_normal = 0x1p-1022;

__attribute__((noinline)) static float read_once(void) {
    evaluations++;
    return small_float;
}

int main(void) {
    if (fpclassify(negative_zero) != FP_ZERO || !signbit(negative_zero)) return 1;
    if (fpclassify(read_once()) != FP_SUBNORMAL || evaluations != 1) return 2;
    if (fpclassify(small_double) != FP_SUBNORMAL || !signbit(small_double)) return 3;
    if (isnormal(small_double) || isnormal(small_float)) return 4;
    if (!isnormal(lowest_normal) || fpclassify(lowest_normal) != FP_NORMAL) return 5;
    volatile double inf = INFINITY;
    volatile double nan = NAN;
    if (fpclassify(inf) != FP_INFINITE || fpclassify(nan) != FP_NAN) return 6;
    return 0;
}
