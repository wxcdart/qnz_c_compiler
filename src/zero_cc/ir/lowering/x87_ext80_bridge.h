#ifndef ZERO_CC_X87_EXT80_BRIDGE_H
#define ZERO_CC_X87_EXT80_BRIDGE_H

#include "zero_cc/ir/lowering/x87_ld_convert.h"

static inline int zc_ext80_bit_and(ZeroCCCompiler *c, int value, int64_t mask) {
    int out = zc_alloc_temp(c);
    ir_emit_and(c, out, value, zc_x87_imm(c, mask));
    return out;
}

static inline int zc_ext80_signexp(ZeroCCCompiler *c, int object) {
    int hi = zc_alloc_temp(c), se = zc_alloc_temp(c);
    ir_emit_add(c, hi, object, zc_x87_imm(c, 8));
    ir_emit_load_16(c, se, hi);
    return se;
}

static inline int zc_ext80_pack_object(ZeroCCCompiler *c, int sig, int se) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
    int32_t slot = c->loc.stack_frame;
    ir_emit_store(c, sig, BE(c)->fp_reg, -slot);
    ir_emit_store(c, se, BE(c)->fp_reg, -slot + 8);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
    c->expr.is_float = 0;
    return addr;
}

/* Round the finite significand to odd at double precision before the
 * final half/bfloat conversion so rounding never invents a midpoint. */
static inline int zc_ext80_to_narrow16(ZeroCCCompiler *c, int object, bool bf16) {
    int se = zc_ext80_signexp(c, object), sig = zc_alloc_temp(c);
    ir_emit_deref(c, sig, object);
    int exp = zc_ext80_bit_and(c, se, 0x7fff);
    int finite = zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_NE);
    int dropped = zc_ext80_bit_and(c, sig, 0x7ff);
    int inexact = zc_ovf_cmp_set_imm(c, dropped, 0, CC_NE);
    ir_emit_mul(c, dropped, dropped, finite);
    ir_emit_and(c, inexact, inexact, finite);
    ir_emit_shl(c, inexact, inexact, zc_x87_imm(c, 11));
    ir_emit_xor(c, sig, sig, dropped);
    ir_emit_or(c, sig, sig, inexact);
    int midpoint_safe = zc_ext80_to_scalar(c, zc_ext80_pack_object(c, sig, se), false);
    int bits = zc_alloc_temp(c), result = zc_alloc_temp(c);
    if (bf16) {
        zc_emit_cvtd2bf(c, bits, midpoint_safe);
        zc_emit_cvtbf2d(c, result, bits);
    } else {
        zc_emit_cvtd2h(c, bits, midpoint_safe);
        zc_emit_cvth2d(c, result, bits);
    }
    c->expr.is_float = 1;
    return result;
}

static inline int zc_ext80_negate(ZeroCCCompiler *c, int value) {
    int sig = zc_alloc_temp(c), signexp = zc_ext80_signexp(c, value);
    ir_emit_deref(c, sig, value);
    ir_emit_xor(c, signexp, signexp, zc_x87_imm(c, 0x8000));
    return zc_ext80_pack_object(c, sig, signexp);
}

static inline int zc_ext80_as_quad(ZeroCCCompiler *c, int object) {
    int sig = zc_alloc_temp(c);
    ir_emit_deref(c, sig, object);
    int fraction = zc_ext80_bit_and(c, sig, INT64_MAX);
    int se = zc_ext80_signexp(c, object);
    int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c), res = zc_alloc_temp(c);
    ir_emit_shl(c, lo, fraction, zc_x87_imm(c, 49));
    ir_emit_shr(c, hi, fraction, zc_x87_imm(c, 15));
    ir_emit_shl(c, se, se, zc_x87_imm(c, 48));
    ir_emit_or(c, res, hi, se);
    return zc_ext80_pack_object(c, lo, res);
}

static inline int zc_ext80_from_quad(ZeroCCCompiler *c, int object) {
    int lo = zc_f128_half(c, object, 0), hi = zc_f128_half(c, object, 1);
    int se = zc_alloc_temp(c);
    ir_emit_shr(c, se, hi, zc_x87_imm(c, 48));
    int exp = zc_ext80_bit_and(c, se, 0x7fff);
    int sign = zc_ext80_bit_and(c, se, 0x8000);
    int frac_hi = zc_ext80_bit_and(c, hi, INT64_C(0x0000ffffffffffff));
    int low = zc_alloc_temp(c), high = zc_alloc_temp(c), sig = zc_alloc_temp(c);
    ir_emit_shl(c, high, frac_hi, zc_x87_imm(c, 15));
    ir_emit_shr(c, low, lo, zc_x87_imm(c, 49));
    ir_emit_or(c, sig, high, low);
    uint16_t finite = c->ir.next_label++, inf = c->ir.next_label++, round = c->ir.next_label++;
    uint16_t update_exp = c->ir.next_label++, pack = c->ir.next_label++;
    ir_emit_je(c, zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_EQ), finite);
    int payload = zc_alloc_temp(c);
    ir_emit_or(c, payload, frac_hi, lo);
    ir_emit_je(c, payload, inf);
    ir_emit_or(c, sig, sig, zc_x87_imm(c, INT64_C(0x4000000000000000)));
    ir_emit_label(c, inf);
    ir_emit_or(c, sig, sig, zc_x87_imm(c, INT64_MIN));
    ir_emit_jmp(c, pack);
    ir_emit_label(c, finite);
    ir_emit_je(c, exp, round);
    ir_emit_or(c, sig, sig, zc_x87_imm(c, INT64_MIN));
    ir_emit_label(c, round);
    int rem = zc_ext80_bit_and(c, lo, (INT64_C(1) << 49) - 1);
    int greater = zc_ovf_cmp_set_imm(c, rem, INT64_C(1) << 48, CC_GT);
    int tie = zc_ovf_cmp_set_imm(c, rem, INT64_C(1) << 48, CC_EQ);
    int odd = zc_ext80_bit_and(c, sig, 1), increment = zc_alloc_temp(c);
    ir_emit_and(c, increment, tie, odd);
    ir_emit_or(c, increment, increment, greater);
    ir_emit_add(c, sig, sig, increment);
    ir_emit_je(c, increment, pack);
    ir_emit_jne(c, zc_ovf_cmp_set_imm(c, sig, 0, CC_EQ), update_exp);
    ir_emit_jne(c, exp, pack);
    ir_emit_je(c, zc_ovf_cmp_set_imm(c, sig, INT64_MIN, CC_EQ), pack);
    ir_emit_label(c, update_exp);
    ir_emit_mov_imm(c, sig, INT64_MIN);
    ir_emit_add(c, exp, exp, zc_x87_imm(c, 1));
    ir_emit_label(c, pack);
    ir_emit_or(c, se, sign, exp);
    return zc_ext80_pack_object(c, sig, se);
}

#endif
