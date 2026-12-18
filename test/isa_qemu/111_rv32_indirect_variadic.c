/* Sprint 737: RISC-V32 indirect variadic call tail read wrong after
 * named FP arguments. The pointee-signature variadic detection covered
 * AArch32 and RISC-V64 indirect calls but not RISC-V32, so the tail
 * marshalled as named arguments. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static double v(float a, double b, ...) {
    va_list ap; va_start(ap, b);
    int t = va_arg(ap, int);
    double u = va_arg(ap, double);
    va_end(ap);
    return a + b + t + u;
}
__attribute__((noinline)) static double v9(double a, double b, double c,
        double d, double e, double f, double g, double h, double i, ...) {
    va_list ap; va_start(ap, i);
    int t = va_arg(ap, int);
    double u = va_arg(ap, double);
    va_end(ap);
    return a + b + c + d + e + f + g + h + i + t + u;
}

int main(void) {
    double (*volatile p)(float, double, ...) = v;
    double (*volatile q)(double, double, double, double, double, double,
                         double, double, double, ...) = v9;
    printf("%g %g %g %g\n", v(1.5f, 2.5, 3, 4.5), p(1.5f, 2.5, 3, 4.5),
           v9(1, 2, 3, 4, 5, 6, 7, 8, 9, 100, 1000.5),
           q(1, 2, 3, 4, 5, 6, 7, 8, 9, 100, 1000.5));
    return 0;
}
