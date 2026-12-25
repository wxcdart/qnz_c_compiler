#ifndef ZERO_CC_ISA_ILP32_VARARG_H
#define ZERO_CC_ISA_ILP32_VARARG_H

/* Spill the unnamed GP suffix immediately below the incoming SP. The
 * saved-argument words and caller stack then form one ascending stream. */
enum {
    ZC_VA32_WORD = 4,
    ZC_A32_VA_SAVE = 4 * ZC_VA32_WORD,
    ZC_RV32_VA_SAVE = 8 * ZC_VA32_WORD,
};

static inline int zc_va32_first(int caller_sp, int gp_regs, int named_gp, int named_stack) {
    return named_gp < gp_regs && !named_stack
        ? caller_sp - (gp_regs - named_gp) * ZC_VA32_WORD
        : caller_sp + named_stack * ZC_VA32_WORD;
}

#endif
