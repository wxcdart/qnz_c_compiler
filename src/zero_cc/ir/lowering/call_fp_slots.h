/* Floating-point argument slots shared by ABI lowering. */
#ifndef ZERO_CC_CALL_FP_SLOTS_H
#define ZERO_CC_CALL_FP_SLOTS_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi32.h"

/* The SysV eightbyte vector class is SSE except for the single-double
 * vector, which is passed in memory. Call only on an 8-byte vector. */
static inline bool zc_sysv_vec8_in_memory(const TypeInfo *vec) {
    return vec->details.array.base && vec->details.array.base->kind == TYPE_KIND_DOUBLE;
}

/* Narrow the internal double model for a float slot. AArch32 also
 * records the width of each register slot for VFP lane back-filling. */
static inline void zc_call_spill_fp(ZeroCCCompiler *c, int temp, bool f32, bool vararg,
                                    int *fp_idx, int *fp_stream, int fp_cap, int *stack_count,
                                    int32_t *offsets, uint8_t *positions) {
    int i = (*fp_idx)++;
    positions[i] = (*fp_stream)++ < fp_cap ? 255 : (uint8_t)((*stack_count)++);
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    offsets[i] = c->loc.stack_frame;
    if (f32) {
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -offsets[i]);
        ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)temp);
    } else {
        ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -offsets[i]);
    }
    if ((c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32 || c->tgt.isa == ISA_RISCV64) && *fp_stream <= fp_cap && !vararg)
        /* RISC-V uses the width tag to reload float args with flw (NaN-boxed). */
        offsets[i] |= (f32 ? ZC_FPSLOT_F32 : ZC_FPSLOT_F64) << 24;
}

/* Move the low XMM eightbyte without interpreting the lane bits. */
static inline void zc_call_spill_vec8(ZeroCCCompiler *c, int addr, int *fp_idx,
                                      int *fp_stream, int fp_cap, int *stack_count,
                                      int32_t *offsets, uint8_t *positions) {
    int bits = zc_alloc_temp(c);
    ir_emit_vloadsd(c, (uint32_t)bits, (uint32_t)addr);
    zc_call_spill_fp(c, bits, false, true, fp_idx, fp_stream, fp_cap, stack_count, offsets, positions);
}

/* Named LP64D float/double arguments fall back to the integer convention
 * when fa0-fa7 are full. Each one occupies a single XLEN slot. */
static inline bool zc_rv64_named_fp(const ZeroCCType *t) {
    return (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) &&
           !t->is_long_double && !t->is_float128 && !t->is_decimal && !zero_cc_type_is_complex(t);
}

static inline void zc_rv64_call_spill_fp(ZeroCCCompiler *c, int temp, bool f32, int gp_cap,
                                        int *gp_stream, int *stack_count, int *int_idx,
                                        int32_t *offsets, uint8_t *positions) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    if (f32) {
        /* The upper bits are unspecified; initialize them before the XLEN reload. */
        int zero = zc_alloc_temp(c), addr = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zero, 0);
        ir_emit_store(c, zero, BE(c)->fp_reg, -slot);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
        ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)temp);
    } else {
        ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -slot);
    }
    int i = (*int_idx)++;
    positions[i] = *gp_stream < gp_cap ? 255 : (uint8_t)((*stack_count)++);
    offsets[i] = slot;
    (*gp_stream)++;
}

/* Plain f32/f64 use the core-word stream in AArch32 variadic signatures.
 * Half, wider, complex and decimal types stay separate. */
static inline bool zc_a32_base_fp_scalar(const ZeroCCType *t) {
    return (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) &&
           !t->is_half && !t->is_bf16 && !t->is_complex && !t->is_long_double &&
           !t->is_float128 && !t->is_decimal;
}

/* Named ordinary _Complex double uses the base PCS before ellipsis. */
static inline bool zc_a32_base_complex_double(const ZeroCCType *t) {
    return t && zero_cc_type_is_complex(t) && t->size == 16 &&
           t->base && t->base->tag == TYPE_DOUBLE && t->base->size == 8 &&
           zc_a32_base_fp_scalar(t->base);
}

/* Pass a named float's single word through the integer argument stream
 * once the FP window is full (RV32 ilp32d: the remaining a-registers, then
 * the stack - the float analog of the Sprint 575 double overflow). The
 * callee mirrors this stream to recover the raw 4-byte pattern. */
