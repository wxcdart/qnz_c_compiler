/* Capturing nested functions: user args marshal against the source-level
 * params, not the hidden capture params. Doubles after a capture, and more
 * int args than registers (the capture takes a GP slot). */
#include <stdio.h>
static int fpcap(double d, double *out) {
    double s = d * 2.0;
    double inn(double a) { *out = a + s; return 0; }
    double (*fp)(double) = inn;
    inn(41.5);
    if (*out != 42.5) return 1;
    *out = 0; fp(41.5);
    return *out == 42.5 ? 0 : 2;
}
static int many(int x, int *out) {
    int cap = x;
    double capd = x * 0.5;
    int inm(int a, int b, int c, int d, int e, int f, int g, int h, int i, double p, double q) {
        *out = a + b + c + d + e + f + g + h + i + (int)(p + q) + cap + (int)capd;
        return 0;
    }
    int (*fp)(int, int, int, int, int, int, int, int, int, double, double) = inm;
    inm(1, 2, 3, 4, 5, 6, 7, 8, 9, 10.0, 20.0);
    if (*out != 76) return 3;
    *out = 0; fp(1, 2, 3, 4, 5, 6, 7, 8, 9, 10.0, 20.0);
    return *out == 76 ? 0 : 4;
}
int main(void) {
    double r = 0; int i = 0;
    int rc = fpcap(0.5, &r);
    if (!rc) rc = many(1, &i);
    if (rc) { printf("FAIL %d\n", rc); return 1; }
    printf("ok\n");
    return 0;
}
