/* Sprint 645: paired row/column loads from rectangular static doubles.
 * Include varying columns, a zero-trip path, side entry and live GPRs. */
#include <stdio.h>

#define R 7
#define C 11
#define K 19
static double a[R][K], b[K][C], result[R][C];

__attribute__((noinline)) void product(void) {
    for (int i = 0; i < R; ++i)
        for (int j = 0; j < C; ++j) {
            double s = 0.0;
            for (int k = 0; k < K; ++k) s += a[i][k] * b[k][j];
            result[i][j] = s;
        }
}

/* j==0 is genuinely zero-trip; later columns use the same preheader. */
__attribute__((noinline)) void triangular(void) {
    for (int i = 0; i < R; ++i)
        for (int j = 0; j < C; ++j) {
            double s = 0.0;
            for (int k = 0; k < j; ++k) s += a[i][k] * b[k][j];
            result[i][j] = s;
        }
}

__attribute__((noinline)) double vary_column(int rows, int n) {
    double s = 0.0;
    for (int i = 0; i < rows; ++i)
        for (int k = 0; k < n; ++k) s += a[i][k] * b[k][i + k];
    return s;
}

__attribute__((noinline)) double side_column(int rows, int n, int enter) {
    double s = 0.0;
    for (int i = 0; i < rows; ++i) {
        int k = 0;
        if (enter) goto body;
        while (k < n) {
        body:
            s += a[i][k] * b[k][i];
            ++k;
        }
    }
    return s;
}

__attribute__((noinline)) double pressure_column(int rows, long a0, long a1, long a2, long a3,
                                                 long a4, long a5, long a6, long a7) {
    double s = 0.0;
    for (int i = 0; i < rows; ++i) {
        for (int k = 0; k < K; ++k) s += a[i][k] * b[k][i];
        a0 += 2 * i; a1 += 3 * i; a2 += 5 * i; a3 += 7 * i;
        a4 += 11 * i; a5 += 13 * i; a6 += 17 * i; a7 += 19 * i;
    }
    return s + a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
}

/* Independent sum using only source value formulas, not the arrays. */
static int reference(int row, int col, int n) {
    int sum_k = n * (n - 1) / 2;
    int sum_k2 = n * (n - 1) * (2 * n - 1) / 6;
    return 3 * n * row * col + (6 * col - row) * sum_k - 2 * sum_k2;
}

int main(void) {
    for (int i = 0; i < R; ++i)
        for (int k = 0; k < K; ++k) a[i][k] = i + 2 * k;
    for (int k = 0; k < K; ++k)
        for (int j = 0; j < C; ++j) b[k][j] = 3 * j - k;
    product();
    for (int i = 0; i < R; ++i)
        for (int j = 0; j < C; ++j)
            if (result[i][j] != reference(i, j, K)) return 1;
    triangular();
    for (int i = 0; i < R; ++i)
        for (int j = 0; j < C; ++j)
            if (result[i][j] != reference(i, j, j)) return 2;
    int vary = 0, first = 0, full = 0;
    for (int i = 0; i < R; ++i) {
        vary += 12 * i * i + 48 * i + 56; /* four terms, j=i+k */
        first += reference(i, i, 4);
        full += reference(i, i, K);
    }
    if (vary_column(R, 4) != vary || vary_column(R, 0) != 0.0) return 3;
    if (side_column(R, 4, 0) != first || side_column(R, 4, 1) != first ||
        side_column(R, 0, 0) != 0.0) return 4;
    if (pressure_column(R, 1, 2, 3, 4, 5, 6, 7, 8) != full + 36 + 77 * 21) return 5;
    puts("ok=1");
    return 0;
}
