/* Sprint 979: long double _Complex mul/div lower to the zero_rt helper
 * zc_ext80_complex_product; AOT linking must resolve it from the
 * zero_rt archive (cold-tree omission gave undefined references). */
#include <stdio.h>
#include <complex.h>

int main(int argc, char **argv) {
    (void)argv;
    long double _Complex a = argc + 2 * I, b = 3 + 4 * I;
    long double _Complex p = a * b, q = a / b;
    printf("%.2Lf %.2Lf %.2Lf %.2Lf\n", creall(p), cimagl(p),
           creall(q), cimagl(q));
    return 0;
}
