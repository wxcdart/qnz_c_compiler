/* Reductions with a runtime trip count: vector accumulator over n & -width
 * elements, horizontal sum, scalar remainder. n covers zero, negative, below
 * the width, exact multiples and tails. Values are small integers so float
 * and double sums are exact regardless of summation order. */
#include <stdio.h>
#define M 140
static int ia[M], ib[M];
static float fa[M], fb[M];
static double da[M];
__attribute__((noinline)) static int i_sum(const int *a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
__attribute__((noinline)) static int i_sum5(const int *a, int n) { int s = 5; for (int i = 0; i < n; i++) s += a[i]; return s; }
__attribute__((noinline)) static int i_dot(const int *a, const int *b, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i] * b[i]; return s; }
__attribute__((noinline)) static float f_sum(const float *a, int n) { float s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
__attribute__((noinline)) static float f_dot(const float *a, const float *b, int n) { float s = 0; for (int i = 0; i < n; i++) s += a[i] * b[i]; return s; }
__attribute__((noinline)) static double d_sum(const double *a, int n) { double s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
/* r += a[i] + y: the first add is arr[i] + invariant, not the accumulation
 * (the vectorizer used to take y as the accumulator and miscompile this). */
__attribute__((noinline)) static int i_inv(const int *a, int n, int y) { int r = 0; for (int i = 0; i < n; i++) r += a[i] + y; return r; }
__attribute__((noinline)) static int i_inv64(const int *a, int y) { int r = 0; for (int i = 0; i < 64; i++) r += a[i] + y; return r; }
int main(void) {
    for (int i = 0; i < M; i++) { ia[i] = i * 5 - 200; ib[i] = i % 13 - 6; fa[i] = (float)(i - 40); fb[i] = (float)(i % 9 - 4); da[i] = i * 3 - 7; }
    int sizes[] = {-5, 0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 67, 100, 128, 131};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k], e = n < 0 ? 0 : n;
        int s = 0, s5 = 5, d = 0; float fs = 0, fd = 0; double ds = 0;
        for (int i = 0; i < e; i++) { s += ia[i]; s5 += ia[i]; d += ia[i] * ib[i]; fs += fa[i]; fd += fa[i] * fb[i]; ds += da[i]; }
        if (i_sum(ia, n) != s) { printf("i_sum n=%d\n", n); return 1; }
        if (i_sum5(ia, n) != s5) { printf("i_sum5 n=%d\n", n); return 2; }
        if (i_dot(ia, ib, n) != d) { printf("i_dot n=%d\n", n); return 3; }
        if (f_sum(fa, n) != fs) { printf("f_sum n=%d\n", n); return 4; }
        if (f_dot(fa, fb, n) != fd) { printf("f_dot n=%d\n", n); return 5; }
        { int r = 0; for (int i = 0; i < e; i++) r += ia[i] + 9; if (i_inv(ia, n, 9) != r) { printf("i_inv n=%d\n", n); return 7; } }
        if (d_sum(da, n) != ds) { printf("d_sum n=%d\n", n); return 6; }
    }
    { int r = 0; for (int i = 0; i < 64; i++) r += ia[i] + 9; if (i_inv64(ia, 9) != r) { printf("i_inv64\n"); return 8; } }
    printf("ok\n");
    return 0;
}
