#ifndef ZERO_CC_ISA_RISCV_RISCV64_VARARG_H
#define ZERO_CC_ISA_RISCV_RISCV64_VARARG_H

/* s0 anchors the saved s0/ra pair, then the variadic register save
 * area ends exactly at the caller's entry SP. a0 is at the bottom. */
enum {
    ZC_RV64_VA_WORD = 8,
    ZC_RV64_VA_GP_COUNT = 8,
    ZC_RV64_VA_GP_BYTES = ZC_RV64_VA_WORD * ZC_RV64_VA_GP_COUNT,
    ZC_RV64_VA_GP_BASE = 16,
    ZC_RV64_VA_ENTRY = ZC_RV64_VA_GP_BASE + ZC_RV64_VA_GP_BYTES,
};

static inline int zc_rv64_va_first(int gp, int stack) {
    return gp < ZC_RV64_VA_GP_COUNT
        ? ZC_RV64_VA_GP_BASE + gp * ZC_RV64_VA_WORD
        : ZC_RV64_VA_ENTRY + stack * ZC_RV64_VA_WORD;
}

#endif
