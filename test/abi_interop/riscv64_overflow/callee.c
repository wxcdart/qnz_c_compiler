#include <stdarg.h>
#include "cases.h"

int overflow_float_gp(F8, float i, int k, double j, float l) {
    return FP8_OK && i == -9.25f && k == -20 && j == 10.5 && l == 11.25f;
}

int overflow_double_last_gp(I7, D8, double i, int k, float j) {
    return I7_OK && FP8_OK && i == -9.5 && k == -20 && j == 10.25f;
}

int overflow_float_var_gp(F8, float i, double j, ...) {
    va_list ap;
    va_start(ap, j);
    double k = va_arg(ap, double);
    int l = va_arg(ap, int);
    double m = va_arg(ap, double);
    va_end(ap);
    return FP8_OK && i == -9.25f && j == 10.5 && k == 11.5 && l == -12 && m == 13.5;
}

int overflow_double_var_last_gp(I7, D8, double i, ...) {
    va_list ap;
    va_start(ap, i);
    int j = va_arg(ap, int);
    double k = va_arg(ap, double);
    va_end(ap);
    return I7_OK && FP8_OK && i == -9.5 && j == -10 && k == 11.5;
}

int overflow_float_var_stack(I7, int p8, F8, float i, double j, ...) {
    va_list ap;
    va_start(ap, j);
    double k = va_arg(ap, double);
    int l = va_arg(ap, int);
    va_end(ap);
    return I7_OK && p8 == -16 && FP8_OK && i == -9.25f && j == 10.5 && k == 11.5 && l == -12;
}
