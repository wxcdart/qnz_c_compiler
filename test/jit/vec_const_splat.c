/* Loop-invariant constants in vectorized loops (splat operand): float and int,
 * constant on either side, compile-time trip counts with and without a tail
 * (the vectorizer needs constant bounds). Values are small integers so float
 * results are exact and independent of evaluation precision. */
#include <stdio.h>
#define M 100
static float fa[M], fb[M], fo[M];
static int ia[M], ib[M], io[M];
#define KERNELS(N) \
__attribute__((noinline)) static void f_saxpy##N(float *o, const float *a, const float *b) { for (int i = 0; i < N; i++) o[i] = 2.0f * a[i] + b[i]; } \
__attribute__((noinline)) static void f_rhs##N(float *o, const float *a, const float *b) { for (int i = 0; i < N; i++) o[i] = a[i] * 0.5f - b[i]; } \
__attribute__((noinline)) static void f_add1_##N(float *o, const float *a, const float *b) { for (int i = 0; i < N; i++) o[i] = (a[i] + 1.0f) * b[i]; } \
__attribute__((noinline)) static void i_mul##N(int *o, const int *a, const int *b) { for (int i = 0; i < N; i++) o[i] = a[i] * 3 + b[i]; } \
__attribute__((noinline)) static void i_sub##N(int *o, const int *a, const int *b) { for (int i = 0; i < N; i++) o[i] = 100000 - a[i] + b[i] * -7; }
KERNELS(3)
KERNELS(4)
KERNELS(5)
KERNELS(63)
KERNELS(64)
KERNELS(67)
static void init(void) {
    for (int i = 0; i < M; i++) { fa[i] = (float)(i - 40); fb[i] = (float)(i % 9 - 4); fo[i] = -999; ia[i] = i * 5 - 200; ib[i] = i % 13 - 6; io[i] = -999; }
}
#define CHECK(N) \
    init(); f_saxpy##N(fo, fa, fb); \
    for (int i = 0; i < M; i++) if (fo[i] != (i < N ? 2.0f * fa[i] + fb[i] : -999.0f)) { printf("saxpy N=%d i=%d\n", N, i); return 1; } \
    init(); f_rhs##N(fo, fa, fb); \
    for (int i = 0; i < M; i++) if (fo[i] != (i < N ? fa[i] * 0.5f - fb[i] : -999.0f)) { printf("rhs N=%d i=%d\n", N, i); return 2; } \
    init(); f_add1_##N(fo, fa, fb); \
    for (int i = 0; i < M; i++) if (fo[i] != (i < N ? (fa[i] + 1.0f) * fb[i] : -999.0f)) { printf("add1 N=%d i=%d\n", N, i); return 3; } \
    init(); i_mul##N(io, ia, ib); \
    for (int i = 0; i < M; i++) if (io[i] != (i < N ? ia[i] * 3 + ib[i] : -999)) { printf("imul N=%d i=%d\n", N, i); return 4; } \
    init(); i_sub##N(io, ia, ib); \
    for (int i = 0; i < M; i++) if (io[i] != (i < N ? 100000 - ia[i] + ib[i] * -7 : -999)) { printf("isub N=%d i=%d\n", N, i); return 5; }
int main(void) {
    CHECK(3)
    CHECK(4)
    CHECK(5)
    CHECK(63)
    CHECK(64)
    CHECK(67)
    return 0;
}
