/* Sprint 673: this TU must be compiled by ZeroCC, not the oracle compiler. */
#include <stdint.h>
#include <string.h>

static double a[2][3], b[3][3], c[2][3];

void matmul_env_set(const uint64_t *av, const uint64_t *bv, uint64_t sentinel) {
    memcpy(a, av, sizeof a);
    memcpy(b, bv, sizeof b);
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 3; ++j)
        memcpy(&c[i][j], &sentinel, sizeof sentinel);
}

void matmul_env_get(uint64_t *out) {
    memcpy(out, c, sizeof c);
}

__attribute__((noinline)) void matmul_env_step(void) {
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 3; ++j) {
        double s = 0;
        for (int k = 0; k < 3; ++k) s += a[i][k] * b[k][j];
        c[i][j] = s;
    }
}
