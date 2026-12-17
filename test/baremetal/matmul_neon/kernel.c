/* Natural double alignment under SCTLR_EL1.A, including odd row strides. */
#ifndef MATMUL_COLS
#define MATMUL_COLS 7
#endif
#if MATMUL_COLS == 4
#define ONES {1, 1, 1, 1}
#define EXTRA(i) 0
#elif MATMUL_COLS == 5
#define ONES {1, 1, 1, 1, 1}
#define EXTRA(i) (out[i][4] != 3)
#elif MATMUL_COLS == 6
#define ONES {1, 1, 1, 1, 1, 1}
#define EXTRA(i) (out[i][4] != 3 || out[i][5] != 3)
#else
#define ONES {1, 1, 1, 1, 1, 1, 1}
#define EXTRA(i) (out[i][4] != 3 || out[i][5] != 3 || out[i][6] != 3)
#endif
static double a[2][3] = {{1, 1, 1}, {1, 1, 1}};
static double b[3][MATMUL_COLS] = {ONES, ONES, ONES};
static double out[2][MATMUL_COLS];

__attribute__((noinline)) void mm(void) {
    for (int i = 0; i < 2; ++i) for (int j = 0; j < MATMUL_COLS; ++j) {
        double sum = 0;
        for (int k = 0; k < 3; ++k) sum += a[i][k] * b[k][j];
        out[i][j] = sum;
    }
}

#define BAD(i) (out[i][0] != 3 || out[i][1] != 3 || out[i][2] != 3 || out[i][3] != 3 || EXTRA(i))
int run(void) { mm(); return BAD(0) || BAD(1); }
