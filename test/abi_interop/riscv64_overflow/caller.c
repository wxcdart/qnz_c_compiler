#include "cases.h"

int main(void) {
    volatile float single = -9.25f;
    volatile double dbl = -9.5;
    if (!overflow_float_gp(FP8_VALS, single, -20, 10.5, 11.25f)) return 1;
    if (!overflow_double_last_gp(I7_VALS, FP8_VALS, dbl, -20, 10.25f)) return 2;
    if (!overflow_float_var_gp(FP8_VALS, single, 10.5, 11.5, -12, 13.5)) return 3;
    if (!overflow_double_var_last_gp(I7_VALS, FP8_VALS, dbl, -10, 11.5)) return 4;
    if (!overflow_float_var_stack(I7_VALS, -16, FP8_VALS, single, 10.5, 11.5, -12)) return 5;
    int (*volatile fixed)(F8, float, int, double, float) = overflow_float_gp;
    if (!fixed(FP8_VALS, single, -20, 10.5, 11.25f)) return 6;
    int (*volatile variadic)(F8, float, double, ...) = overflow_float_var_gp;
    if (!variadic(FP8_VALS, single, 10.5, 11.5, -12, 13.5)) return 7;
    return 0;
}
