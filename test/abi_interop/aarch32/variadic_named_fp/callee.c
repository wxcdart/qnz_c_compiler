#include <stdarg.h>
#include "cases.h"

int reg_float(float f, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    double tail = va_arg(ap, double);
    va_end(ap);
    return f == 3.5f && tag == 17 && tail == -8.0;
}

int reg_double(int tag, double d, ...) {
    va_list ap;
    va_start(ap, d);
    int tail = va_arg(ap, int);
    va_end(ap);
    return tag == 17 && d == 2.5 && tail == 31;
}

int named_pair(float f, int tag, double d, ...) {
    va_list ap;
    va_start(ap, d);
    int tail = va_arg(ap, int);
    va_end(ap);
    return f == 3.5f && tag == 17 && d == 2.5 && tail == 31;
}

int stacked(int a, int b, int c, float f, int tag, double d, float g, int end, ...) {
    va_list ap;
    va_start(ap, end);
    int tail = va_arg(ap, int);
    double value = va_arg(ap, double);
    va_end(ap);
    return a == 1 && b == 2 && c == 3 && f == 3.5f && tag == 17 && d == 2.5 &&
           g == -1.25f && end == 41 && tail == 31 && value == -8.0;
}

int hole(int a, int b, int c, double d, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    va_end(ap);
    return a == 1 && b == 2 && c == 3 && d == 2.5 && tag == 17 && tail == 31;
}
