/* AAPCS64 HFA results (1..4 float, double or long double members) come back
 * in v0..v3. Lowering keeps its internal record form (x0/x1, or an object
 * behind the result pointer), so only the two ABI boundaries convert: the
 * instruction after a call and the function epilogue. */
#ifndef ZERO_CC_IR_LOWERING_A64_HFA_RET_H
#define ZERO_CC_IR_LOWERING_A64_HFA_RET_H

#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/ret_regs.h"

static inline ZcA64VarHfa zc_a64_hfa_ret(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (c->tgt.isa != ISA_AARCH64 || !c->sem_ctx || !t ||
        (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->is_vla_struct ||
        zero_cc_type_is_vector(t)) return (ZcA64VarHfa){0};
    return zc_a64_hfa_classify(zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t),
                               ZC_A64_HFA_FIXED_ARGUMENT);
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
        } else {
            if (into_regs) ir_emit_vloadss_raw(c, v, a); else ir_emit_vstoress_raw(c, a, v);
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

#endif
