/* Sprint 647: exact GAS-verified SIB/REX bytes and post-allocation
 * fallback whenever folding would change flags, liveness or spills. */
#include <stdio.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_row_base.h"

static ZeroCCCompiler fixture;
static uint8_t text[64];

enum { BASE = 16, INDEX, DEST };
enum { FOLD, NO_MARK, SPILL_BASE, SPILL_INDEX, SPILL_FP, BAD_INDEX, TWO_USES, FLAG_USER, OTHER_ISA };

static int bytes_match(const char *name, int dest, int base, int index, int scale_bits,
                       const uint8_t *expected, size_t n) {
    fixture.out.text_section.data = text;
    fixture.out.text_section.capacity = sizeof text;
    fixture.out.text_section.length = 0;
    x86_emit_vloadsd_indexed(&fixture, dest, base, index, scale_bits);
    int ok = fixture.out.text_section.length == n && memcmp(text, expected, n) == 0;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    return ok;
}

static void emit(Opcode op, uint32_t d, uint32_t s1, uint32_t s2, int64_t imm, uint16_t label) {
    Instr x = { .op = op, .temp_dest = d, .temp_src1 = s1, .temp_src2 = s2,
                .imm64 = imm, .label_idx = label };
    ir_arena_emit(&fixture.ir.arena, x);
}

static int fallback_case(const char *name, int mode) {
    fixture.tgt.isa = mode == OTHER_ISA ? ISA_AARCH64 : ISA_X86_64;
    fixture.opts.opt_level = OPT_LEVEL_O3;
    fixture.ir.next_label = 3;
    if (!ir_arena_init(&fixture.ir.arena, 22)) return 0;
    regalloc_init(&fixture.regalloc);
    RegAllocator *ra = &fixture.regalloc;
    for (int i = BASE; i <= DEST; i++) {
        if (regalloc_add_interval(ra, i, 0, 8, i == DEST ? REG_CLASS_XMM : REG_CLASS_GPR) < 0) {
            regalloc_destroy(ra);
            ir_arena_free(&fixture.ir.arena);
            return 0;
        }
    }
    ra->intervals[ra->temp_to_interval[BASE]].assigned_reg = 13;
    ra->intervals[ra->temp_to_interval[INDEX]].assigned_reg = mode == BAD_INDEX ? X86_RSP : 12;
    ra->intervals[ra->temp_to_interval[DEST]].assigned_reg = 11;
    if (mode >= SPILL_BASE && mode <= SPILL_FP)
        ra->intervals[ra->temp_to_interval[BASE + mode - SPILL_BASE]].is_spilled = true;
    uint32_t no = TEMP_NONE;
    emit(OP_MOV_IMM, BASE, no, no, 0, 0);
    emit(OP_LABEL, no, no, no, 0, 1);
    emit(OP_MOV_IMM, INDEX, no, no, 8, 0);
    emit(OP_ADD, INDEX, INDEX, BASE, mode == NO_MARK ? 0 : X86_COLUMN_LOAD_ADD, 0);
    emit(OP_NOP, no, no, no, 0, 0);
    emit(OP_VLOADSD, DEST, INDEX, no, 0, 0);
    if (mode == TWO_USES) emit(OP_VLOADSD, DEST, INDEX, no, 0, 0);
    if (mode == FLAG_USER) emit(OP_JCOND, no, INDEX, BASE, 0, 2);
    emit(OP_JMP, no, no, no, 0, 1);
    emit(OP_LABEL, no, no, no, 0, 2);
    emit(OP_RET, no, no, no, 0, 0);
    const Instr saved_add = *ir_get(&fixture, 3), saved_load = *ir_get(&fixture, 5);
    opt_finalize_x86_column_loads(&fixture);
    const Instr *add = ir_get(&fixture, 3), *load = ir_get(&fixture, 5);
    int ok = mode == FOLD ? add->op == OP_DEAD && load->op == OP_VLOADSD &&
                            load->temp_src1 == BASE && load->temp_src2 == INDEX :
                            !memcmp(add, &saved_add, sizeof *add) && !memcmp(load, &saved_load, sizeof *load);
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    regalloc_destroy(ra);
    zero_cc_cfg_cache_free(&fixture.ir.cfg);
    ir_arena_free(&fixture.ir.arena);
    return ok;
}

int main(void) {
    int ok = bytes_match("matmul: high index", 2, 3, 14, 0,
                         (const uint8_t[]){0xf2,0x42,0x0f,0x10,0x14,0x33}, 6);
    ok &= bytes_match("r13 base, r12 index, high XMM", 11, 13, 12, 0,
                      (const uint8_t[]){0xf2,0x47,0x0f,0x10,0x5c,0x25,0x00}, 7);
    ok &= bytes_match("rbp base requires zero disp8", 0, 5, 6, 0,
                      (const uint8_t[]){0xf2,0x0f,0x10,0x44,0x35,0x00}, 6);
    ok &= bytes_match("rsp base with r12 index", 15, 4, 12, 0,
                      (const uint8_t[]){0xf2,0x46,0x0f,0x10,0x3c,0x24}, 6);
    ok &= bytes_match("r12 base without displacement", 5, 12, 1, 0,
                      (const uint8_t[]){0xf2,0x41,0x0f,0x10,0x2c,0x0c}, 6);
    ok &= bytes_match("scaled matmul A load", 0, 0, 9, 3,
                      (const uint8_t[]){0xf2,0x42,0x0f,0x10,0x04,0xc8}, 6);
    ok &= bytes_match("scaled r13/r12/high XMM with zero disp8", 11, 13, 12, 3,
                      (const uint8_t[]){0xf2,0x47,0x0f,0x10,0x5c,0xe5,0x00}, 7);
    ok &= bytes_match("scaled RSP base with REX.X r12", 15, 4, 12, 3,
                      (const uint8_t[]){0xf2,0x46,0x0f,0x10,0x3c,0xe4}, 6);
    ok &= fallback_case("marked allocated pair folds", FOLD);
    ok &= fallback_case("unmarked add is unchanged", NO_MARK);
    ok &= fallback_case("spilled base is unchanged", SPILL_BASE);
    ok &= fallback_case("spilled index is unchanged", SPILL_INDEX);
    ok &= fallback_case("spilled load result is unchanged", SPILL_FP);
    ok &= fallback_case("rsp index is unchanged", BAD_INDEX);
    ok &= fallback_case("two reaching address uses prevent folding", TWO_USES);
    ok &= fallback_case("flag reader prevents folding", FLAG_USER);
    ok &= fallback_case("other targets are unchanged", OTHER_ISA);
    return ok ? 0 : 1;
}
