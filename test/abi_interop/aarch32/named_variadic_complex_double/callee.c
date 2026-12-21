#include "cases.h"
#include <stdarg.h>

static int classify(double _Complex value) {
    return (__real__ value == 3.25 ? 0 : 1) | (__imag__ value == -7.5 ? 0 : 2);
}

int cx_first(double _Complex value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    va_end(ap);
    return classify(value) | (tag == 41 ? 0 : 4) | (tail == 73 ? 0 : 8);
}

int cx_split(int prefix, double _Complex value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    va_end(ap);
    return classify(value) | (tag == 41 ? 0 : 4) | (tail == 73 ? 0 : 8) | (prefix == 29 ? 0 : 16);
}

int cx_spill(int a, int b, int c, double _Complex value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    va_end(ap);
    return classify(value) | (tag == 41 ? 0 : 4) | (tail == 73 ? 0 : 8) | ((a == 29 && b == 13 && c == 19) ? 0 : 16);
}

int fixed_ctrl(double _Complex value, int tag, int tail) {
    return classify(value) | (tag == 41 ? 0 : 4) | (tail == 73 ? 0 : 8);
}

int real_ctrl(int prefix, double value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    va_end(ap);
    return (value == 3.25 ? 0 : 1) | (tag == 41 ? 0 : 4) | (tail == 73 ? 0 : 8) | (prefix == 29 ? 0 : 16);
}

int cx_padded(int a, int b, int c, int d, int e, double _Complex value, int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    int tail = va_arg(ap, int);
    double more = va_arg(ap, double);
    va_end(ap);
    return classify(value) | (tag == 41 ? 0 : 4) | (tail == 73 && more == -1.25 ? 0 : 8) |
           ((a == 29 && b == 13 && c == 19 && d == 23 && e == 31) ? 0 : 16);
}
