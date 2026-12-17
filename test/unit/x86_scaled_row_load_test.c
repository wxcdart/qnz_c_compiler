/* Sprint 649: post-allocation scaled row load, including fail-closed cases. */
#include <stdio.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_row_base.h"

static ZeroCCCompiler fixture;

enum { BASE = 16, CTR, TEST, EXT, OFFSET, ADDR, DEST, THREE };
enum { FOLD, REG_SCALE, UNPROVEN, WRONG_CTR, NO_MARK, SPILL_BASE, SPILL_CTR, SPILL_XMM,
       RSP_INDEX, ALIAS_BASE, TWO_USES, BAD_FLAGS, WRONG_SCALE, WRONG_TARGET, LOW_OPT };

static size_t emit(Opcode op, uint32_t d, uint32_t a, uint32_t b, int64_t imm, uint16_t label) {
    Instr x = { .op = op, .temp_dest = d, .temp_src1 = a, .temp_src2 = b,
                .imm64 = imm, .label_idx = label };
    size_t i = ir_get_count(&fixture);
    ir_arena_emit(&fixture.ir.arena, x);
    return i;
}

static int check(const char *name, int kind) {
    const uint32_t no = TEMP_NONE;
    memset(&fixture, 0, sizeof fixture);
    fixture.tgt.isa = kind == WRONG_TARGET ? ISA_AARCH64 : ISA_X86_64;
    fixture.opts.opt_level = kind == LOW_OPT ? OPT_LEVEL_O1 : OPT_LEVEL_O3;
    fixture.ir.next_label = 3;
    if (!ir_arena_init(&fixture.ir.arena, 32)) return 0;
    regalloc_init(&fixture.regalloc);
    RegAllocator *ra = &fixture.regalloc;
    const int phys[] = {13, 12, 0, 1, 2, 3, 11, 6};
    for (uint32_t t = BASE; t <= THREE; t++) {
        if (regalloc_add_interval(ra, t, 0, 16, t == DEST ? REG_CLASS_XMM : REG_CLASS_GPR) < 0) {
            regalloc_destroy(ra);
            ir_arena_free(&fixture.ir.arena);
            return 0;
        }
        LiveInterval *iv = &ra->intervals[ra->temp_to_interval[t]];
        iv->assigned_reg = phys[t - BASE];
        iv->is_spilled = (t == BASE && kind == SPILL_BASE) ||
                         (t == CTR && kind == SPILL_CTR) || (t == DEST && kind == SPILL_XMM);
        if (t == CTR && kind == RSP_INDEX) iv->assigned_reg = X86_RSP;
        if (t == CTR && kind == ALIAS_BASE) iv->assigned_reg = phys[0];
    }
    emit(OP_MOV_IMM, BASE, no, no, 0, 0);
    emit(OP_MOV_IMM, CTR, no, no, 0, 0);
    emit(OP_LABEL, no, no, no, 0, 1);
    emit(OP_SEXT32, TEST, kind == WRONG_CTR ? THREE : CTR, no,
         kind == UNPROVEN ? 0 : X86_COUNTER_CMP, 0);
    emit(OP_CMP, no, TEST, no, 160, 0);
    size_t branch = emit(OP_JCOND, no, TEST, no, 160, 2);
    ir_get(&fixture, branch)->cond = CC_GE;
    size_t sext = emit(OP_SEXT32, EXT, CTR, no, 0, 0);
    size_t three = SIZE_MAX;
    if (kind == REG_SCALE) three = emit(OP_MOV_IMM, THREE, no, no, 3, 0);
    size_t shift = emit(OP_SHL, OFFSET, EXT, kind == REG_SCALE ? THREE : no,
                        kind == REG_SCALE ? 0 : kind == WRONG_SCALE ? 2 : 3, 0);
    size_t add = emit(OP_ADD, ADDR, BASE, OFFSET, kind == NO_MARK ? 0 : X86_ROW_LOAD_ADD, 0);
    size_t load = emit(OP_VLOADSD, DEST, ADDR, no, 0, 0);
    if (kind == TWO_USES) emit(OP_VLOADSD, DEST, ADDR, no, 0, 0);
    if (kind == BAD_FLAGS) emit(OP_COND_SET, TEST, no, no, 0, 0);
    emit(OP_ADD, CTR, CTR, no, 1, 0);
    emit(OP_JMP, no, no, no, 0, 1);
    emit(OP_LABEL, no, no, no, 0, 2);
    emit(OP_RET, no, no, no, 0, 0);
    const size_t len = ir_get_count(&fixture);
    Instr before[32];
    memcpy(before, ir_get_buffer(&fixture), len * sizeof(Instr));
    opt_finalize_x86_scaled_row_loads(&fixture);
    const Instr *out = ir_get(&fixture, load);
    int ok = kind == FOLD || kind == REG_SCALE ?
        ir_get(&fixture, sext)->op == OP_DEAD && ir_get(&fixture, shift)->op == OP_DEAD &&
        ir_get(&fixture, add)->op == OP_DEAD && out->op == OP_VLOADSD &&
        out->temp_src1 == BASE && out->temp_src2 == CTR && out->imm64 == 3 &&
        (three == SIZE_MAX || ir_get(&fixture, three)->op == OP_DEAD) :
        memcmp(before, ir_get_buffer(&fixture), len * sizeof(Instr)) == 0;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    regalloc_destroy(ra);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

int main(void) {
    int ok = check("proven scaled load folds", FOLD);
    ok &= check("sole-use register scale folds", REG_SCALE);
    ok &= check("no counter proof", UNPROVEN);
    ok &= check("proof for a different counter", WRONG_CTR);
    ok &= check("unmarked address", NO_MARK);
    ok &= check("spilled base", SPILL_BASE);
    ok &= check("spilled counter", SPILL_CTR);
    ok &= check("spilled XMM result", SPILL_XMM);
    ok &= check("RSP index", RSP_INDEX);
    ok &= check("aliased base/index registers", ALIAS_BASE);
    ok &= check("multiple address uses", TWO_USES);
    ok &= check("flag reader", BAD_FLAGS);
    ok &= check("wrong scale", WRONG_SCALE);
    ok &= check("non-x86", WRONG_TARGET);
    ok &= check("below O2", LOW_OPT);
    return ok ? 0 : 1;
}
