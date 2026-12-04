/* Runtime (non-constant) trip counts: vector body to n & ~(width-1), scalar
 * remainder after. Covers n = 0, negative, below width, exact multiples,
 * tails, int/float/double/short elements, in-place update and constants. */
#include <stdio.h>
#define M 140
static float fa[M], fb[M], fo[M];
static double da[M], dob[M];
static int ia[M], ib[M], io[M];
static short sa[M], so[M];
__attribute__((noinline)) static void f_add(float *o, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) o[i] = a[i] + b[i]; }
__attribute__((noinline)) static void f_saxpy(float *o, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) o[i] = 2.0f * a[i] + b[i]; }
__attribute__((noinline)) static void d_add(double *o, const double *a, int n) { for (int i = 0; i < n; i++) o[i] = a[i] + a[i]; }
__attribute__((noinline)) static void i_add(int *o, const int *a, const int *b, int n) { for (int i = 0; i < n; i++) o[i] = a[i] + b[i]; }
__attribute__((noinline)) static void i_inpl(int *a, const int *b, int n) { for (int i = 0; i < n; i++) a[i] = a[i] + b[i]; }
__attribute__((noinline)) static void s_add(short *o, const short *a, int n) { for (int i = 0; i < n; i++) o[i] = a[i] + a[i]; }
static void init(void) {
    for (int i = 0; i < M; i++) { fa[i] = (float)(i - 40); fb[i] = (float)(i % 9 - 4); fo[i] = -999; da[i] = i * 3 - 7; dob[i] = -999;
        ia[i] = i * 5 - 200; ib[i] = i % 13 - 6; io[i] = -999; sa[i] = (short)(i - 30); so[i] = -999; }
}
int main(void) {
    int sizes[] = {-5, 0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 67, 100, 128, 131};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k]; int e = n < 0 ? 0 : n;
        init(); f_add(fo, fa, fb, n);
        for (int i = 0; i < M; i++) if (fo[i] != (i < e ? fa[i] + fb[i] : -999.0f)) { printf("f_add n=%d i=%d\n", n, i); return 1; }
        init(); f_saxpy(fo, fa, fb, n);
        for (int i = 0; i < M; i++) if (fo[i] != (i < e ? 2.0f * fa[i] + fb[i] : -999.0f)) { printf("saxpy n=%d i=%d\n", n, i); return 2; }
        init(); d_add(dob, da, n);
        for (int i = 0; i < M; i++) if (dob[i] != (i < e ? da[i] + da[i] : -999.0)) { printf("d_add n=%d i=%d\n", n, i); return 3; }
        init(); i_add(io, ia, ib, n);
        for (int i = 0; i < M; i++) if (io[i] != (i < e ? ia[i] + ib[i] : -999)) { printf("i_add n=%d i=%d\n", n, i); return 4; }
        init(); i_inpl(ia, ib, n);
        for (int i = 0; i < M; i++) if (ia[i] != (i < e ? (i * 5 - 200) + ib[i] : i * 5 - 200)) { printf("i_inpl n=%d i=%d\n", n, i); return 5; }
        init(); s_add(so, sa, n);
        for (int i = 0; i < M; i++) if (so[i] != (i < e ? (short)(sa[i] + sa[i]) : -999)) { printf("s_add n=%d i=%d\n", n, i); return 6; }
    }
    printf("ok\n");
    return 0;
}
