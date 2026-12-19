#ifndef ZERO_CC_LATE_BRANCH_TESTS_H
#define ZERO_CC_LATE_BRANCH_TESTS_H

#include "zero_cc/ir/lowering/internal.h"

/* Post-allocation, a zero test of a directly loaded byte may feed JE/JNE
 * without materializing a boolean. The surviving branch tests the same
 * already allocated byte value. All intervening instructions are either
 * killed or already inert; the load and its effects stay in place. */
static bool x86_byte_zero_test(ZeroCCCompiler *c, size_t at, const Instr *cmp) {
    if (c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 || cmp->op != OP_CMP_ZERO ||
        !zc_temp_is_user(cmp->temp_src1)) return false;
    while (at > 0) {
        const Instr *prev = ir_get(c, --at);
        if (prev->op == OP_NOP || prev->op == OP_DEAD) continue;
        return prev->op == OP_LOAD_BYTE && prev->temp_dest == cmp->temp_src1;
    }
    return false;
}

/* Sprint 491/525: after allocation, fuse comparison and condition into a
 * direct branch, retaining the CMP for the machine emitter and its inputs
 * for the GNU text twin. Sprint 668 additionally avoids boolean materialization
 * when a loaded byte is tested for zero. Neither changes optimizer input. */
static void zc_finalize_branch_tests(ZeroCCCompiler *c) {
    if (c->opts.opt_level < OPT_LEVEL_O1) return;
    /* Unsigned 6-9 invert within their set (FP remaps excluded below). */
    static const uint8_t invert_cc[10] = {CC_GE, CC_GT, CC_LE, CC_LT, CC_NE, CC_EQ, CC_FLT_GE, CC_FLT_GT, CC_FLT_LE, CC_FLT_LT};
    size_t irn = ir_get_count(c);
    size_t fused = 0;
    const bool pair_target = c->tgt.isa == ISA_RISCV32 ||
                             (c->tgt.isa == ISA_AARCH32 && !c->tgt.is_thumb);
    /* Sprint 523: boolean-dies-at-branch is proven by reaching-use
     * counting; this is the same guard as late immediate folding. */
    for (size_t i = 0; i < irn; i++) {
        Instr *cmp = ir_get(c, i);
        bool byte_zero = cmp && x86_byte_zero_test(c, i, cmp);
        bool pair = pair_target && cmp && cmp->op == OP_CMP64;
        if (!cmp || (cmp->op != OP_CMP && !byte_zero && !pair)) continue;
        size_t j = i + 1;
        while (j < irn && (ir_get(c, j)->op == OP_NOP || ir_get(c, j)->op == OP_DEAD)) j++;
        if (j >= irn) break;
        Instr *cs = ir_get(c, j);
        if (cs->op != OP_COND_SET || cs->cond > 9 || (byte_zero && cs->cond != CC_EQ && cs->cond != CC_NE)) continue;
        RegClass fc1 = regalloc_get_class_for_temp(&c->regalloc, cmp->temp_src1);
        RegClass fc2 = regalloc_get_class_for_temp(&c->regalloc, cmp->temp_src2);
        if ((byte_zero && fc1 != REG_CLASS_GPR) || fc1 == REG_CLASS_XMM || fc1 == REG_CLASS_VEC ||
            fc2 == REG_CLASS_XMM || fc2 == REG_CLASS_VEC) continue;
        size_t k = j + 1;
        while (k < irn && (ir_get(c, k)->op == OP_NOP || ir_get(c, k)->op == OP_DEAD)) k++;
        if (k >= irn) break;
        Instr *br = ir_get(c, k);
        if ((br->op != OP_JE && br->op != OP_JNE) || br->temp_src1 != cs->temp_dest) continue;
        /* The boolean must die at the branch: the branch is the
         * only read that may observe this COND_SET. */
        uint32_t t = cs->temp_dest;
        if (!zc_temp_is_user(t)) continue;
        if (cfg_temp_reaching_use_count(c, j, t, NULL, NULL) != 1) continue;
        int was_jne = (br->op == OP_JNE);
        if (byte_zero) {
            br->op = (was_jne == (cs->cond == CC_NE)) ? OP_JNE : OP_JE;
            br->temp_src1 = cmp->temp_src1;
            cmp->op = cs->op = OP_DEAD;
            fused++;
            continue;
        }
        br->op = OP_JCOND;
        br->cond = was_jne ? cs->cond : invert_cc[cs->cond];
        br->temp_src1 = cmp->temp_src1;
        br->temp_src2 = cmp->temp_src2;
        br->imm64 = cmp->imm64; /* Sprint 492: keep a folded compare immediate */
        br->flags_in = REG_FLAGS;
        if (pair) br->width = 8;
        cs->op = OP_DEAD;
        fused++;
    }
    if (fused) {
        c->ir.cfg_version++;
        if (c->opts.dump_ir)
            fprintf(stderr, "branch-fuse: %zu compare/branch pairs fused\n", fused);
    }
}

#endif
