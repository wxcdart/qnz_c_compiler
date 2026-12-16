/* The W-operand up-counting predicate wraps, but cannot restart. */
#include <arm_sve.h>
#include <stdint.h>

#define MASK(name, T, intrinsic) \
static __attribute__((noinline)) unsigned name(T a, T b) { \
    int32_t out[16] = {0}; \
    svst1_s32(intrinsic(a, b), out, svdup_n_s32(1)); \
    unsigned mask = 0; \
    for (int i = 0; i < 16; i++) mask |= (unsigned)out[i] << i; \
    return mask; \
}

MASK(lt_s32, int32_t, svwhilelt_b32_s32)
MASK(le_s32, int32_t, svwhilele_b32_s32)
MASK(lt_u32, uint32_t, svwhilelt_b32_u32)
MASK(le_u32, uint32_t, svwhilele_b32_u32)
MASK(le_s64, int64_t, svwhilele_b32_s64)

int main(void) {
    unsigned all = (1u << svcntw()) - 1u;
    volatile int32_t smax = INT32_MAX;
    volatile uint32_t umax = UINT32_MAX;
    if (le_s32(smax, smax) != all || le_s32(smax - 1, smax) != all) return 1;
    if (le_u32(umax, umax) != all || le_u32(umax - 1, umax) != all) return 2;
    /* These predicates must stay false after the first failing lane,
     * including when the increment would wrap to a value below the bound. */
    if (lt_s32(smax - 1, smax) != 1 || lt_s32(smax, INT32_MIN + 2) != 0) return 3;
    if (lt_u32(umax - 1, umax) != 1 || lt_u32(umax, 2) != 0) return 4;
    if (lt_s32(-2, 1) != 7 || le_s32(-2, 1) != 15 || le_u32(1, 2) != 3) return 5;
    if (le_s64(INT64_MAX, INT64_MAX) != all) return 6;
    return 0;
}
