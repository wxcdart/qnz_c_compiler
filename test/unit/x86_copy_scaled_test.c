/* Sprint 650: exact MOVL encodings and paired fold/refusal controls. */
#include <stdio.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"

static ZeroCCCompiler fixture;
static uint8_t code[32];
enum { BASE = 16, INDEX, OFFSET, ADDR, VAL, CTR, BOUND, K, PRODUCT, RESULT, CMPIDX, LATCHIDX };
enum { FOLD, BAD_SCALE, EXTRA_USE, FLAG_USER, SPILL_BASE, SPILL_INDEX, SPILL_VALUE,
       RSP_INDEX, ALIAS_BASE, WRONG_COUNTER, OTHER_ISA, LOW_OPT,
       COUNT, NONZERO_INIT, WIDE_BOUND, STEP_TWO, THIRD_DEF, SPILL_COUNTER,
       SPILL_LATCH, EXTRA_COMPARE_USE, SIDE_ENTRY };

static int bytes(const char *name, int reg, int base, int ix, bool store, const uint8_t *want, size_t n) {
    fixture.out.text_section.data = code;
    fixture.out.text_section.capacity = sizeof code;
    fixture.out.text_section.length = 0;
    x86_emit_movl_indexed(&fixture, reg, base, ix, store);
    const int ok = fixture.out.text_section.length == n && !memcmp(code, want, n);
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    return ok;
}

static size_t emit(Opcode op, uint32_t d, uint32_t a, uint32_t b, int64_t imm, uint16_t label) {
    Instr x = {.op = op, .temp_dest = d, .temp_src1 = a, .temp_src2 = b,
               .imm64 = imm, .label_idx = label };
    const size_t i = ir_get_count(&fixture);
    ir_arena_emit(&fixture.ir.arena, x);
    return i;
}

static int fixture_init(int kind) {
    memset(&fixture, 0, sizeof fixture);
    fixture.tgt.isa = kind == OTHER_ISA ? ISA_AARCH64 : ISA_X86_64;
    fixture.opts.opt_level = kind == LOW_OPT ? OPT_LEVEL_O1 : OPT_LEVEL_O3;
    fixture.ir.next_label = 5;
    if (!ir_arena_init(&fixture.ir.arena, 40)) return 0;
    regalloc_init(&fixture.regalloc);
    RegAllocator *ra = &fixture.regalloc;
    const int phys[] = {8, 7, 0, 9, 7, 6, 12, 13, 11, 2, 0, 3};
    for (uint32_t t = BASE; t <= LATCHIDX; t++) {
        if (regalloc_add_interval(ra, t, 0, 25, REG_CLASS_GPR) < 0) {
            regalloc_destroy(ra);
            ir_arena_free(&fixture.ir.arena);
            return 0;
        }
        LiveInterval *iv = &ra->intervals[ra->temp_to_interval[t]];
        iv->assigned_reg = phys[t - BASE];
        iv->is_spilled = (t == BASE && kind == SPILL_BASE) || (t == INDEX && kind == SPILL_INDEX) ||
                         (t == RESULT && kind == SPILL_VALUE) || (t == CTR && kind == SPILL_COUNTER) ||
                         (t == LATCHIDX && kind == SPILL_LATCH);
        if (t == INDEX && kind == RSP_INDEX) iv->assigned_reg = X86_RSP;
        if (t == INDEX && kind == ALIAS_BASE) iv->assigned_reg = phys[0];
    }
    return 1;
}

