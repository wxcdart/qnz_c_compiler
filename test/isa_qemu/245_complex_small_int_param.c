/* _Complex char/short parameters are one word on 32-bit targets, but were
 * read from an 8-byte stack stride (Sprint 1471). */
#include <stdio.h>

static int f(long a, long b, long c, long d, long e, long g, long h,
             _Complex short v, _Complex char w, long t) {
    printf("%ld %d %d %d %d %ld\n", a + b + c + d + e + g + h, __real__ v, __imag__ v,
           __real__ w, __imag__ w, t);
    return 0;
}

static int g3(long a, long b, long c, _Complex char w, _Complex short v) {
    printf("%ld %d %d %d %d\n", a + b + c, __real__ w, __imag__ w, __real__ v, __imag__ v);
    return 0;
}

int main(void) {
    _Complex short v;
    _Complex char w;
    __real__ v = 11;
    __imag__ v = -22;
    __real__ w = 33;
    __imag__ w = -44;
    return f(1, 2, 3, 4, 5, 6, 7, v, w, 99) + g3(1, 2, 3, w, v);
}
