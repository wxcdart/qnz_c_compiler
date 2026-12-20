#ifndef ZERO_CC_X87_LD_CONVERT_H
#define ZERO_CC_X87_LD_CONVERT_H

#include "zero_cc/ir/lowering/internal.h"

static inline int zc_x87_imm(ZeroCCCompiler *c, int64_t value) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, value);
    return t;
}

/* Keep address-form 80-bit values in aligned, 16-byte frame objects. */
static inline int32_t zc_ext80_stage(ZeroCCCompiler *c, int object, int *addr) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
    int32_t slot = c->loc.stack_frame;
    int bits = zc_alloc_temp(c);
    *addr = zc_alloc_temp(c);
    ir_emit_lea(c, *addr, BE(c)->fp_reg, -slot);
    ir_emit_load128(c, bits, object);
    ir_emit_store128(c, bits, *addr);
    return slot;
}

static inline void zc_ext80_copy_frame(ZeroCCCompiler *c, int32_t src, int32_t dst) {
    int word = zc_alloc_temp(c);
    for (int i = 0; i < 16; i += 8) {
        ir_emit_load(c, word, BE(c)->fp_reg, src + i);
        ir_emit_store(c, word, BE(c)->fp_reg, dst + i);
    }
}

static inline int zc_ext80_from_st0(ZeroCCCompiler *c) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
    int32_t slot = c->loc.stack_frame;
    ir_emit_store(c, zc_x87_imm(c, 0), BE(c)->fp_reg, -slot + 8);
    ir_emit_fstp_m80real(c, -slot);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
    c->expr.is_float = 0;
    return addr;
}

static inline void zc_ext80_to_st0(ZeroCCCompiler *c, int value) {
    int addr;
    int32_t slot = zc_ext80_stage(c, value, &addr);
    ir_emit_fld_m80real(c, -slot);
}

static inline int zc_ext80_binop(ZeroCCCompiler *c, int lhs, int rhs, ZcX87BinOp op) {
    int left, right;
    int32_t lslot = zc_ext80_stage(c, lhs, &left);
    int32_t rslot = zc_ext80_stage(c, rhs, &right);
    ir_emit_fld_m80real(c, -lslot);
    ir_emit_fld_m80real(c, -rslot);
    ir_emit_x87_bin_pop(c, op);
    ir_emit_fstp_m80real(c, -lslot);
    c->expr.is_float = 0;
    return left;
}

static inline int zc_ext80_compare(ZeroCCCompiler *c, int lhs, int rhs, ZeroCCTokType op) {
    int left, right;
    int32_t lslot = zc_ext80_stage(c, lhs, &left);
    int32_t rslot = zc_ext80_stage(c, rhs, &right);
    bool reverse = op == TK_LT || op == TK_LE;
    ir_emit_fld_m80real(c, reverse ? -lslot : -rslot);
    ir_emit_fld_m80real(c, reverse ? -rslot : -lslot);
    ir_emit_x87_cmp_pop2(c);
    int out = zc_alloc_temp(c);
    int cc = op == TK_EQ ? 10 : op == TK_NE ? 11 :
             op == TK_LT || op == TK_GT ? CC_FLT_GT : CC_FLT_GE;
    ir_emit_cond_set(c, out, cc);
    c->expr.is_float = 0;
    return out;
}

/* True extended objects do not use either of the legacy binary64 ABI
 * bridges below. After a direct x87 store, widen binary32 exactly back to
 * the scalar FP register model when producing a C float rvalue. */
static inline int zc_ext80_to_scalar(ZeroCCCompiler *c, int object, bool single) {
    int addr, out = zc_alloc_temp(c);
    int32_t slot = zc_ext80_stage(c, object, &addr);
    ir_emit_fld_m80real(c, -slot);
    if (single) {
        ir_emit_fstp_m32real(c, -slot);
        ir_emit_vloadss(c, out, addr);
    } else {
        ir_emit_fstp_m64real(c, -slot);
        ir_emit_fload(c, out, TEMP_NONE, -slot);
    }
    c->expr.is_float = 1;
    return out;
}

/* SysV long double boundary conversion: preserve signaling NaNs when
 * crossing between the internal binary64 model and an x87 m80 slot.
 * The ordinary x87 conversion applies to all other inputs. */
static inline void zc_x87_ld_out(ZeroCCCompiler *c, int32_t src, int32_t dst) {
    uint16_t normal = c->ir.next_label++, done = c->ir.next_label++;
    int bits = zc_alloc_temp(c), mag = zc_alloc_temp(c);
    ir_emit_load(c, bits, BE(c)->fp_reg, src);
    ir_emit_and(c, mag, bits, zc_x87_imm(c, INT64_MAX));
    int above_inf = zc_ovf_cmp_set_imm(c, mag, INT64_C(0x7ff0000000000000), CC_GT);
    int below_quiet = zc_ovf_cmp_set_imm(c, mag, INT64_C(0x7ff8000000000000), CC_LT);
    ir_emit_je(c, above_inf, normal);
    ir_emit_je(c, below_quiet, normal);
    int frac = zc_alloc_temp(c), sig = zc_alloc_temp(c), se = zc_alloc_temp(c);
    ir_emit_and(c, frac, bits, zc_x87_imm(c, INT64_C(0x000fffffffffffff)));
    ir_emit_shl(c, sig, frac, zc_x87_imm(c, 11));
    ir_emit_or(c, sig, sig, zc_x87_imm(c, INT64_MIN));
    ir_emit_shr(c, se, bits, zc_x87_imm(c, 48));
    ir_emit_or(c, se, se, zc_x87_imm(c, 0x7fff));
    ir_emit_store(c, sig, BE(c)->fp_reg, dst);
    ir_emit_store(c, se, BE(c)->fp_reg, dst + 8);
    ir_emit_jmp(c, done);
    ir_emit_label(c, normal);
    ir_emit_fld_m64real(c, src);
    ir_emit_fstp_m80real(c, dst);
    ir_emit_label(c, done);
}

