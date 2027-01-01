/* Struct return-register loading and AArch32 HFA return lanes
 * (split from stmt.c/internal.h for SIZ001, Sprint 830). Included
 * by lowering/internal.h after abi_classify.h. */
#ifndef ZERO_CC_IR_LOWERING_RET_REGS_H
#define ZERO_CC_IR_LOWERING_RET_REGS_H

#include "zero_cc/isa/riscv/riscv32_softfp.h"
#include "zero_cc/ir/lowering/sysv_eightbyte.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/abi32.h"

/* Scalar ILP32 integer results use a low/high core-register pair. */
static inline int zc_scalar_i64_result_reg(unsigned word) {
    return word ? VREG_2 : VREG_0;
}

/* Sprint 1024: ILP32 return consumers ask abi32_ret for placement
 * instead of re-deriving it per ISA. */
static inline Abi32Ret zc_abi32_ret(const ZeroCCCompiler *c, bool variadic,
                                    Abi32RetClass cls, uint32_t size,
                                    uint32_t elem, uint32_t leaves) {
    Abi32RetIn in = { c->tgt.isa == ISA_AARCH32 ? ABI32_ISA_AARCH32
                                                : ABI32_ISA_RISCV32,
                      variadic, cls, size, elem, leaves };
    return abi32_ret(in);
}

/* An ILP32 scalar integer doubleword returns low/high in VREG_0/VREG_2
 * (AArch32 r0/r1 or RV32 a0/a1). The type and target select the pair. */
static inline bool zc_ilp32_i64_ret_pair(const ZeroCCCompiler *c, const ZeroCCType *type) {
    if (!zc_target_is_32bit(c) || (type->tag != TYPE_INT64 && type->tag != TYPE_UINT64)) return false;
    Abi32Ret r = zc_abi32_ret(c, false, ABI32_RCLS_INT64, 0, 0, 0);
    return r.kind == ABI32_RET_CORE && r.nwords == 2;
}

/* Sprint 830: AArch32 HFA return lanes. Load s0-s3/d0-d3 from the
 * object at addr (callee), store them to a fresh frame object and
 * return its address temp (caller), or spill a single word to a slot
 * and return the slot address. */
static inline int zc_a32_hfa_lane_addr(ZeroCCCompiler *c, int addr, unsigned i, unsigned elem) {
    if (!i) return addr;
    int off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off, (int)(i * elem));
    int a = zc_alloc_temp(c);
    ir_emit_add(c, a, addr, off);
    return a;
}
static inline void zc_a32_hfa_load_lanes(ZeroCCCompiler *c, unsigned elem, unsigned leaves, int addr) {
    for (unsigned i = 0; i < leaves; i++) {
        int a = zc_a32_hfa_lane_addr(c, addr, i, elem);
        if (elem == 8) ir_emit_vloadsd(c, (uint32_t)(VREG_F0 + (int)i), (uint32_t)a);
        else ir_emit_vloadss_raw_lane(c, (uint32_t)(VREG_F0 + (int)(i / 2)), (uint32_t)a, (int)(i & 1));
    }
}
static inline int zc_a32_hfa_store_lanes(ZeroCCCompiler *c, const ZeroCCType *t, unsigned elem, unsigned leaves) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + (int32_t)((t->size + 7) & ~(size_t)7);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    for (unsigned i = 0; i < leaves; i++) {
        int a = zc_a32_hfa_lane_addr(c, addr, i, elem);
        if (elem == 8) ir_emit_vstoresd(c, (uint32_t)a, (uint32_t)(VREG_F0 + (int)i));
        else ir_emit_vstoress_raw_lane(c, (uint32_t)a, (uint32_t)(VREG_F0 + (int)(i / 2)), (int)(i & 1));
    }
    return addr;
}
static inline int zc_a64_read_vec8(ZeroCCCompiler *c) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_vstoresd(c, (uint32_t)addr, VREG_F0);
    c->expr.is_float = 0;
    return addr;
}

/* Build {real, 0} at the declared floating-complex element width.
 * Return marshalling then applies the same ABI as a complex operand. */