static inline void zc_ilp32_call_spill_float(ZeroCCCompiler *c, int temp, int gp_cap,
                                             int *gp_stream, int *stack_count, int *int_idx,
                                             int32_t *offsets, uint8_t *positions) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
    ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)temp);  /* narrow + fsw: raw single bits */
    int i = (*int_idx)++;
    if (c->tgt.isa == ISA_RISCV32) {
        Abi32Rv32Word word = abi32_rv32_take_named_word(gp_stream, stack_count, gp_cap);
        positions[i] = word.gpr >= 0 ? 255 : (uint8_t)word.stack;
    } else {
        bool in_gp = *gp_stream < gp_cap;
        positions[i] = in_gp ? 255 : (uint8_t)((*stack_count)++);
        if (in_gp) (*gp_stream)++;
    }
    offsets[i] = slot;
}

/* Pass both XLEN words through the existing integer argument stream.
 * AArch32 stacks both. RV32 first uses any remaining a-registers, so a
 * named double can split between a7 and the first stack word. */
static inline void zc_ilp32_call_spill_double(ZeroCCCompiler *c, int temp, int gp_cap,
                                              int *gp_stream, int *stack_count, int *int_idx,
                                              int32_t *offsets, uint8_t *positions,
                                              const ZeroCCType *named_param) {
    bool rv32 = c->tgt.isa == ISA_RISCV32;
    bool shared = rv32 && gp_cap == ABI32_RV32_CORE_REGS && named_param &&
                  named_param->tag == TYPE_DOUBLE && !named_param->is_decimal && !named_param->is_complex;
    Abi32Rv32Pair pair = {0};
    if (shared) {
        pair = abi32_rv32_take_named_scalar_pair(gp_stream, stack_count);
    } else if ((!rv32 || *gp_stream >= gp_cap) && (*stack_count & 1)) {
        (*stack_count)++;
    }
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -slot);
    for (int w = 0; w < 2; w++) {
        int i = (*int_idx)++;
        if (shared) {
            positions[i] = w < pair.gpr_words ? 255 : (uint8_t)(pair.stack + w - pair.gpr_words);
        } else if (rv32 && *gp_stream < gp_cap) {
            positions[i] = 255;
            (*gp_stream)++;
        } else {
            positions[i] = (uint8_t)((*stack_count)++);
        }
        offsets[i] = slot - 4 * w;
    }
}

/* Use the same AAPCS-VFP lane allocation as the emitters (Sprint 585:
 * the full s0..s15 window, then the caller stack once no lane or aligned
 * pair is free - vfp[k] is 64+s, d, or -1 for a stack argument). A
 * signature with exactly eight leading double slots can use the ILP32
 * overflow path even when a later non-plain parameter breaks the plain
 * sequence. Nested functions use the same placement (Sprint 744). */
#define ZC_A32_VFP_MAX ZERO_CC_MAX_PARAMS
static inline void zc_a32_param_vfp(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                   int vfp[ZC_A32_VFP_MAX],
                                   bool *use_vfp, bool *double_window) {
    if (c->tgt.isa != ISA_AARCH32) return;
    for (int k = 0; k < ZC_A32_VFP_MAX; k++) vfp[k] = -2;
    uint32_t used = 0;
    int nfp = 0;
    bool plain = true, leading_doubles = true;
    int cap = ZC_A32_VFP_MAX;
    for (size_t p = 0; p < fn->param_count && p < (size_t)c->loc.count; p++) {
        ZeroCCSym *ps = &c->loc.syms[p];
        if (!ps->is_param) continue;
        bool cb = (p < fn->nested_captured_count && fn->nested_capture_byref && fn->nested_capture_byref[p]);
        if (cb) continue;
        if (zero_cc_type_is_complex(&ps->type) || zero_cc_type_is_vector(&ps->type) ||
            ps->type.is_float128 || ps->type.is_decimal ||
            zc_half_fp_abi(c, &ps->type) || zc_bf16_fp_abi(c, &ps->type)) {
            plain = false; break;
        }
        if (ps->type.tag == TYPE_FLOAT || ps->type.tag == TYPE_DOUBLE) {
            if (nfp >= cap) { plain = false; break; }
            bool single = ps->type.tag == TYPE_FLOAT;
            int lane = abi32_a32_take_vfp(&used, single ? 1 : 2, single ? 1 : 2);
            if (nfp < 8 && single) leading_doubles = false;
            vfp[nfp++] = lane < 0 ? -1 : single ? 64 + lane : lane / 2;
        }
    }
    *double_window = nfp == 8 && leading_doubles;
    *use_vfp = plain && nfp > 0;
}