/* Inbound conversion temps may reuse argument registers, so parameter
 * conversion is deferred until those registers have been saved. */
static inline void zc_x87_ld_in(ZeroCCCompiler *c, int32_t src, int32_t dst) {
    uint16_t normal = c->ir.next_label++, done = c->ir.next_label++;
    int sig = zc_alloc_temp(c), se = zc_alloc_temp(c), exp = zc_alloc_temp(c);
    int high_addr = zc_alloc_temp(c);
    ir_emit_load(c, sig, BE(c)->fp_reg, src);
    ir_emit_lea(c, high_addr, BE(c)->fp_reg, src + 8);
    ir_emit_load_16(c, se, high_addr);
    ir_emit_and(c, exp, se, zc_x87_imm(c, 0x7fff));
    int special = zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_EQ);
    ir_emit_je(c, special, normal);
    int canonical = zc_ovf_cmp_set_imm(c, sig, 0, CC_LT); /* explicit integer bit */
    ir_emit_je(c, canonical, normal);
    int frac = zc_alloc_temp(c);
    ir_emit_and(c, frac, sig, zc_x87_imm(c, INT64_MAX));
    int nonzero = zc_ovf_cmp_set_imm(c, frac, 0, CC_NE);
    int signaling = zc_ovf_cmp_set_imm(c, frac, INT64_C(0x4000000000000000), CC_LT);
    ir_emit_je(c, nonzero, normal);
    ir_emit_je(c, signaling, normal);
    int payload = zc_alloc_temp(c), discarded = zc_alloc_temp(c), sign = zc_alloc_temp(c);
    ir_emit_shr(c, payload, frac, zc_x87_imm(c, 11));
    ir_emit_and(c, discarded, frac, zc_x87_imm(c, 0x7ff));
    /* Keep a nonzero payload even when all its bits are below binary64 precision. */
    int sticky = zc_ovf_cmp_set_imm(c, discarded, 0, CC_NE);
    ir_emit_or(c, payload, payload, sticky);
    ir_emit_shl(c, sign, se, zc_x87_imm(c, 48));
    ir_emit_and(c, sign, sign, zc_x87_imm(c, INT64_MIN));
    ir_emit_or(c, payload, payload, sign);
    ir_emit_or(c, payload, payload, zc_x87_imm(c, INT64_C(0x7ff0000000000000)));
    ir_emit_store(c, payload, BE(c)->fp_reg, dst);
    ir_emit_jmp(c, done);
    ir_emit_label(c, normal);
    ir_emit_fld_m80real(c, src);
    ir_emit_fstp_m64real(c, dst);
    ir_emit_label(c, done);
}

static inline void zc_x87_ld_param_in(ZeroCCCompiler *c, int32_t src, int32_t dst, bool is_ms_fn) {
    if (c->opts.ext80_long_double && !is_ms_fn) zc_ext80_copy_frame(c, src, dst);
    else zc_x87_ld_in(c, src, dst);
}

/* Same-width x87 load/store preserves a signaling NaN; only the width
 * conversion above would quiet it. Scratch is a 16-byte frame slot. */
static inline void zc_x87_ld_to_st0(ZeroCCCompiler *c, int32_t src, int32_t scratch) {
    zc_x87_ld_out(c, src, scratch);
    ir_emit_fld_m80real(c, scratch);
}

static inline void zc_x87_ld_from_st0(ZeroCCCompiler *c, int32_t scratch, int32_t dst) {
    ir_emit_fstp_m80real(c, scratch);
    zc_x87_ld_in(c, scratch, dst);
}

/* _Complex long double return: stage both model halves, convert them to
 * m80 scratch slots, then load imaginary first so real ends in ST0. */
static inline void zc_x87_complex_ld_return(ZeroCCCompiler *c, int real, int imag) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 64;
    int32_t model = c->loc.stack_frame;
    int32_t scratch = model - 32;
    ir_emit_fstore(c, (uint32_t)real, TEMP_NONE, -model);
    ir_emit_fstore(c, (uint32_t)imag, TEMP_NONE, -(model - 16));
    zc_x87_ld_out(c, -model, -scratch);
    zc_x87_ld_out(c, -(model - 16), -(scratch - 16));
    ir_emit_fld_m80real(c, -(scratch - 16));
    ir_emit_fld_m80real(c, -scratch);
}
#endif