static inline int zc_cx_scalar_return_object(ZeroCCCompiler *c, int model, unsigned esz) {
    /* Promoted-param leaf functions reset stack_frame to 0; the slot
     * must not overlap the callee-save reserve at the frame top. */
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (esz == 16 ? 32 : 16);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    if (esz == 16) {
        /* Sprint 974: zero the whole object, then stamp the real part
         * at element width (quad on AArch64, double payload on RV64). */
        int z = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z, 0);
        for (int w = 0; w < 4; w++) {
            int a = addr;
            if (w) {
                int o = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o, w * 8);
                a = zc_alloc_temp(c);
                ir_emit_add(c, a, addr, o);
            }
            ir_emit_store_64(c, z, a);
        }
        zc_cx_store_fp_part(c, addr, model, 16, 0);
        return addr;
    }
    if (esz == 4) {
        ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)model);
    } else {
        ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)model);
    }
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int o = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o, (int)esz);
    int a2 = zc_alloc_temp(c);
    ir_emit_add(c, a2, addr, o);
    ir_emit_store_32(c, z, a2);
    if (esz == 8) { /* two words also work on the 32-bit targets */
        int o4 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o4, 4);
        int a3 = zc_alloc_temp(c);
        ir_emit_add(c, a3, a2, o4);
        ir_emit_store_32(c, z, a3);
    }
    return addr;
}
static inline int zc_spill_word_addr(ZeroCCCompiler *c, int word) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    ir_emit_store(c, word, BE(c)->fp_reg, -c->loc.stack_frame);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    return addr;
}

/* Sprint 440: load a <=16B struct from `addr` into the return registers.
 * Mixed-class structs (x86-64 SSE/INTEGER) use the FP register for the FP
 * eightbyte. Integer halves go through temps and the pinned registers are
 * written last: loading VREG_0 first let the allocator hand that register to
 * the high-half offset temp, which clobbered the low half on AArch64 and
 * riscv64. */
static inline void zc_emit_ret_regs_from(ZeroCCCompiler *c, const ZeroCCType *t, int addr) {
    size_t size = t->size;
    /* Sprint 830: AArch32 HFA return loads s0-s3 / d0-d3 from the object. */
    {
        bool cur_variadic = c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
            c->syms.functions[c->lowering.current_func_idx].is_variadic;
        ZcHfaLayout hfa = zc_a32_base_pcs(c, cur_variadic) ? (ZcHfaLayout){0} : zc_hfa_a32_result(c, t);
        if (hfa.lanes) {
            if (t->align < hfa.lane_bytes) { /* Sprint 1494: VLDR needs word alignment */
                c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + (int32_t)((size + 7) & ~(size_t)7);
                int copy = zc_alloc_temp(c);
                ir_emit_lea(c, copy, BE(c)->fp_reg, -c->loc.stack_frame);
                for (unsigned w = 0; w < size / 4; w++) {
                    int word = zc_alloc_temp(c);
                    ir_emit_load_32(c, word, zc_a32_hfa_lane_addr(c, addr, w, 4));
                    ir_emit_store_32(c, word, zc_a32_hfa_lane_addr(c, copy, w, 4));
                }
                addr = copy;
            }
            zc_a32_hfa_load_lanes(c, hfa.lane_bytes, hfa.lanes, addr);
            return;
        }
    }
    ZcSysvUnits units = zc_sysv_record_units(c, t);
    if (units.sse && zc_abi_vector_class(c, t)) {
        ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)addr);
        return;
    }
    if (units.sse) {
        bool u0fp = units.fp[0], u1fp = units.fp[1];
        if (u0fp) ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)addr);
        else ir_emit_deref(c, VREG_0, addr);
        if (size > 8) {
            int off = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off, 8);
            int a2 = zc_alloc_temp(c);
            ir_emit_add(c, a2, addr, off);
            if (u1fp) ir_emit_vloadsd(c, (uint32_t)(u0fp ? VREG_F1 : VREG_F0), (uint32_t)a2);
            else ir_emit_deref(c, VREG_0, a2); /* SSEup return: integral unit in RAX */
        }
        return;
    }
    if (zc_target_is_32bit(c)) {
        /* ILP32: a 5-8B struct returns in (a0,a1)/(r0,r1), one word each;
         * deref moves one word, so load the second word at +4. */
        int l0 = zc_alloc_temp(c);
        ir_emit_deref(c, l0, addr);
        int l1 = -1;
        if (size > 4) {
            int o4 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o4, 4);
            int p4 = zc_alloc_temp(c);
            ir_emit_add(c, p4, addr, o4);
            l1 = zc_alloc_temp(c);
            ir_emit_deref(c, l1, p4);
        }
        ir_emit_mov_reg(c, VREG_0, l0);
        if (l1 >= 0) ir_emit_mov_reg(c, VREG_2, l1);
        return;
    }
    int w0 = zc_alloc_temp(c);
    ir_emit_deref(c, w0, addr);
    int w1 = -1;
    if (size > 8) {
        int off = zc_alloc_temp(c);
        ir_emit_mov_imm(c, off, 8);
        int a2 = zc_alloc_temp(c);
        ir_emit_add(c, a2, addr, off);
        w1 = zc_alloc_temp(c);
        ir_emit_deref(c, w1, a2);
    }
    ir_emit_mov_reg(c, VREG_0, w0);
    if (w1 >= 0) ir_emit_mov_reg(c, VREG_2, w1);
}

