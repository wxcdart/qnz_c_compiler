/* Sprint 1400: LICM rename-hoists invariant stack-slot loads (parameter
 * slots reload every iteration on RISC-V otherwise). The in-place
 * SEXT32 of the bound must still feed the compare, and
 * zero-trip / negative-trip loops must stay exact. */
#include <stdio.h>

__attribute__((noinline)) static void scale(int *d, const int *s, int n, int k) {
    for (int i = 0; i < n; i++) d[i] = s[i] * k + 1;
}
__attribute__((noinline)) static long suml(long *a, long n) {
    long t = 0;
    for (long i = 0; i < n; i++) t += a[i];
    return t;
}
static double mb[3][3], mc[2][3];
__attribute__((noinline)) static void matmul_step(void) {
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++) {
            double t = 0;
            for (int k = 0; k < 3; k++) t += (i + k + 1) * mb[k][j];
            mc[i][j] = t;
        }
}

int main(void) {
    int s[64], d[64];
    long a[64];
    for (int i = 0; i < 64; i++) { s[i] = i - 20; a[i] = i; d[i] = -7; }
    scale(d, s, 64, 3);
    if (d[0] != -59 || d[63] != 130) { printf("scale %d %d\n", d[0], d[63]); return 1; }
    scale(d, s, -5, 3);
    scale(d, s, 0, 3);
    if (d[0] != -59) { printf("zero-trip %d\n", d[0]); return 1; }
    if (suml(a, 64) != 2016 || suml(a, 0) != 0) { printf("suml\n"); return 1; }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) mb[i][j] = i * 3 + j + 1;
    matmul_step();
    if (mc[0][0] != 1 + 2 * 4 + 3 * 7 || mc[1][2] != 2 * 3 + 3 * 6 + 4 * 9) {
        printf("matmul %f %f\n", mc[0][0], mc[1][2]); return 1;
    }
    return 0;
}
