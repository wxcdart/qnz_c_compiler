/* Sprint 597: runtime-bound fixed-width vectorization on every SIMD
 * target (was x86-64 only; default AArch64 NEON and RISC-V64 runtime
 * loops stayed scalar), plus nonzero constant initial values and
 * <= bounds.  Sizes cover negative, zero, below-width, exact-width
 * and tail trips; expected values are the scalar model on every
 * target at -O0..-O3. */
#include <stdio.h>

#define M 160
static float fa[M], fb[M], fo[M];
static double da[M], dob[M];
static int ia[M], ib[M], io[M];

__attribute__((noinline)) static void f_add(float *o, const float *a, const float *b, int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static void f_init1(float *o, const float *a, const float *b, int n) {
    for (int i = 1; i < n; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static void f_le(float *o, const float *a, const float *b, int n) {
    for (int i = 0; i <= n; i++) o[i] = a[i] - b[i];
}
__attribute__((noinline)) static void f_init2_le(float *o, const float *a, const float *b, int n) {
    for (int i = 2; i <= n; i++) o[i] = a[i] * b[i];
}
__attribute__((noinline)) static void f_rev(float *o, const float *a, const float *b, int n) {
    for (int i = 0; n > i; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static void f_stride2(float *o, const float *a, const float *b, int n) {
    for (int i = 0; i < n; i++) o[i] = a[2 * i] + b[i];
}
__attribute__((noinline)) static void d_add(double *o, const double *a, int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] + a[i];
}
__attribute__((noinline)) static void i_add(int *o, const int *a, const int *b, int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static void i_cond(int *o, const int *a, const int *b, int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] > b[i] ? a[i] : b[i];
}

static void init(void) {
    for (int i = 0; i < M; i++) {
        fa[i] = (float)(i - 40);
        fb[i] = (float)(i % 9 - 4);
        fo[i] = -999.0f;
        da[i] = i * 3 - 7;
        dob[i] = -999.0;
        ia[i] = i * 5 - 200;
        ib[i] = i % 13 - 6;
        io[i] = -999;
    }
}

int main(void) {
    int sizes[] = {-5, -1, 0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 67};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k];
        int e = n < 0 ? 0 : n;
        init(); f_add(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (i < e ? fa[i] + fb[i] : -999.0f)) { printf("f_add n=%d i=%d\n", n, i); return 1; }
        init(); f_init1(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (i >= 1 && i < e ? fa[i] + fb[i] : -999.0f)) { printf("f_init1 n=%d i=%d\n", n, i); return 2; }
        init(); f_le(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (n >= 0 && i <= n ? fa[i] - fb[i] : -999.0f)) { printf("f_le n=%d i=%d\n", n, i); return 3; }
        init(); f_init2_le(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (i >= 2 && i <= n ? fa[i] * fb[i] : -999.0f)) { printf("f_init2_le n=%d i=%d\n", n, i); return 4; }
        init(); f_rev(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (i < e ? fa[i] + fb[i] : -999.0f)) { printf("f_rev n=%d i=%d\n", n, i); return 5; }
        init(); f_stride2(fo, fa, fb, n);
        for (int i = 0; i < M; i++)
            if (fo[i] != (i < e ? fa[2 * i] + fb[i] : -999.0f)) { printf("f_stride2 n=%d i=%d\n", n, i); return 6; }
        init(); d_add(dob, da, n);
        for (int i = 0; i < M; i++)
            if (dob[i] != (i < e ? da[i] + da[i] : -999.0)) { printf("d_add n=%d i=%d\n", n, i); return 7; }
        init(); i_add(io, ia, ib, n);
        for (int i = 0; i < M; i++)
            if (io[i] != (i < e ? ia[i] + ib[i] : -999)) { printf("i_add n=%d i=%d\n", n, i); return 8; }
        init(); i_cond(io, ia, ib, n);
        for (int i = 0; i < M; i++)
            if (io[i] != (i < e ? (ia[i] > ib[i] ? ia[i] : ib[i]) : -999)) { printf("i_cond n=%d i=%d\n", n, i); return 9; }
    }
    printf("ok\n");
    return 0;
}