/* A short vector or quad occupies one 16-byte FP register. With no FP
 * register left, it occupies two aligned 8-byte stack positions without
 * consuming any GP register. */
static inline void zc_call_spill_vec128(ZeroCCCompiler *c, int addr, int *idx,
        int *stream, int regs, int *stack_count, int32_t *off, uint8_t *pos) {
    if ((*stream) < regs) {
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += 16;
        int32_t vslot = c->loc.stack_frame;
        for (int vw = 0; vw < 2; vw++) {
            int half = zc_alloc_temp(c);
            if (vw == 0) {
                ir_emit_deref(c, half, addr);
            } else {
                int o8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o8, 8);
                int a8 = zc_alloc_temp(c);
                ir_emit_add(c, a8, addr, o8);
                ir_emit_deref(c, half, a8);
            }
            ir_emit_store(c, (uint32_t)half, BE(c)->fp_reg,
                          -(vslot - 8 * vw));
        }
        pos[(*idx)] = 255;
        (*stream)++;
        off[(*idx)] =
            vslot | (ZC_FPSLOT_V128 << 24);
        (*idx)++;
    } else {
        for (int chunk = 0; chunk < 2; chunk++) {
            if (chunk == 0 && ((*stack_count) & 1)) {
                (*stack_count)++; /* 16-byte stack alignment */
            }
            pos[(*idx)] = (uint8_t)((*stack_count)++);
            (*stream)++;
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            off[(*idx)] = c->loc.stack_frame;
            int half = zc_alloc_temp(c);
            if (chunk == 0) {
                ir_emit_deref(c, half, addr);
            } else {
                int o8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o8, 8);
                int a8 = zc_alloc_temp(c);
                ir_emit_add(c, a8, addr, o8);
                ir_emit_deref(c, half, a8);
            }
            ir_emit_store(c, (uint32_t)half, BE(c)->fp_reg,
                          -off[(*idx)]);
            (*idx)++;
        }
    }
}

static inline unsigned zc_a64_fixed_short_vector_arg(ZeroCCCompiler *c,
        const ZeroCCType *formal, const TypeInfo *actual) {
    if (formal) return zc_a64_abi_vec128(c, formal) ? 16 : zc_a64_abi_vec8(c, formal) ? 8 : 0;
    size_t bytes = actual && type_is_vector(actual) ? type_size(actual) : 0;
    return bytes == 8 || bytes == 16 ? (unsigned)bytes : 0;
}

static inline void zc_call_spill_a64_short_or_quad(ZeroCCCompiler *c, int addr, unsigned bytes,
        int *idx, int *stream, int regs, int *stack_count, int32_t *off, uint8_t *pos) {
    if (bytes == 8) zc_call_spill_vec8(c, addr, idx, stream, regs, stack_count, off, pos);
    else zc_call_spill_vec128(c, addr, idx, stream, regs, stack_count, off, pos);
}

/* Deferred copies run after incoming argument registers have been saved. */
enum { ZC_FPSTACK_DOUBLE, ZC_FPSTACK_FLOAT, ZC_FPSTACK_WORD, ZC_FPSTACK_VEC128,
       ZC_FPSTACK_HALF };
static inline void zc_a64_save_short_vector(ZeroCCCompiler *c, size_t bytes, int32_t off,
        int *fp_idx, int *stack_idx, int *count, int32_t *src, int32_t *dst,
        uint8_t *mode) {
    if (*fp_idx < BE(c)->conv->fp_arg_reg_count) {
        ir_emit_param_save_fp(c, (*fp_idx)++, off, bytes == 16 ? 2 : 0);
        return;
    }
    /* Preserve incoming argument registers before loading a stacked vector. */
    if (bytes == 16) *stack_idx = (*stack_idx + 1) & ~1;
    src[*count] = zc_target_caller_arg_offset(c) + 8 * *stack_idx;
    dst[*count] = off;
    mode[(*count)++] = bytes == 16 ? ZC_FPSTACK_VEC128 : ZC_FPSTACK_WORD;
    *stack_idx += (int)(bytes / 8);
}

