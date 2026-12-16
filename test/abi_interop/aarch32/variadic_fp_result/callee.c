#include "cases.h"

float variadic_float(int tag, ...) {
    if (tag == 1) return -0x1.23456p+7f;
    return 9;
}

double variadic_double(int tag, ...) {
    if (tag == 1) return 0x1.23456789abcdep-13;
    return -13;
}

float fixed_float(int tag) { return tag + 0.25f; }
double fixed_double(int tag) { return tag - 0.125; }
int variadic_int(int tag, ...) { return tag + 17; }
