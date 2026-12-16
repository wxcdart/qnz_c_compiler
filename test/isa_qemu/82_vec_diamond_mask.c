/* Fixed-width diamond masks need an exact all-ones arm, not zero. */
#include <stdint.h>

static __attribute__((noinline)) void and_mask(uint32_t *restrict out,
                                               const int32_t *restrict a,
                                               const int32_t *restrict b) {
    for (int i = 0; i < 4; ++i)
        out[i] = (a[i] & b[i]) != 0 ? (uint32_t)-1 : 0;
}

static __attribute__((noinline)) void eqz_mask(uint32_t *restrict out,
                                               const int32_t *restrict a) {
    for (int i = 0; i < 4; ++i)
        out[i] = a[i] == 0 ? (uint32_t)-1 : 0;
}

static __attribute__((noinline)) void load_negate(int32_t *restrict out,
                                                   const int32_t *restrict a) {
    for (int i = 0; i < 4; ++i)
        out[i] = a[i] < 0 ? -a[i] : a[i];
}

int main(void) {
    const int32_t a[4] = {1, 0, -3, 4}, b[4] = {1, 1, 1, 1};
    uint32_t out[4];
    and_mask(out, a, b);
    if (out[0] != UINT32_MAX || out[1] || out[2] != UINT32_MAX || out[3]) return 1;
    eqz_mask(out, a);
    if (out[0] || out[1] != UINT32_MAX || out[2] || out[3]) return 2;
    int32_t magnitudes[4];
    load_negate(magnitudes, a);
    if (magnitudes[0] != 1 || magnitudes[1] || magnitudes[2] != 3 || magnitudes[3] != 4) return 3;
    return 0;
}
