/* _Float16 / __bf16 ABI helpers: where a half travels and how it is moved
 * through FP registers. Included by internal.h, after its emit headers. */
#ifndef ZERO_CC_IR_LOWERING_HALF_ABI_H
#define ZERO_CC_IR_LOWERING_HALF_ABI_H

/* The RISC-V psABI NaN-boxes a half in an FP register: GCC callees move it
 * with fmv.s, which turns an unboxed value into the canonical NaN. Setting
 * bits 31:16 here and loading with flw boxes all the upper bits. */
static inline void zc_rv_box_half(ZeroCCCompiler *c, int bits) {
    if (c->tgt.isa != ISA_RISCV64 && c->tgt.isa != ISA_RISCV32) return;
    int mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, (int64_t)0xffff0000u);
    ir_emit_or(c, bits, bits, mask);
}

/* AArch32 passes every half of a variadic call in core words. RISC-V does so
 * for an unnamed half or one past the FP registers. */
static inline bool zc_half_in_core_words(const ZeroCCCompiler *c, bool variadic_call,
                                         bool unnamed, bool fp_full) {
    if (c->tgt.isa == ISA_AARCH32) return variadic_call;
    return (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) && (unnamed || fp_full);
}

/* The FP spill-slot kind of a half: flw on RISC-V, to NaN-box it. */
static inline int zc_half_slot_kind(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32 ? ZC_FPSLOT_F32 << 24 : 0;
}

/* Return the half bits in `bits`, already stored at `addr`, in the FP return
 * register, NaN-boxed on RISC-V. */
static inline void zc_load_half_result(ZeroCCCompiler *c, int bits, int addr) {
    if (c->tgt.isa != ISA_RISCV64 && c->tgt.isa != ISA_RISCV32) {
        ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)addr);
        return;
    }
    zc_rv_box_half(c, bits);
    ir_emit_store_32(c, bits, addr);
    ir_emit_vloadss_raw(c, (uint32_t)VREG_F0, (uint32_t)addr);
}

/* A 2-byte FP lane goes through a 4-byte frame word: the 4-byte FP register
 * moves must not read or write past the object (Sprint 1473). */
static inline void zc_half_lane(ZeroCCCompiler *c, uint32_t v, uint32_t addr, bool into_regs) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int word = zc_alloc_temp(c), bits = zc_alloc_temp(c);
    ir_emit_lea(c, word, BE(c)->fp_reg, -c->loc.stack_frame);
    if (into_regs) {
        ir_emit_load_16(c, bits, addr);
        zc_rv_box_half(c, bits);
        ir_emit_store_32(c, bits, word);
        ir_emit_vloadss_raw(c, v, word);
    } else {
        ir_emit_vstoress_raw(c, word, v);
        ir_emit_load_16(c, bits, word);
        ir_emit_store_16(c, bits, addr);
    }
}

#endif
