#ifndef ZERO_CC_RISCV_PAIR_BRANCH_H
#define ZERO_CC_RISCV_PAIR_BRANCH_H

/* Branch to the single target jump, or around it. High words decide first;
 * only equal highs need a low-word tie-break, always unsigned. */
typedef struct {
    int lhs, rhs, funct3;
    bool taken;
} RiscvPairBranch;

static inline int riscv_pair_branches(const ZeroCCCompiler *c, int cond, RiscvPairBranch out[3]) {
    int alo = c->lowering.cmp64_s1_lo, ahi = c->lowering.cmp64_s1_hi;
    int blo = c->lowering.cmp64_s2_lo, bhi = c->lowering.cmp64_s2_hi;
    if (cond == 4 || cond == 5) {
        const bool ne = cond == 5;
        out[0] = (RiscvPairBranch){ahi, bhi, 1, ne};
        out[1] = (RiscvPairBranch){alo, blo, ne ? 0 : 1, false};
        return 2;
    }
    const int high_lt = cond >= 6 ? 6 : 4; /* bltu or blt */
    if (cond >= 6) cond -= 6;
    if (cond == 2 || cond == 3) {
        int lo = alo, hi = ahi;
        alo = blo; ahi = bhi; blo = lo; bhi = hi;
    }
    out[0] = (RiscvPairBranch){ahi, bhi, high_lt, true};
    out[1] = (RiscvPairBranch){bhi, ahi, high_lt, false};
    out[2] = (cond == 1 || cond == 3)
           ? (RiscvPairBranch){blo, alo, 6, false} /* !(blo <u alo) */
           : (RiscvPairBranch){alo, blo, 7, false}; /* !(alo >=u blo) */
    return 3;
}

#endif