static int check(const char *name, int kind) {
    const uint32_t no = TEMP_NONE;
    if (!fixture_init(kind)) return 0;
    bool dynamic = kind >= COUNT;
    if (kind == SIDE_ENTRY) emit(OP_JNE, no, K, no, 0, 4);
    emit(OP_MOV_IMM, CTR, no, no, kind == NONZERO_INIT ? 1 : 0, 0);
    if (!dynamic) emit(OP_MOV_IMM, BOUND, no, no, 12, 0);
    emit(OP_LABEL, no, no, no, 0, 1);
    size_t header_sext = SIZE_MAX;
    if (dynamic) {
        header_sext = emit(OP_SEXT32, CMPIDX, CTR, no, 0, 0);
        emit(OP_MOV, BOUND, no, no, -32, 0);
        if (kind != WIDE_BOUND) emit(OP_SEXT32, BOUND, BOUND, no, 0, 0);
    }
    size_t cmp = emit(OP_CMP, no, dynamic ? CMPIDX : CTR, BOUND, 0, 0);
    size_t branch = emit(OP_JCOND, no, dynamic ? CMPIDX : CTR, BOUND, 0, 3);
    ir_get(&fixture, branch)->cond = CC_GE;
    if (kind == SIDE_ENTRY) emit(OP_LABEL, no, no, no, 0, 4);
    if (kind == EXTRA_COMPARE_USE) emit(OP_MOV_REG, K, CMPIDX, no, 0, 0);
    emit(OP_MOV, BASE, no, no, -16, 0);
    emit(OP_SEXT32, INDEX, CTR, no, 0, 0);
    size_t sh1 = emit(OP_SHL, OFFSET, INDEX, no, kind == BAD_SCALE ? 3 : 2, 0);
    size_t a1 = emit(OP_ADD, ADDR, BASE, OFFSET, 0, 0);
    size_t ld = emit(OP_LOAD_32, VAL, ADDR, no, 0, 0);
    if (kind == EXTRA_USE) emit(OP_MOV_REG, K, ADDR, no, 0, 0);
    if (kind == FLAG_USER) emit(OP_COND_SET, K, no, no, 0, 0);
    emit(OP_SEXT32, VAL, VAL, no, 0, 0);
    emit(OP_MOV_IMM, K, no, no, 3, 0);
    ir_get(&fixture, emit(OP_MUL, PRODUCT, VAL, K, 0, 0))->width = 4;
    ir_get(&fixture, emit(OP_ADD, RESULT, PRODUCT, no, 1, 0))->width = 4;
    emit(OP_MOV, BASE, no, no, -24, 0);
    emit(OP_SEXT32, INDEX, kind == WRONG_COUNTER ? BOUND : CTR, no, 0, 0);
    size_t sh2 = emit(OP_SHL, OFFSET, INDEX, no, 2, 0);
    size_t a2 = emit(OP_ADD, ADDR, BASE, OFFSET, 0, 0);
    size_t st = emit(OP_STORE_32, no, RESULT, ADDR, 0, 0);
    if (kind == THIRD_DEF) emit(OP_MOV_IMM, CTR, no, no, 0, 0);
    emit(OP_LABEL, no, no, no, 0, 2);
    size_t step = emit(OP_ADD, dynamic ? LATCHIDX : CTR, CTR, no, kind == STEP_TWO ? 2 : 1, 0);
    size_t latch_sext = SIZE_MAX, copy = SIZE_MAX;
    if (dynamic) {
        latch_sext = emit(OP_SEXT32, LATCHIDX, LATCHIDX, no, 0, 0);
        copy = emit(OP_MOV_REG, CTR, LATCHIDX, no, 0, 0);
    }
    emit(OP_JMP, no, no, no, 0, 1);
    emit(OP_LABEL, no, no, no, 0, 3);
    emit(OP_RET, no, no, no, 0, 0);
    Instr saved[40];
    const size_t n = ir_get_count(&fixture) * sizeof(Instr);
    memcpy(saved, ir_get_buffer(&fixture), n);
    opt_finalize_x86_copy_load_store(&fixture);
    int ok = (kind == FOLD || (dynamic && kind != SIDE_ENTRY)) ? ir_get(&fixture, sh1)->op == OP_DEAD &&
            ir_get(&fixture, a1)->op == OP_DEAD && ir_get(&fixture, sh2)->op == OP_DEAD &&
            ir_get(&fixture, a2)->op == OP_DEAD && ir_get(&fixture, ld)->temp_src1 == BASE &&
            ir_get(&fixture, st)->temp_src2 == BASE && ir_get(&fixture, ld)->imm == 8 &&
            ir_get(&fixture, st)->imm == 8 : !memcmp(saved, ir_get_buffer(&fixture), n);
    if (dynamic) {
        const Instr *out = ir_get(&fixture, step);
        if (kind == COUNT) {
            ok &= ir_get(&fixture, header_sext)->op == OP_DEAD &&
                  ir_get(&fixture, cmp)->temp_src1 == CTR && ir_get(&fixture, branch)->temp_src1 == CTR &&
                  out->temp_dest == CTR && ir_get(&fixture, latch_sext)->op == OP_DEAD &&
                  ir_get(&fixture, copy)->op == OP_DEAD;
        } else {
            ok &= !memcmp(&saved[header_sext], ir_get(&fixture, header_sext), sizeof(Instr)) &&
                  !memcmp(&saved[cmp], ir_get(&fixture, cmp), sizeof(Instr)) &&
                  !memcmp(&saved[branch], ir_get(&fixture, branch), sizeof(Instr)) &&
                  !memcmp(&saved[step], out, sizeof(Instr)) &&
                  !memcmp(&saved[latch_sext], ir_get(&fixture, latch_sext), sizeof(Instr)) &&
                  !memcmp(&saved[copy], ir_get(&fixture, copy), sizeof(Instr));
        }
    }
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    regalloc_destroy(&fixture.regalloc);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

int main(void) {
    int ok = bytes("copy_loop load", 7, 8, 7, false, (const uint8_t[]){0x41,0x8b,0x3c,0xb8}, 4);
    ok &= bytes("copy_loop store", 2, 8, 3, true, (const uint8_t[]){0x41,0x89,0x14,0x98}, 4);
    ok &= bytes("high load and forced zero disp8", 11, 13, 12, false,
                (const uint8_t[]){0x47,0x8b,0x5c,0xa5,0x00}, 5);
    ok &= bytes("high store with RSP base", 15, 4, 12, true, (const uint8_t[]){0x46,0x89,0x3c,0xa4}, 4);
    ok &= check("pair folds", FOLD);
    ok &= check("wrong scale retains both original addresses", BAD_SCALE);
    ok &= check("multiple reaching uses", EXTRA_USE);
    ok &= check("flags consumer", FLAG_USER);
    ok &= check("spilled base", SPILL_BASE);
    ok &= check("spilled index", SPILL_INDEX);
    ok &= check("spilled store value", SPILL_VALUE);
    ok &= check("RSP as index", RSP_INDEX);
    ok &= check("base/index physical alias", ALIAS_BASE);
    ok &= check("different source/destination counters", WRONG_COUNTER);
    ok &= check("other ISA", OTHER_ISA);
    ok &= check("dynamic signed bound counter folds without changing scaled loads", COUNT);
    ok &= check("nonzero initialization preserves counter chain", NONZERO_INIT);
    ok &= check("unproven bound width preserves counter chain", WIDE_BOUND);
    ok &= check("step two preserves counter chain", STEP_TWO);
    ok &= check("third counter write prevents cleanup", THIRD_DEF);
    ok &= check("spilled counter prevents cleanup", SPILL_COUNTER);
    ok &= check("spilled latch value prevents cleanup", SPILL_LATCH);
    ok &= check("extra compare value use prevents cleanup", EXTRA_COMPARE_USE);
    ok &= check("side entry prevents cleanup", SIDE_ENTRY);
    ok &= check("below O2", LOW_OPT);
    return ok ? 0 : 1;
}
