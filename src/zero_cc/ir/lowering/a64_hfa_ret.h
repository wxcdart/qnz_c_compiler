/* AAPCS64 HFA results (1..4 float, double or long double members) come back
 * in v0..v3. Lowering keeps its internal record form (x0/x1, or an object
 * behind the result pointer), so only the two ABI boundaries convert: the
 * instruction after a call and the function epilogue. */
#ifndef ZERO_CC_IR_LOWERING_A64_HFA_RET_H
#define ZERO_CC_IR_LOWERING_A64_HFA_RET_H

#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/ret_regs.h"
#include "zero_cc/ir/lowering/sysv_eightbyte.h"

static inline ZcA64VarHfa zc_a64_hfa_ret(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (c->tgt.isa != ISA_AARCH64 || !c->sem_ctx || !t ||
        (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->is_vla_struct ||
        zero_cc_type_is_vector(t)) return (ZcA64VarHfa){0};
    return zc_a64_hfa_classify(zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t),
                               ZC_A64_HFA_FIXED_ARGUMENT);
}

/* A 2-byte lane goes through a 4-byte frame word: the S-register moves must
 * not read or write past the object (Sprint 1473). */
static inline void zc_a64_half_lane(ZeroCCCompiler *c, uint32_t v, uint32_t addr, bool into_regs) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int word = zc_alloc_temp(c), bits = zc_alloc_temp(c);
    ir_emit_lea(c, word, BE(c)->fp_reg, -c->loc.stack_frame);
    if (into_regs) {
        ir_emit_load_16(c, bits, addr);
        ir_emit_store_32(c, bits, word);
        ir_emit_vloadss_raw(c, v, word);
    } else {
        ir_emit_vstoress_raw(c, word, v);
        ir_emit_load_16(c, bits, word);
        ir_emit_store_16(c, bits, addr);
    }
}

/* Move the lanes between v0.. and the object at `addr`. */
static inline void zc_a64_hfa_ret_lanes(ZeroCCCompiler *c, ZcA64VarHfa hfa,
                                        int addr, bool into_regs) {
    for (unsigned i = 0; i < hfa.lanes; i++) {
        uint32_t a = (uint32_t)zc_a32_hfa_lane_addr(c, addr, i, hfa.lane_bytes);
        uint32_t v = (uint32_t)(VREG_F0 + (int)i);
        if (hfa.lane_bytes == 16) {
            if (into_regs) ir_emit_vload(c, v, a); else ir_emit_vstore(c, a, v);
        } else if (hfa.lane_bytes == 8) {
            if (into_regs) ir_emit_vloadsd(c, v, a); else ir_emit_vstoresd(c, a, v);
        } else if (hfa.lane_bytes == 4) {
            if (into_regs) ir_emit_vloadss_raw(c, v, a); else ir_emit_vstoress_raw(c, a, v);
        } else {
            zc_a64_half_lane(c, v, a, into_regs);
        }
    }
}

static inline int32_t zc_a64_hfa_ret_slot(ZeroCCCompiler *c) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 64;
    return c->loc.stack_frame;
}

/* Caller, immediately after the call: put the result where the internal
 * record convention expects it. `sret_off` is 0 for register-sized records. */
static inline void zc_a64_hfa_ret_after_call(ZeroCCCompiler *c, const ZeroCCType *t,
                                             const TypeInfo *node_type, int32_t sret_off) {
    ZcA64VarHfa hfa = zc_a64_hfa_ret(c, t);
    /* A call through a member or table pointer can carry a return type with
     * its members dropped; the call expression's own type still has them. */
    if (!hfa.lanes && c->tgt.isa == ISA_AARCH64 && node_type &&
        (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION))
        hfa = zc_a64_hfa_classify(node_type, ZC_A64_HFA_FIXED_ARGUMENT);
    if (!hfa.lanes) return;
    int32_t off = sret_off ? sret_off : zc_a64_hfa_ret_slot(c);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    zc_a64_hfa_ret_lanes(c, hfa, addr, false);
    if (sret_off) return;
    ir_emit_load(c, VREG_0, BE(c)->fp_reg, -off);
    if (t->size > 8) ir_emit_load(c, VREG_2, BE(c)->fp_reg, -off + 8);
}

/* Callee entry: an HFA caller passes no result pointer, so a result too big
 * for x0/x1 is built in this frame. */
