/* test/jit/avx512_vec_splat.c - loop-invariant constants in 256/512-bit vectorized loops.
 * Constant trip counts with and without tails; float, double and int32 lanes. Values are small
 * integers or halves so float/double results are exact. Prints one checksum per kernel so the
 * gcc differential gate compares them. */
#include <stdio.h>
#define M 100
static float fa[M], fb[M], fo[M];
static double da[M], db[M], dd[M];
static int ia[M], ib[M], io[M];
#define KERNELS(N) \
__attribute__((noinline)) static void f_a##N(float *o, const float *a, const float *b) { for (int i = 0; i < N; i++) o[i] = 2.0f * a[i] + b[i]; } \
__attribute__((noinline)) static void f_b##N(float *o, const float *a, const float *b) { for (int i = 0; i < N; i++) o[i] = (a[i] + 1.0f) * b[i] - 0.5f; } \
__attribute__((noinline)) static void d_a##N(double *o, const double *a, const double *b) { for (int i = 0; i < N; i++) o[i] = a[i] * 3.0 - b[i]; } \
__attribute__((noinline)) static void d_b##N(double *o, const double *a, const double *b) { for (int i = 0; i < N; i++) o[i] = (a[i] + 0.25) * 2.0 + b[i]; } \
__attribute__((noinline)) static void i_a##N(int *o, const int *a, const int *b) { for (int i = 0; i < N; i++) o[i] = a[i] * 3 + b[i] - 7; } \
__attribute__((noinline)) static void i_b##N(int *o, const int *a, const int *b) { for (int i = 0; i < N; i++) o[i] = (a[i] + 100000) * 5 + (b[i] ^ 255); }
KERNELS(8) KERNELS(16) KERNELS(17) KERNELS(32) KERNELS(35) KERNELS(64) KERNELS(67)
static long sumf(const float *p, int n) { double s = 0; for (int i = 0; i < M; i++) s += p[i] * (1 + i % 7); return (long)s + n; }
static long sumd(const double *p, int n) { double s = 0; for (int i = 0; i < M; i++) s += p[i] * (1 + i % 7); return (long)s + n; }
static long sumi(const int *p, int n) { long s = 0; for (int i = 0; i < M; i++) s += (long)p[i] * (1 + i % 7); return s + n; }
#define RUN(N) do { \
    for (int i = 0; i < M; i++) fo[i] = -1, dd[i] = -1, io[i] = -1; \
    f_a##N(fo, fa, fb); printf("f_a%d %ld\n", N, sumf(fo, N)); \
    f_b##N(fo, fa, fb); printf("f_b%d %ld\n", N, sumf(fo, N)); \
    d_a##N(dd, da, db); printf("d_a%d %ld\n", N, sumd(dd, N)); \
    d_b##N(dd, da, db); printf("d_b%d %ld\n", N, sumd(dd, N)); \
    i_a##N(io, ia, ib); printf("i_a%d %ld\n", N, sumi(io, N)); \
    i_b##N(io, ia, ib); printf("i_b%d %ld\n", N, sumi(io, N)); \
} while (0)
int main(void) {
    for (int i = 0; i < M; i++) {
        fa[i] = (float)(i % 11) - 3.0f; fb[i] = (float)(i % 5) + 0.5f;
        da[i] = (double)(i % 13) - 4.0; db[i] = (double)(i % 3) + 0.5;
        ia[i] = i * 3 - 50; ib[i] = i * 7 + 1;
    }
    RUN(8); RUN(16); RUN(17); RUN(32); RUN(35); RUN(64); RUN(67);
    return 0;
}