static inline bool zc_a32_hfa_materialize(ZeroCCCompiler *c, const ZeroCCType *t, int *out_temp) {
    ZcHfaLayout hfa = zc_hfa_a32_result(c, t);
    if (!hfa.lanes) return false;
    c->expr.is_float = 0;
    *out_temp = zc_a32_hfa_store_lanes(c, t, hfa.lane_bytes, hfa.lanes);
    return true;
}

/* Sprint 1022: ILP32 8-byte vector result materialization. AAPCS-VFP
 * fixed prototypes return it in d0; a variadic AArch32 callee and
 * RISC-V32 return two core words. The generic path stored one
 * 64-bit unit from VREG_0, dropping the second word. */
static inline void zc_ilp32_vec8_ret_store(ZeroCCCompiler *c, bool ret_variadic,
                                           int32_t res_off, size_t call_ir_idx) {
    Abi32Ret r = zc_abi32_ret(c, ret_variadic, ABI32_RCLS_VECTOR, 8, 0, 0);
    if (r.kind == ABI32_RET_FP) {
        int va = zc_alloc_temp(c);
        ir_emit_lea(c, va, BE(c)->fp_reg, -res_off);
        ir_emit_vstoresd(c, (uint32_t)va, (uint32_t)VREG_F0);
        return;
    }
    if (call_ir_idx < ir_get_count(c)) {
        Instr *li = (Instr*)&ir_get_buffer(c)[call_ir_idx];
        li->call_ret_size = 8;
    }
    int t0 = zc_alloc_temp(c);
    ir_emit_mov_reg(c, t0, VREG_0);
    ir_emit_store(c, t0, BE(c)->fp_reg, -res_off);
    int t1 = zc_alloc_temp(c);
    ir_emit_mov_reg(c, t1, VREG_2);
    ir_emit_store(c, t1, BE(c)->fp_reg, -res_off + 4);
}

static inline bool zc_rv32_f32_record_result(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return c->tgt.isa == ISA_RISCV32 && !zc_rv32_softfp(c) && zc_rv32_f32_record_type(t);
}

/* Keep the compiler's internal one-word struct representation.
 * Transfer the external fa0 payload without a floating conversion. */
static inline int zc_rv32_read_f32_record(ZeroCCCompiler *c) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int addr = zc_alloc_temp(c), word = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_vstoress_raw(c, (uint32_t)addr, (uint32_t)VREG_F0);
    ir_emit_load_32(c, word, addr);
    return word;
}

/* Sprint 1022: RISC-V32 two-FP-leaf struct lanes are separate fa
 * registers (fa0/fa1), unlike AArch32 S lanes packed in d registers. */
static inline bool zc_rv32_fp_pair(const ZeroCCCompiler *c, const ZeroCCType *t,
                                   unsigned *elem_out) {
    if (!c || c->tgt.isa != ISA_RISCV32 || zc_rv32_softfp(c) || !zc_rv32_fp_pair_type(t, elem_out)) return false;
    Abi32Ret r = zc_abi32_ret(c, false, ABI32_RCLS_HFA, (uint32_t)t->size,
                              elem_out ? *elem_out : 0, 2);
    return r.kind == ABI32_RET_FP && r.fp_lanes == 2 && !r.packed;
}
static inline void zc_rv32_fp_pair_load_lanes(ZeroCCCompiler *c, unsigned elem, int addr) {
    int a2 = zc_a32_hfa_lane_addr(c, addr, 1, elem);
    if (elem == 8) {
        ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)addr);
        ir_emit_vloadsd(c, (uint32_t)VREG_F1, (uint32_t)a2);
    } else {
        ir_emit_vloadss_raw(c, (uint32_t)VREG_F0, (uint32_t)addr);
        ir_emit_vloadss_raw(c, (uint32_t)VREG_F1, (uint32_t)a2);
    }
}
static inline bool zc_rv32_fp_pair_materialize(ZeroCCCompiler *c, const ZeroCCType *t,
                                               int *out_temp) {
    unsigned elem = 0;
    if (!zc_rv32_fp_pair(c, t, &elem)) return false;
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + (int32_t)((t->size + 7) & ~(size_t)7);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    int a2 = zc_a32_hfa_lane_addr(c, addr, 1, elem);
    if (elem == 8) {
        ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)VREG_F0);
        ir_emit_vstoresd(c, (uint32_t)a2, (uint32_t)VREG_F1);
    } else {
        ir_emit_vstoress_raw(c, (uint32_t)addr, (uint32_t)VREG_F0);
        ir_emit_vstoress_raw(c, (uint32_t)a2, (uint32_t)VREG_F1);
    }
    c->expr.is_float = 0;
    *out_temp = addr;
    return true;
}

#endif