static inline void zc_a64_hfa_ret_entry(ZeroCCCompiler *c, const ZeroCCType *t,
                                        int32_t sret_slot) {
    int32_t off = zc_a64_hfa_ret_slot(c);
    (void)t;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    ir_emit_store(c, addr, BE(c)->fp_reg, -sret_slot);
}

/* Callee epilogue: every return path lands here. */
static inline void zc_a64_hfa_ret_exit(ZeroCCCompiler *c, const ZeroCCType *t,
                                       bool indirect, int32_t sret_slot) {
    ZcA64VarHfa hfa = zc_a64_hfa_ret(c, t);
    if (!hfa.lanes) return;
    int addr;
    if (indirect) {
        addr = zc_alloc_temp(c);
        ir_emit_load(c, addr, BE(c)->fp_reg, -sret_slot);
    } else {
        int32_t off = zc_a64_hfa_ret_slot(c);
        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -off);
        if (t->size > 8) ir_emit_store(c, VREG_2, BE(c)->fp_reg, -off + 8);
        addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    }
    zc_a64_hfa_ret_lanes(c, hfa, addr, true);
}

/* Caller: move an SSE-class one-word record from XMM0 to the integer form. A
 * call through a member or table pointer can carry a return type with its
 * members dropped, so the call expression's own type is checked too. */
static inline void zc_sse8_ret_after_call(ZeroCCCompiler *c, const ZeroCCType *t,
                                          const TypeInfo *node_type, bool ms_abi) {
    bool sse = zc_sysv_sse8(c, t, ms_abi);
    if (!sse && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi &&
        (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->size && t->size <= 8)
        sse = zc_typeinfo_unit_is_fp(node_type, 0);
    if (!sse) return;
    int32_t off = zc_a64_hfa_ret_slot(c);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)VREG_F0);
    ir_emit_load(c, VREG_0, BE(c)->fp_reg, -off);
}

/* Callee epilogue: copy the integer form of the result into XMM0. */
static inline void zc_sse8_ret_exit(ZeroCCCompiler *c, const ZeroCCType *t) {
    int32_t off = zc_a64_hfa_ret_slot(c);
    ir_emit_store(c, VREG_0, BE(c)->fp_reg, -off);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)addr);
    (void)t;
}

static inline void zc_record_ret_after_call(ZeroCCCompiler *c, const ZeroCCType *t,
                                            const TypeInfo *node_type, int32_t sret_off,
                                            bool ms_abi) {
    zc_a64_hfa_ret_after_call(c, t, node_type, sret_off);
    if (!sret_off) zc_sse8_ret_after_call(c, t, node_type, ms_abi);
}

static inline bool zc_sse8_arg(ZeroCCCompiler *c, const TypeInfo *t, size_t size, bool ms_abi) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi && size && size <= 8 &&
           zc_typeinfo_unit_is_fp(t, 0);
}

/* Caller: place an SSE-class one-word record in the FP argument stream. It is
 * held as a value in `word`, or at `addr` when it is address-form. */
static inline void zc_sse8_arg_spill(ZeroCCCompiler *c, int word, int addr,
                                     int *fp_arg_idx, int *fp_stream, int fp_regs_avail,
                                     int *stack_arg_count, int32_t *fp_spill_offsets,
                                     uint8_t *fp_spill_stack_pos) {
    if (addr != (int)TEMP_NONE) {
        word = zc_alloc_temp(c);
        ir_emit_deref(c, word, addr);
    }
    fp_spill_stack_pos[*fp_arg_idx] = (*fp_stream < fp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
    (*fp_stream)++;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    fp_spill_offsets[*fp_arg_idx] = c->loc.stack_frame;
    ir_emit_store(c, word, BE(c)->fp_reg, -fp_spill_offsets[*fp_arg_idx]);
    (*fp_arg_idx)++;
}

/* Sprint 1283/1343: nested functions pass and return binary128 values by the
 * target ABI on x86-64, AArch64 and RISC-V. */
static inline bool zc_nested_quad_abi(const ZeroCCCompiler *c, const ZeroCCFunction *callee) {
    return !(callee && callee->is_nested) || c->tgt.isa == ISA_X86_64 ||
           c->tgt.isa == ISA_AARCH64 || c->tgt.isa == ISA_RISCV64 ||
           c->tgt.isa == ISA_RISCV32;
}

#endif
