/* Sprint 642: exercise static double row addressing in native and cross
 * builds. Results use small integers exactly representable as doubles. */
#include <stdio.h>

#define ROWS 9
#define COLS 17
static double row_a[ROWS][COLS];
static double row_b[COLS][ROWS];
static double row_c[ROWS][ROWS];

__attribute__((noinline)) void fixed_rows(void) {
    for (int i = 0; i < ROWS; ++i)
        for (int j = 0; j < ROWS; ++j) {
            double s = 0.0;
            for (int k = 0; k < COLS; ++k) s += row_a[i][k] * row_b[k][j];
            row_c[i][j] = s;
        }
}

static double triangle[ROWS];

/* The hoist can fire: i==0 skips the inner loads, later rows execute. */
__attribute__((noinline)) void triangular_rows(void) {
    for (int i = 0; i < ROWS; ++i) {
        double s = 0.0;
        for (int k = 0; k < i; ++k) s += row_a[i][k];
        triangle[i] = s;
    }
}

__attribute__((noinline)) double zero_trip(int rows, int n) {
    double s = 7.0;
    for (int i = 0; i < rows; ++i)
        for (int k = 0; k < n; ++k) s += row_a[i][k];
    return s;
}

__attribute__((noinline)) double side_entry(int rows, int enter) {
    double s = 0.0;
    for (int i = 0; i < rows; ++i) {
        int k = 0;
        if (enter) goto body;
        while (k < COLS) {
        body:
            s += row_a[i][k];
            ++k;
        }
    }
    return s;
}

__attribute__((noinline)) double varying_row(int cols, int n) {
    double s = 0.0;
    for (int i = 0; i < cols; ++i)
        for (int k = 0; k < n; ++k) s += row_a[k][i];
    return s;
}

__attribute__((noinline)) double pressure_rows(int rows, long a, long b, long c, long d,
                                               long e, long f, long g, long h) {
    double s = 0.0;
    for (int i = 0; i < rows; ++i) {
        for (int k = 0; k < COLS; ++k) s += row_a[i][k];
        a += i * 2; b += i * 3; c += i * 5; d += i * 7;
        e += i * 11; f += i * 13; g += i * 17; h += i * 19;
    }
    return s + a + b + c + d + e + f + g + h;
}

int main(void) {
    for (int i = 0; i < ROWS; ++i)
        for (int k = 0; k < COLS; ++k) {
            row_a[i][k] = i + 2 * k;
            row_b[k][i] = 3 * i - k;
        }
    fixed_rows();
    for (int i = 0; i < ROWS; ++i)
        for (int j = 0; j < ROWS; ++j) {
            /* sum(k)=136 and sum(k*k)=1496 for 0 <= k < 17. */
            int expected = 51 * i * j + 136 * (6 * j - i) - 2992;
            if (row_c[i][j] != expected) return 1;
        }
    triangular_rows();
    for (int i = 0; i < ROWS; ++i)
        if (triangle[i] != 2 * i * i - i) return 6;
    if (zero_trip(ROWS, 0) != 7.0 || zero_trip(ROWS, -1) != 7.0 || zero_trip(ROWS, 3) != 169.0) return 2;
    if (side_entry(ROWS, 0) != 3060.0 || side_entry(ROWS, 1) != 3060.0) return 3;
    if (varying_row(COLS, ROWS) != 3060.0 || varying_row(COLS, 0) != 0.0) return 4;
    if (pressure_rows(ROWS, 1, 2, 3, 4, 5, 6, 7, 8) != 5868.0) return 5;
    puts("ok=1");
    return 0;
}
