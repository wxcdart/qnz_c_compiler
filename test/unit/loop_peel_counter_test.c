/* Sprint 643: a direct loop-carried counter still peels, but two uses
 * of a packed scratch ID do not establish counter identity. */
#include <stdio.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_loop_unswitch.h"

static ZeroCCCompiler fixture;

enum { COUNTER = 16, BOUND, TEST, ONE, OTHER };
enum { HEADER = 1, LATCH, EXIT };
enum { REG_IMM, REG_ADD, SLOT, OTHER_STEP, STEP_TWO, REUSE, PRE_JUMP };

static void add_ir(Opcode op, uint32_t d, uint32_t a, uint32_t b, int64_t imm, uint16_t label) {
    Instr x = { .op = op, .temp_dest = d, .temp_src1 = a, .temp_src2 = b,
                .imm = (int16_t)imm, .imm64 = imm, .label_idx = label };
    if (op == OP_CMP) x.flags_out = REG_FLAGS;
    if (op == OP_COND_SET) { x.flags_in = REG_FLAGS; x.cond = CC_LT; }
    ir_arena_emit(&fixture.ir.arena, x);
}

static int run_case(const char *name, int mode, int bound, int expect_peel) {
    memset(&fixture, 0, sizeof fixture);
    if (!ir_arena_init(&fixture.ir.arena, 32)) return 0;
    fixture.ir.next_temp_id = OTHER + 1;
    fixture.ir.next_label = EXIT + 1;
    const uint32_t none = TEMP_NONE;
    add_ir(OP_MOV_IMM, COUNTER, none, none, 0, 0);
    if (mode == SLOT) add_ir(OP_MOV_MEM, none, COUNTER, none, -8, 0);
    if (mode == PRE_JUMP) add_ir(OP_JMP, none, none, none, 0, HEADER);
    add_ir(OP_LABEL, none, none, none, 0, HEADER);
    if (mode == SLOT) add_ir(OP_MOV, COUNTER, none, none, -8, 0);
    add_ir(OP_MOV_IMM, BOUND, none, none, bound, 0);
    add_ir(OP_CMP, none, COUNTER, BOUND, 0, 0);
    add_ir(OP_COND_SET, TEST, none, none, 0, 0);
    add_ir(OP_JE, none, TEST, none, 0, EXIT);
    if (mode == REUSE) add_ir(OP_MOV_IMM, COUNTER, none, none, 0, 0);
    add_ir(OP_CMP, none, COUNTER, BOUND, 0, 0);
    add_ir(OP_COND_SET, TEST, none, none, 0, 0);
    add_ir(OP_JE, none, TEST, none, 0, LATCH);
    add_ir(OP_NOP, none, none, none, 0, 0);
    add_ir(OP_LABEL, none, none, none, 0, LATCH);
    if (mode == SLOT || mode == OTHER_STEP) add_ir(OP_MOV, OTHER, none, none, -8, 0);
    if (mode == REG_ADD || mode == SLOT || mode == OTHER_STEP) {
        add_ir(OP_MOV_IMM, ONE, none, none, 1, 0);
        add_ir(OP_ADD, COUNTER, mode == REG_ADD ? COUNTER : OTHER, ONE, 0, 0);
    } else {
        add_ir(OP_ADD_IMM, COUNTER, none, none, mode == STEP_TWO ? 2 : 1, 0);
    }
    if (mode == SLOT) add_ir(OP_MOV_MEM, none, COUNTER, none, -8, 0);
    add_ir(OP_JMP, none, none, none, 0, HEADER);
    add_ir(OP_LABEL, none, none, none, 0, EXIT);
    add_ir(OP_RET, none, none, none, 0, 0);
    size_t before = ir_get_count(&fixture);
    opt_loop_peel(&fixture);
    bool ok = expect_peel ? ir_get_count(&fixture) > before : ir_get_count(&fixture) == before;
    if (ok && expect_peel) {
        /* The guard still replays the exact bound and keeps the original
         * exit edge. The remainder gets an explicit counter = 1. */
        bool guard = false, advanced = false;
        for (size_t i = 1; i + 2 < ir_get_count(&fixture); i++) {
            const Instr *x = ir_get(&fixture, i);
            if (x->op == OP_CMP && x->temp_src1 >= OTHER + 1 && x->temp_src2 == BOUND &&
                ir_get(&fixture, i - 1)->op == OP_MOV_IMM && ir_get(&fixture, i - 1)->imm64 == bound &&
                ir_get(&fixture, i + 1)->op == OP_COND_SET &&
                ir_get(&fixture, i + 2)->op == OP_JE && ir_get(&fixture, i + 2)->label_idx == EXIT)
                guard = true;
            if (x->op == OP_MOV_IMM && x->temp_dest == COUNTER && x->imm64 == 1 &&
                ir_get(&fixture, i + 1)->op == OP_LABEL && ir_get(&fixture, i + 1)->label_idx == HEADER)
                advanced = true;
        }
        ok = guard && advanced;
    }
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

int main(void) {
    int ok = run_case("register ADD_IMM, zero trip guard", REG_IMM, 0, 1);
    ok &= run_case("register ADD, one trip guard", REG_ADD, 1, 1);
    ok &= run_case("register ADD, ordinary bound", REG_ADD, 9, 1);
    ok &= run_case("slot reload replaces tested scratch", SLOT, 9, 0);
    ok &= run_case("step reads a different value", OTHER_STEP, 9, 0);
    ok &= run_case("recycled ID overwritten in body", REUSE, 9, 0);
    ok &= run_case("step is not one", STEP_TWO, 9, 0);
    ok &= run_case("preheader jumps past peeled code", PRE_JUMP, 9, 0);
    return ok ? 0 : 1;
}
