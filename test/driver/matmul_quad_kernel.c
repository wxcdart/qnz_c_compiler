/* Sprint 681: this translation unit is compiled by ZeroCC. */
#include <stdint.h>
#include <string.h>

#ifndef MATMUL_COLS
#define MATMUL_COLS 7
#endif
#define ROWS 2
#define DEPTH 5

static double a[ROWS][DEPTH], b[DEPTH][MATMUL_COLS], out[ROWS][MATMUL_COLS];

void quad_set(const uint64_t *av, const uint64_t *bv, uint64_t sentinel) {
    memcpy(a, av, sizeof a);
    memcpy(b, bv, sizeof b);
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < MATMUL_COLS; ++j)
        memcpy(&out[i][j], &sentinel, sizeof sentinel);
}

void quad_get(uint64_t *result) { memcpy(result, out, sizeof out); }

__attribute__((noinline)) void quad_mm(void) {
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < MATMUL_COLS; ++j) {
        double s = 0;
        for (int k = 0; k < DEPTH; ++k) s += a[i][k] * b[k][j];
        out[i][j] = s;
    }
}
