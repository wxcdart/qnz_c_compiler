#include <stdarg.h>

int fixed_check(int shifted, int sentinel) {
    return shifted == 12 && sentinel == 17;
}

int tail_check(int marker, ...) {
    va_list ap;
    va_start(ap, marker);
    int s = va_arg(ap, int);
    int t = va_arg(ap, int);
    va_end(ap);
    return marker == 9 && s == 12 && t == 17;
}

int pad_check(int a, int b, int c, int d, int e, int f, int g, int h,
              int shifted, int sentinel) {
    return a + b + c + d + e + f + g + h == 36 && shifted == 12 &&
           sentinel == 17;
}

unsigned long long widen_check(unsigned x, long long n) {
    return (unsigned long long)(x << n);
}
