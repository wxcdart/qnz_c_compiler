/* SVE lowering helpers: vector slot loads and stores plus the predicate spill model. */
#ifndef ZERO_CC_AST_LOWERING_SVE_PRED_H
#define ZERO_CC_AST_LOWERING_SVE_PRED_H

#include "zero_cc/ir/ast_lowering_internal.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"

static inline void zc_sve_emit_load(ZeroCCCompiler *c, int vt, int addr, int esz) {
    ir_emit(c, (Instr){.op = OP_SVE_LD1, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .imm = esz,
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
    ir_emit(c, (Instr){.op = OP_SVE_PTRUE, .temp_dest = TEMP_NONE, .imm = 0, .imm64 = 31,
                       .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF});
}

static inline void zc_sve_pred_fill(ZeroCCCompiler *c, int slot, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_PLOAD, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot,
                       .cond = (uint8_t)pn, .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Consumer prologue: P0 all-true for slot transfers, P1 = the predicate in slot pg. */
static inline void zc_sve_pred_begin(ZeroCCCompiler *c, int pg) { zc_sve_all_true(c); zc_sve_pred_fill(c, pg, 1); }

static inline int zc_sve_pred_spill(ZeroCCCompiler *c, int pn) {
    int slot = zc_simd_alloc_res512(c, NULL);
    ir_emit(c, (Instr){.op = OP_SVE_PSTORE, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)slot,
                       .cond = (uint8_t)pn, .flags_out = 0xFF, .flags_in = 0xFF});
    return slot;
}

static inline void zc_sve_emit_load_p(ZeroCCCompiler *c, int vt, int addr, int esz, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_LD1, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .imm = esz, .cond = (uint8_t)pn,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

static inline void zc_sve_emit_store_p(ZeroCCCompiler *c, int addr, int vt, int esz, int pn) {
    ir_emit(c, (Instr){.op = OP_SVE_ST1, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .imm = esz, .cond = (uint8_t)pn,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

#endif
