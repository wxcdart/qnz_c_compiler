/* SVE lowering helpers: vector slot loads and stores plus the predicate spill model. */
#ifndef ZERO_CC_AST_LOWERING_SVE_PRED_H
#define ZERO_CC_AST_LOWERING_SVE_PRED_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"

static inline void zc_sve_emit_load(ZeroCCCompiler *c, int vt, int addr, int esz) {
    ir_emit(c, (Instr){.op = OP_SVE_LD1, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = TEMP_NONE, .imm = esz,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

static inline void zc_sve_emit_store(ZeroCCCompiler *c, int addr, int vt, int esz) {
    ir_emit(c, (Instr){.op = OP_SVE_ST1, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .imm = esz,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Predicate spill model (SVE path only). An svbool_t is the address of a 64-byte frame
 * slot. A definition builds the predicate in P1 or P2 and stores it with STR; a consumer
 * loads it into P1 with LDR. P0 stays all-true for the internal vector slot transfers. */
static inline void zc_sve_all_true(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_SVE_PTRUE, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm = 0, .imm64 = 31,
                       .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF});
}

static inline void zc_sve_pred_fill(ZeroCCCompiler *c, int slot, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_PLOAD, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot, .temp_src2 = TEMP_NONE,
                       .cond = (uint8_t)pn, .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Consumer prologue: P0 all-true for slot transfers, P1 = the predicate in slot pg. */
static inline void zc_sve_pred_begin(ZeroCCCompiler *c, int pg) { zc_sve_all_true(c); zc_sve_pred_fill(c, pg, 1); }

static inline int zc_sve_pred_spill(ZeroCCCompiler *c, int pn) {
    int slot = zc_simd_alloc_res512(c, NULL);
    ir_emit(c, (Instr){.op = OP_SVE_PSTORE, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot, .temp_src2 = TEMP_NONE,
                       .cond = (uint8_t)pn, .flags_out = 0xFF, .flags_in = 0xFF});
    return slot;
}

static inline void zc_sve_emit_load_p(ZeroCCCompiler *c, int vt, int addr, int esz, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_LD1, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = TEMP_NONE, .imm = esz, .cond = (uint8_t)pn,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

static inline void zc_sve_emit_store_p(ZeroCCCompiler *c, int addr, int vt, int esz, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_ST1, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .imm = esz, .cond = (uint8_t)pn,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Predicate logic (svand_b_z, svorr_b_z, sveor_b_z, svnot_b_z): result = pg & (a OP b).
 * op 0 = and, 1 = orr, 2 = eor. SVE path loads pg, a, b into P1, P2, P3, computes P4 and
 * spills it; OP_SVE_PSTORE with imm = op + 1 does the logic op before the STR. Emulation
 * path works on the 64-bit lane masks. */
static inline bool zc_sve_plog_lower(ZeroCCCompiler *c, ZeroCCASTArena *arena, int op,
                                     ASTRef pg_ref, ASTRef a_ref, ASTRef b_ref, int *out_temp) {
    int pg = lower_expr(c, arena, pg_ref), a = lower_expr(c, arena, a_ref), b = lower_expr(c, arena, b_ref);
    if (c->tgt.has_sve && c->tgt.isa == ISA_AARCH64) {
        int slot = zc_simd_alloc_res512(c, NULL);
        zc_sve_pred_begin(c, pg);
        zc_sve_pred_fill(c, a, 2);
        zc_sve_pred_fill(c, b, 3);
        ir_emit(c, (Instr){.op = OP_SVE_PSTORE, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot, .temp_src2 = TEMP_NONE,
                           .imm = op + 1, .cond = 4, .flags_out = 0xFF, .flags_in = 0xFF});
        *out_temp = slot;
        return true;
    }
    int t = zc_alloc_temp(c), r = zc_alloc_temp(c);
    if (op == 0) ir_emit_and(c, t, a, b); else if (op == 1) ir_emit_or(c, t, a, b); else ir_emit_xor(c, t, a, b);
    ir_emit_and(c, r, t, pg);
    *out_temp = r;
    return true;
}

#endif
