#ifndef ZERO_CC_ADJACENT_SPILL_H
#define ZERO_CC_ADJACENT_SPILL_H

#include "zero_cc/ir/lowering/internal.h"

/* A producer records only the generic allocator spill emitted as its final
 * machine instruction. The record expires at the next IR instruction (even a
 * label or otherwise empty instruction). No origin is inferred from offsets. */
typedef struct ZcAdjacentSpill {
    int temp, slot, reg, base;
    int32_t offset;
    bool valid;
} ZcAdjacentSpill;

static inline bool zc_adjacent_spill_op(Opcode op) {
    switch (op) {
    case OP_MOV_IMM: case OP_MOV_REG:
    case OP_ADD: case OP_SUB: case OP_MUL:
    case OP_AND: case OP_OR: case OP_XOR:
    case OP_SHL: case OP_SHR: case OP_SAR:
        return true;
    default:
        return false;
    }
}

static inline bool zc_adjacent_spill_enabled(const ZeroCCCompiler *c) {
    return c->opts.opt_level >= OPT_LEVEL_O2 && !c->jit.mode && !c->dwarf.enabled &&
        !c->is_win64_abi && !c->lowering.has_setjmp && !c->lowering.has_capture_mirror &&
        !c->lowering.sp_snap_off && !c->opts.stack_protector && !c->opts.profile_generate &&
        !c->opts.profile_use && !c->opts.sanitize_overflow && !c->opts.sanitize_address &&
        !c->opts.sanitize_null && !c->opts.sanitize_ptr_overflow &&
        !c->opts.sanitize_vla_bound && !c->opts.sanitize_bool;
}

/* Both emitters can encode these naturally aligned slots directly. Never
 * retain a scratch value across address materialization for oversized slots. */
static inline bool zc_adjacent_spill_direct(ZeroCCISA isa, int32_t offset) {
    if (offset % 8) return false;
    if (isa == ISA_X86_64) return true;
    if (isa == ISA_AARCH64) return offset >= -256 && offset <= 4088;
    if (isa == ISA_RISCV64) return offset >= -2048 && offset <= 2040;
    return false;
}

static inline ZcAdjacentSpill zc_adjacent_spill_written(ZeroCCCompiler *c, const Instr *in,
                                                        int slot, int base, int32_t offset) {
    if (!zc_adjacent_spill_op(in->op) || !zc_adjacent_spill_enabled(c) ||
        !zc_adjacent_spill_direct(c->tgt.isa, offset) ||
        regalloc_get_class_for_temp(&c->regalloc, in->temp_dest) != REG_CLASS_GPR)
        return (ZcAdjacentSpill){0};
    return (ZcAdjacentSpill){in->temp_dest, slot, BE(c)->scratch_reg1, base, offset, true};
}

static inline bool zc_adjacent_spill_reusable(ZeroCCCompiler *c, ZcAdjacentSpill previous,
                                               const Instr *in, RegClass rc, int slot, int base,
                                               int32_t offset, int second_slot) {
    return previous.valid && (zc_adjacent_spill_op(in->op) || in->op == OP_CMP) &&
        rc == REG_CLASS_GPR && second_slot < 0 && previous.temp == in->temp_src1 &&
        previous.slot == slot && previous.reg == BE(c)->scratch_reg1 &&
        previous.base == base && previous.offset == offset;
}

/* Only generic full-width GPR spill paths call these wrappers. The store is
 * still emitted, with the original frame and scratch registers. */
static inline ZcAdjacentSpill zc_adjacent_spill_store(ZeroCCCompiler *c, const Instr *in,
                                                      int slot, int32_t frame_offset, FILE *out) {
    int base = zero_cc_frame_base_reg(c);
    int32_t offset = zero_cc_frame_disp(c, frame_offset);
    if (out) BE(c)->core.emit_store_asm(c, BE(c)->scratch_reg1, base, offset, out);
    else BE(c)->core.emit_store(c, BE(c)->scratch_reg1, base, offset);
    return zc_adjacent_spill_written(c, in, slot, base, offset);
}

static inline void zc_adjacent_spill_load(ZeroCCCompiler *c, ZcAdjacentSpill previous,
                                           const Instr *in, RegClass rc, int slot, int second_slot,
                                           int32_t frame_offset, FILE *out) {
    int base = zero_cc_frame_base_reg(c);
    int32_t offset = zero_cc_frame_disp(c, frame_offset);
    if (zc_adjacent_spill_reusable(c, previous, in, rc, slot, base, offset, second_slot)) return;
    if (out) BE(c)->core.emit_load_asm(c, BE(c)->scratch_reg1, base, offset, out);
    else BE(c)->core.emit_load(c, BE(c)->scratch_reg1, base, offset);
}

#endif
