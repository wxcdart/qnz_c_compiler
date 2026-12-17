/* Sprint 648: mark only proven in-range counted loops; after allocation,
 * rewrite the increment chain and fused compare to use the counter
 * directly. Every unproven shape keeps its original code. */
#include <stdio.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_row_base.h"

static ZeroCCCompiler fixture;

enum { T0 = 16, CTR, TCMP, TB, RCC, T1, TINC, T9 };
enum { M_FULL, M_BOUND0, M_BOUNDNEG, M_BOUNDBIG, M_STEP2, M_INIT1,
       M_EXTRADEF, M_CONDGT, M_EXITIN, M_INPLACE, M_OTHER_ISA, M_O1 };

static void emit(Opcode op, uint32_t d, uint32_t s1, uint32_t s2, int64_t imm, uint16_t label) {
    Instr x = { .op = op, .temp_dest = d, .temp_src1 = s1, .temp_src2 = s2,
                .imm64 = imm, .label_idx = label };
    ir_arena_emit(&fixture.ir.arena, x);
}

static int mark_case(const char *name, int mode, int expect_marks) {
    memset(&fixture, 0, sizeof fixture);
    fixture.tgt.isa = mode == M_OTHER_ISA ? ISA_AARCH64 : ISA_X86_64;
    fixture.opts.opt_level = mode == M_O1 ? OPT_LEVEL_O1 : OPT_LEVEL_O3;
    fixture.ir.next_label = 3;
    if (!ir_arena_init(&fixture.ir.arena, 24)) return 0;
    uint32_t no = TEMP_NONE;
    int64_t bound = mode == M_BOUND0 ? 0 : mode == M_BOUNDNEG ? -5 :
                    mode == M_BOUNDBIG ? (int64_t)INT32_MAX : 160;
    emit(OP_MOV_IMM, T0, no, no, mode == M_INIT1 ? 1 : 0, 0);
    emit(OP_MOV_REG, CTR, T0, no, 0, 0);
    emit(OP_LABEL, no, no, no, 0, 1);
    emit(OP_SEXT32, mode == M_INPLACE ? CTR : TCMP, CTR, no, 0, 0);
    emit(OP_MOV_IMM, TB, no, no, bound, 0);
    emit(OP_CMP, TCMP, TCMP, TB, 0, 0);
    emit(OP_COND_SET, RCC, no, no, 0, 0);
    ir_get(&fixture, 6)->cond = mode == M_CONDGT ? CC_GT : CC_LT;
    emit(OP_JE, no, RCC, no, 0, 2);
    if (mode == M_EXTRADEF) emit(OP_MOV_REG, CTR, T9, no, 0, 0);
    if (mode == M_EXITIN) emit(OP_LABEL, no, no, no, 0, 2); /* exit lands inside */
    emit(OP_MOV_IMM, T1, no, no, mode == M_STEP2 ? 2 : 1, 0);
    emit(OP_ADD, TINC, CTR, T1, 0, 0);
    emit(OP_SEXT32, TINC, TINC, no, 0, 0);
    emit(OP_MOV_REG, CTR, TINC, no, 0, 0);
    emit(OP_JMP, no, no, no, 0, 1);
    if (mode != M_EXITIN) emit(OP_LABEL, no, no, no, 0, 2);
    emit(OP_RET, no, no, no, 0, 0);
    opt_mark_x86_loop_counters(&fixture);
    int marks = ir_get(&fixture, 3)->imm64 == X86_COUNTER_CMP;
    marks += ir_get(&fixture, mode == M_EXTRADEF || mode == M_EXITIN ? 11 : 10)->imm64 == X86_COUNTER_INC;
    int ok = marks == expect_marks;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

static void add_interval(uint32_t t, RegClass klass, int reg, bool spilled) {
    RegAllocator *ra = &fixture.regalloc;
    regalloc_add_interval(ra, t, 0, 14, klass);
    ra->intervals[ra->temp_to_interval[t]].assigned_reg = reg;
    ra->intervals[ra->temp_to_interval[t]].is_spilled = spilled;
}

enum { F_FULL, F_SPILLED, F_UNFUSED, F_THIRDUSE, F_NOMARK };

static int fold_case(const char *name, int mode) {
    memset(&fixture, 0, sizeof fixture);
    fixture.tgt.isa = ISA_X86_64;
    fixture.opts.opt_level = OPT_LEVEL_O3;
    fixture.ir.next_label = 3;
    if (!ir_arena_init(&fixture.ir.arena, 24)) return 0;
    regalloc_init(&fixture.regalloc);
    uint32_t no = TEMP_NONE;
    emit(OP_MOV_IMM, T0, no, no, 0, 0);
    emit(OP_MOV_REG, CTR, T0, no, 0, 0);
    emit(OP_LABEL, no, no, no, 0, 1);
    emit(OP_SEXT32, TCMP, CTR, no, X86_COUNTER_CMP, 0);
    emit(OP_CMP, no, TCMP, no, 160, 0);              /* folded bound */
    emit(OP_JCOND, no, TCMP, no, 160, 2);           /* fused branch */
    ir_get(&fixture, 5)->cond = CC_GE;
    if (mode == F_UNFUSED) {                        /* boolean chain instead */
        ir_get(&fixture, 5)->op = OP_COND_SET; ir_get(&fixture, 5)->temp_dest = RCC;
        ir_get(&fixture, 5)->temp_src1 = no; ir_get(&fixture, 5)->cond = CC_LT;
        emit(OP_JE, no, RCC, no, 0, 2);
    }
    emit(OP_MOV_IMM, T1, no, no, 1, 0);
    emit(OP_ADD, TINC, CTR, no, 1, 0);              /* folded step */
    emit(OP_SEXT32, TINC, TINC, no, X86_COUNTER_INC, 0);
    emit(OP_MOV_REG, CTR, TINC, no, 0, 0);
    if (mode == F_THIRDUSE) emit(OP_ADD, T9, TINC, T1, 0, 0);
    emit(OP_JMP, no, no, no, 0, 1);
    emit(OP_LABEL, no, no, no, 0, 2);
    emit(OP_RET, no, no, no, 0, 0);
    if (mode == F_NOMARK) { ir_get(&fixture, 3)->imm64 = 0; ir_get(&fixture, 8)->imm64 = 0; }
    add_interval(T0, REG_CLASS_GPR, 10, false);
    add_interval(CTR, REG_CLASS_GPR, 13, mode == F_SPILLED);
    add_interval(TCMP, REG_CLASS_GPR, 11, false);
    add_interval(TINC, REG_CLASS_GPR, 12, false);
    add_interval(T1, REG_CLASS_GPR, 14, false);
    add_interval(RCC, REG_CLASS_GPR, 15, false);
    opt_finalize_x86_loop_counters(&fixture);
    const Instr *cs = ir_get(&fixture, 3), *cmp = ir_get(&fixture, 4), *jc = ir_get(&fixture, 5);
    int base = mode == F_UNFUSED ? 1 : 0;
    const Instr *ad = ir_get(&fixture, 7 + base), *sx = ir_get(&fixture, 8 + base),
                *mv = ir_get(&fixture, 9 + base);
    int inc_folded = ad->temp_dest == CTR && sx->op == OP_DEAD && mv->op == OP_DEAD;
    int cmp_folded = cs->op == OP_DEAD && cmp->temp_src1 == CTR && jc->temp_src1 == CTR;
    int ok;
    switch (mode) {
        case F_FULL: ok = inc_folded && cmp_folded; break;
        case F_SPILLED: ok = !inc_folded && !cmp_folded; break;
        case F_UNFUSED: ok = inc_folded && !cmp_folded; break;
        case F_THIRDUSE: ok = !inc_folded; break;
        case F_NOMARK: ok = !inc_folded && !cmp_folded; break;
        default: ok = 0;
    }
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    regalloc_destroy(&fixture.regalloc);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

int main(void) {
    int ok = mark_case("full counted loop is marked", M_FULL, 2);
    ok &= mark_case("zero bound is not marked", M_BOUND0, 0);
    ok &= mark_case("negative bound is not marked", M_BOUNDNEG, 0);
    ok &= mark_case("INT32_MAX bound is not marked", M_BOUNDBIG, 0);
    ok &= mark_case("step two is not marked", M_STEP2, 0);
    ok &= mark_case("nonzero init is not marked", M_INIT1, 0);
    ok &= mark_case("extra counter def is not marked", M_EXTRADEF, 0);
    ok &= mark_case("greater-than exit is not marked", M_CONDGT, 0);
    ok &= mark_case("inward exit is not marked", M_EXITIN, 0);
    ok &= mark_case("in-place compare sext is not marked", M_INPLACE, 0);
    ok &= mark_case("other targets are not marked", M_OTHER_ISA, 0);
    ok &= mark_case("O1 is not marked", M_O1, 0);
    ok &= fold_case("marked loop folds increment and compare", F_FULL);
    ok &= fold_case("spilled counter stays unchanged", F_SPILLED);
    ok &= fold_case("unfused compare stays, increment folds", F_UNFUSED);
    ok &= fold_case("third increment use prevents folding", F_THIRDUSE);
    ok &= fold_case("unmarked sexts stay unchanged", F_NOMARK);
    return ok ? 0 : 1;
}