static inline void zc_reload_fpstack_params(ZeroCCCompiler *c, int count,
        const int32_t *src, const int32_t *dst, const uint8_t *mode) {
    for (int i = 0; i < count; i++) {
        if (mode[i] == ZC_FPSTACK_WORD) {
            int value = zc_alloc_temp(c);
            ir_emit_load(c, value, BE(c)->fp_reg, src[i]);
            ir_emit_store(c, value, BE(c)->fp_reg, -dst[i]);
            continue;
        }
        int ca = zc_alloc_temp(c);
        ir_emit_lea(c, ca, BE(c)->fp_reg, src[i]);
        int value = zc_alloc_temp(c);
        if (mode[i] == ZC_FPSTACK_HALF) {
            ir_emit_load_16(c, value, ca);
            int to = zc_alloc_temp(c);
            ir_emit_lea(c, to, BE(c)->fp_reg, -dst[i]);
            ir_emit_store_16(c, value, to);
            continue;
        }
        if (mode[i] == ZC_FPSTACK_FLOAT) ir_emit_vloadss(c, value, ca);
        else if (mode[i] == ZC_FPSTACK_VEC128) ir_emit_vload(c, value, ca);
        else ir_emit_vloadsd(c, value, ca);
        int la = zc_alloc_temp(c);
        ir_emit_lea(c, la, BE(c)->fp_reg, -dst[i]);
        if (mode[i] == ZC_FPSTACK_FLOAT) ir_emit_vstoress(c, la, value);
        else if (mode[i] == ZC_FPSTACK_VEC128) ir_emit_vstore(c, la, value);
        else ir_emit_vstoresd(c, la, value);
    }
}

/* Sprint 732: 32-bit _Complex parameter/argument halves past the FP
 * window. Caller: RV32 _Complex float halves are float bits in fa
 * registers (flw reload), past the window the scalar-float GP/stack
 * word stream; a _Complex double/long double half past the window is
 * an aligned pair of caller-stack words (a single FP stack position
 * pushed only the low word in the raw emitter). Callee mirrors both,
 * plus AArch32 variadic _Complex float as two core words (base PCS). */
static inline bool zc_cx32_call_half(ZeroCCCompiler *c, size_t cesz, int hv,
        int fp_cap, int *fp_stream, int *fp_idx, int32_t *fp_off, uint8_t *fp_pos,
        int gp_cap, int *gp_stream, int *int_idx, int32_t *int_off,
        uint8_t *int_pos, int *stack_count) {
    if (cesz == 4 && c->tgt.isa == ISA_RISCV32) {
        if (*fp_stream < fp_cap)
            zc_call_spill_fp(c, hv, true, false, fp_idx, fp_stream, fp_cap,
                             stack_count, fp_off, fp_pos);
        else {
            zc_ilp32_call_spill_float(c, hv, gp_cap, gp_stream, stack_count,
                                      int_idx, int_off, int_pos);
            (*fp_stream)++;
        }
        return true;
    }
    if (!zc_target_is_32bit(c) || *fp_stream < fp_cap) return false;
    if (*stack_count & 1) (*stack_count)++;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)hv, TEMP_NONE, -slot);
    for (int w = 0; w < 2; w++) {
        int_pos[*int_idx] = (uint8_t)((*stack_count)++);
        int_off[(*int_idx)++] = slot - 4 * w;
    }
    (*fp_stream)++;
    return true;
}

static inline void zc_cx32_save_word(ZeroCCCompiler *c, int32_t half_off,
                                     int *int_idx, int *stack_idx) {
    if (*int_idx < BE(c)->conv->int_arg_reg_count) {
        ir_emit_param_save_int(c, (*int_idx)++, half_off);
    } else {
        int32_t caller_off = zc_target_caller_arg_offset(c) + 4 * (*stack_idx)++;
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -half_off);
    }
}

static inline void zc_cx32_save_stack_pair(ZeroCCCompiler *c, int32_t half_off,
        int *stack_idx, int *count, int32_t *src, int32_t *dst, uint8_t *flt) {
    if (*stack_idx & 1) (*stack_idx)++;
    if (*count < 64) {
        src[*count] = zc_target_caller_arg_offset(c) + 4 * *stack_idx;
        dst[*count] = half_off;
        flt[(*count)++] = 0;
    }
    *stack_idx += 2;
}

#endif
