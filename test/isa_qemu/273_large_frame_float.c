/* Sprint 1589: floating point in frames far beyond a 12-bit offset. RV32 soft
 * float keeps its spill slots below the locals. */
#include <stdarg.h>
#include <stdio.h>

__attribute__((noinline)) static double big(int n, double a, double b) {
    volatile double pad[3000];
    volatile char tail[70000];
    pad[0] = a;
    pad[2999] = b;
    tail[0] = 1;
    tail[69999] = 2;
    double s = 0;
    for (int i = 0; i < n; i++)
        s = s * 0.5 + pad[0] * pad[2999] + tail[69999] + (float)a + (a < b) + (int)b;
    return s + tail[0];
}

__attribute__((noinline)) static double sum(int k, ...) {
    volatile char t[5000];
    va_list ap;
    va_start(ap, k);
    t[4999] = 1;
    double s = t[4999];
    for (int i = 0; i < k; i++) s += va_arg(ap, double) * 2;
    va_end(ap);
    return s;
}

static volatile double x = 1.5, y = 2.5;

int main(void) {
    printf("%.17g %.17g\n", big(5, x, y), sum(4, x, y, x + y, y - x));
    return 0;
}
