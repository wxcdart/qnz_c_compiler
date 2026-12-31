/* va_start in a nested function that captures a floating record or complex
 * long double: the capture is a pointer, not FP registers (Sprint 1466). */
#include <stdarg.h>
#include <stdio.h>

struct D2 { double a, b; };

int main(void) {
    _Complex long double v;
    struct D2 h = { 2.5, 4.5 };
    __real__ v = 9.5L;
    __imag__ v = 1;

    int f(int a, ...) {
        va_list ap;
        va_start(ap, a);
        _Complex double w = va_arg(ap, _Complex double);
        int i = va_arg(ap, int);
        va_end(ap);
        return a == 1 && __real__ w == 1.5 && __imag__ w == 2.5 && i == 7 &&
               __real__ v == 9.5L;
    }
    int g(int a, ...) {
        va_list ap;
        va_start(ap, a);
        double d = va_arg(ap, double);
        int i = va_arg(ap, int);
        va_end(ap);
        return a == 1 && d == 1.5 && i == 7 && h.a == 2.5 && h.b == 4.5;
    }
    printf("%d %d\n", f(1, 1.5 + 2.5 * 1.0i, 7), g(1, 1.5, 7));
    return 0;
}
