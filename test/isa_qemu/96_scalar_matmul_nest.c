/* Sprint 670: exact rectangular nest, FP order, and refused variants. */
#include <stdint.h>
#include <stdio.h>

#define ROWS 3
#define COLS 7
#define DEPTH 5

static double a[ROWS][DEPTH], b[DEPTH][COLS], out[ROWS][COLS];
static volatile double va[ROWS][DEPTH];
static double out_v[ROWS][COLS], out_short[ROWS][COLS], out_zero[ROWS][COLS];
static double paired[2][2], factor[2][2];
static double a1[1][1], b1[1][1], out1[1][1];

__attribute__((noinline)) void matmul_exact(void) {
    for (int i = 0; i < ROWS; ++i) {
        for (int j = 0; j < COLS; ++j) {
            double s = 0;
            for (int k = 0; k < DEPTH; ++k) s += a[i][k] * b[k][j];
            out[i][j] = s;
        }
    }
}

__attribute__((noinline)) void matmul_one(void) {
    for (int i = 0; i < 1; ++i) for (int j = 0; j < 1; ++j) {
        double s = 0;
        for (int k = 0; k < 1; ++k) s += a1[i][k] * b1[k][j];
        out1[i][j] = s;
    }
}

__attribute__((noinline)) void matmul_volatile(void) {
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < COLS; ++j) {
        double s = 0;
        for (int k = 0; k < DEPTH; ++k) s += va[i][k] * b[k][j];
        out_v[i][j] = s;
    }
}

__attribute__((noinline)) void matmul_alias(void) {
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) {
        double s = 0;
        for (int k = 0; k < 2; ++k) s += paired[i][k] * factor[k][j];
        paired[i][j] = s;
    }
}

__attribute__((noinline)) void matmul_short(void) {
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < COLS; ++j) {
        double s = 0;
        for (int k = 0; k < 1; ++k) s += a[i][k] * b[k][j];
        out_short[i][j] = s;
    }
}

__attribute__((noinline)) void matmul_zero(void) {
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < COLS; ++j) {
        double s = 0;
        for (int k = 0; k < 0; ++k) s += a[i][k] * b[k][j];
        out_zero[i][j] = s;
    }
}

static uint64_t bits(double v) {
    union { double d; uint64_t u; } cvt;
    cvt.d = v;
    return cvt.u;
}

int main(void) {
    for (int i = 0; i < ROWS; ++i) {
        a[i][0] = 18014398509481984.0;
        a[i][1] = i + 1;
        a[i][2] = -18014398509481984.0;
        a[i][3] = -0.0;
        a[i][4] = (i - 1) * 0.125;
        for (int k = 0; k < DEPTH; ++k) va[i][k] = a[i][k];
    }
    for (int k = 0; k < DEPTH; ++k) for (int j = 0; j < COLS; ++j) b[k][j] = j - 2;
    matmul_exact();
    matmul_volatile();
    matmul_short();
    matmul_zero();
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < COLS; ++j) {
        volatile double s = 0;
        for (int k = 0; k < DEPTH; ++k) {
            volatile double product = a[i][k] * b[k][j];
            s += product;
        }
        if (bits(s) != bits(out[i][j]) || bits(s) != bits(out_v[i][j])) return 1;
        if (bits(0.0 + a[i][0] * b[0][j]) != bits(out_short[i][j]) || out_zero[i][j] != 0.0) return 2;
    }
    paired[0][0] = 1; paired[0][1] = 2; paired[1][0] = 3; paired[1][1] = 4;
    factor[0][0] = 2; factor[0][1] = 3; factor[1][0] = 4; factor[1][1] = 5;
    matmul_alias();
    if (paired[0][0] != 10 || paired[0][1] != 40 || paired[1][0] != 22 || paired[1][1] != 86) return 3;
    a1[0][0] = -2.0;
    b1[0][0] = 3.0;
    matmul_one();
    if (out1[0][0] != -6.0) return 4;
    puts("scalar matmul nest ok");
    return 0;
}
