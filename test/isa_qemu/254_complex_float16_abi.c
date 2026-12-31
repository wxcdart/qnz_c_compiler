/* Sprint 1496: _Complex _Float16 as an argument, result, variadic argument,
 * record member and nested-function parameter past the FP registers. */
#include <stdarg.h>
#include <stdio.h>

typedef _Complex _Float16 ch;
struct chf { ch z; float f; };

static int num(ch z) { return (int)(__real__ z * 100 + __imag__ z); }

__attribute__((noinline)) static ch second(ch a, ch b) { (void)a; return b; }

__attribute__((noinline)) static int after7(double a, double b, double c, double d,
                                            double e, double f, double g, ch z, float h) {
    return (int)(a + b + c + d + e + f + g + h) * 10000 + num(z);
}

__attribute__((noinline)) static int member(struct chf s) { return num(s.z) * 10 + (int)s.f; }

__attribute__((noinline)) static void va(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        ch z = va_arg(ap, ch);
        int tag = va_arg(ap, int);
        printf("va %d %d\n", num(z), tag);
    }
    va_end(ap);
}

static int call(int (*g)(double, double, double, double, double, double, double, ch, int),
                ch z) {
    return g(1, 2, 3, 4, 5, 6, 7, z, 9);
}

int main(void) {
    ch a, b;
    __real__ a = 3;
    __imag__ a = 4;
    __real__ b = 5;
    __imag__ b = 6;
    struct chf s = {b, 2};
    int cap = 1;
    int inner(double p, double q, double r, double t, double u, double v, double w,
              ch z, int k) {
        return (int)(p + q + r + t + u + v + w) * 10000 + num(z) + k + cap;
    }
    printf("%d %d %d %d\n", num(second(a, b)), after7(1, 2, 3, 4, 5, 6, 7, a, 8),
           member(s), call(inner, b));
    va(3, a, 1, b, 2, a, 3);
    return 0;
}
