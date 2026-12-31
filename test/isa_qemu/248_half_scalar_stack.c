/* isa-skip: aarch32 thumb (half records crash there; separate open bug)
 * _Float16 past the FP argument registers, and beside doubles in a record
 * (Sprint 1477). */
#include <stdio.h>

typedef struct { _Float16 a, b; } H2;

static int f(double a, double b, double c, double d, double e, double g,
             double h, double i, _Float16 x, H2 y, _Float16 z) {
    return (int)(a + b + c + d + e + g + h + i) * 1000 + (int)x * 100 + (int)y.a * 10 +
           (int)y.b + (int)z * 10000;
}

int main(void) {
    int (*volatile p)(double, double, double, double, double, double, double, double,
                      _Float16, H2, _Float16) = f;
    H2 y = {3, 4};
    printf("%d\n", p(1, 1, 1, 1, 1, 1, 1, 1, 5, y, 6));
    return 0;
}
