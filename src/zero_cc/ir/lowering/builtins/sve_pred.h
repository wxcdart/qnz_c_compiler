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

/* Predicate logic (svand_b_z and friends): op 0 and, 1 orr, 2 eor, 3 bic,
 * 4 nand, 5 nor, 6 orn, 7 not, 8 sel; mode 0 zeroing, 1 merging (inactive = a),
 * 2 don't-care (zeroing). SVE path loads pg, a, b into P1, P2, P3, computes P4
 * and spills it; OP_SVE_PSTORE imm = 1 + op + (merge ? 16 : 0) does the logic
 * before the STR. Emulation path works on the 64-bit lane masks. */
static inline bool zc_sve_plog_lower(ZeroCCCompiler *c, ZeroCCASTArena *arena, int op, int mode,
                                     ASTRef pg_ref, ASTRef a_ref, ASTRef b_ref, int *out_temp) {
    int pg = lower_expr(c, arena, pg_ref), a = lower_expr(c, arena, a_ref), b = lower_expr(c, arena, b_ref);
    if (c->tgt.has_sve && c->tgt.isa == ISA_AARCH64) {
        int slot = zc_simd_alloc_res512(c, NULL);
        zc_sve_pred_begin(c, pg);
        zc_sve_pred_fill(c, a, 2);
        zc_sve_pred_fill(c, b, 3);
        ir_emit(c, (Instr){.op = OP_SVE_PSTORE, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot, .temp_src2 = TEMP_NONE,
                           .imm = (int16_t)(1 + op + (mode == 1 ? 16 : 0)), .cond = 4,
                           .flags_out = 0xFF, .flags_in = 0xFF});
        *out_temp = slot;
        return true;
    }
    int t = zc_alloc_temp(c), r = zc_alloc_temp(c);
    if (op == 8) { /* sel: (pg & a) | (~pg & b) */
        int npg = zc_alloc_temp(c), ta = zc_alloc_temp(c), tb = zc_alloc_temp(c);
        ir_emit_not(c, npg, pg);
        ir_emit_and(c, ta, pg, a);
        ir_emit_and(c, tb, npg, b);
        ir_emit_or(c, r, ta, tb);
        *out_temp = r;
        return true;
    }
    if (op == 0) ir_emit_and(c, t, a, b);
    else if (op == 1) ir_emit_or(c, t, a, b);
    else if (op == 2) ir_emit_xor(c, t, a, b);
    else if (op == 7) ir_emit_not(c, t, a);
    else {
        int nb = zc_alloc_temp(c);
        ir_emit_not(c, nb, b);
        if (op == 3) ir_emit_and(c, t, a, nb);          /* bic */
        else if (op == 6) ir_emit_or(c, t, a, nb);      /* orn */
        else if (op == 4) { ir_emit_and(c, t, a, b); ir_emit_not(c, t, t); }  /* nand */
        else { ir_emit_or(c, t, a, b); ir_emit_not(c, t, t); }                /* nor */
    }
    ir_emit_and(c, r, t, pg);
    if (mode == 1) {
        int npg = zc_alloc_temp(c), keep = zc_alloc_temp(c);
        ir_emit_not(c, npg, pg);
        ir_emit_and(c, keep, npg, a);
        ir_emit_or(c, r, r, keep);
    }
    *out_temp = r;
    return true;
}

#endif
