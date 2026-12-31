/* _Complex _Float16 at ABI boundaries, as GCC places it (Sprint 1496):
 * x86-64 SysV packs both halves into one XMM eightbyte, AArch64 uses h0/h1,
 * RISC-V uses two NaN-boxed FP registers for a named argument and one packed
 * word otherwise. AArch32 and Win64 keep the integer convention. The object
 * in memory is two 2-byte halves. */
#ifndef ZERO_CC_IR_LOWERING_CX_HALF_ABI_H
#define ZERO_CC_IR_LOWERING_CX_HALF_ABI_H

#include "zero_cc/ir/lowering/a64_hfa_ret.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"

static inline bool zc_cx_half_riscv(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32;
}

/* The argument object built from the double-model parts. */
static inline int zc_cx_half_object(ZeroCCCompiler *c, int r_val, int i_val, int half_kind) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int obj = zc_alloc_temp(c);
    ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
    zc_cx_store_fp_part(c, obj, r_val, 2, half_kind);
    zc_cx_store_fp_part(c, zc_a32_hfa_lane_addr(c, obj, 1, 2), i_val, 2, half_kind);
    return obj;
}

/* Caller: place the object at `obj` (two half parts). An AArch64 nested
 * function takes it as one word, as its trampoline rebuilds it. */
static inline void zc_cx_half_call_obj(ZeroCCCompiler *c, int obj, bool unnamed,
        int *fp_idx, int *fp_stream, int fp_cap, int32_t *fp_off, uint8_t *fp_pos,
        int gp_cap, int *gp_stream, int *int_idx, int32_t *int_off, uint8_t *int_pos,
        int *stack_count) {
    if (c->tgt.isa == ISA_X86_64) {
        int word = zc_alloc_temp(c);
        ir_emit_load_32(c, word, obj);
        zc_sse8_arg_spill(c, word, (int)TEMP_NONE, fp_idx, fp_stream, fp_cap, stack_count,
                          fp_off, fp_pos);
    } else if (zc_cx_half_riscv(c) && !unnamed && fp_cap - *fp_stream >= 2) {
        for (int half = 0; half < 2; half++) {
            int bits = zc_alloc_temp(c);
            ir_emit_load_16(c, bits, zc_a32_hfa_lane_addr(c, obj, (unsigned)half, 2));
            zc_rv_box_half(c, bits);
            c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
            ir_emit_store(c, bits, BE(c)->fp_reg, -c->loc.stack_frame);
            fp_off[*fp_idx] = c->loc.stack_frame | (ZC_FPSLOT_F32 << 24);
            fp_pos[(*fp_idx)++] = 255;
            (*fp_stream)++;
        }
    } else {
        int word = zc_alloc_temp(c);
        ir_emit_load_32(c, word, obj);
        lower_call_cx_word_slot(c, word, gp_cap, gp_stream, int_idx, int_off, int_pos,
                                stack_count);
    }
}

/* Callee entry: save a named parameter that arrived in FP registers, or on the
 * x86-64 FP stack stream. Returns false when it follows the integer path. */
static inline bool zc_cx_half_param(ZeroCCCompiler *c, int32_t off, int *fp_idx,
        int *stack_idx, int *count, int32_t *src, int32_t *dst, uint8_t *mode) {
    int cap = BE(c)->conv->fp_arg_reg_count;
    if (c->tgt.isa == ISA_X86_64) {
        if (*fp_idx < cap) {
            ir_emit_param_save_fp(c, *fp_idx, off, 1);
        } else if (*count < 64) {
            src[*count] = zc_target_caller_arg_offset(c) + 8 * (*stack_idx)++;
            dst[*count] = off;
            mode[(*count)++] = ZC_FPSTACK_WORD;
        }
        (*fp_idx)++;
        return true;
    }
    if (!zc_cx_half_riscv(c) || cap - *fp_idx < 2) return false;
    ir_emit_param_save_fp(c, (*fp_idx)++, off, 5);
    ir_emit_param_save_fp(c, (*fp_idx)++, off - 2, 5);
    return true;
}

/* Move the result between the object at `addr` and the return registers. */
static inline void zc_cx_half_ret_regs(ZeroCCCompiler *c, int addr, bool into_regs) {
    if (c->tgt.isa == ISA_X86_64) {
        if (into_regs) ir_emit_vloadss_raw(c, (uint32_t)VREG_F0, (uint32_t)addr);
        else ir_emit_vstoress_raw(c, (uint32_t)addr, (uint32_t)VREG_F0);
        return;
    }
    for (int half = 0; half < 2; half++)
        zc_half_lane(c, (uint32_t)(half ? VREG_F1 : VREG_F0),
                     (uint32_t)zc_a32_hfa_lane_addr(c, addr, (unsigned)half, 2), into_regs);
}

#endif
