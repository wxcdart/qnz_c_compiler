#ifndef ZERO_CC_X87_EXT80_INT_H
#define ZERO_CC_X87_EXT80_INT_H

#include "zero_cc/ir/lowering/x87_ld_convert.h"

static inline int zc_ext80_truth(ZeroCCCompiler *c, int object, bool invert) {
    int sig = zc_alloc_temp(c);
    ir_emit_deref(c, sig, object);
    c->expr.is_float = 0;
    return zc_ovf_cmp_set_imm(c, sig, 0, invert ? CC_EQ : CC_NE);
}

static inline int zc_ext80_from_int(ZeroCCCompiler *c, int value, const TypeInfo *type) {
    int lo = value, hi = zc_x87_imm(c, 0), sign = zc_x87_imm(c, 0);
    bool wide = type_size(type) == 16;
    bool is_signed = !(type->modifiers & TYPE_MOD_UNSIGNED) && type->kind != TYPE_KIND_BOOL;
    if (wide) {
        lo = zc_alloc_temp(c);
        hi = zc_alloc_temp(c);
        ir_emit_lo128(c, lo, value);
        ir_emit_hi128(c, hi, value);
    } else {
        lower_extend_narrow(c, value, type);
    }
    if (is_signed) {
        int word = wide ? hi : lo;
        uint16_t nonnegative = c->ir.next_label++;
        int neg = zc_ovf_cmp_set_imm(c, word, 0, CC_LT);
        ir_emit_je(c, neg, nonnegative);
        ir_emit_mov_imm(c, sign, 0x8000);
        if (wide) {
            int absolute = zc_alloc_temp(c);
            ir_emit_neg128(c, absolute, value);
            ir_emit_lo128(c, lo, absolute);
            ir_emit_hi128(c, hi, absolute);
        } else {
            ir_emit_neg(c, lo, lo);
        }
        ir_emit_label(c, nonnegative);
    }
    int sig = zc_x87_imm(c, 0), exp = zc_x87_imm(c, 0);
    uint16_t from_low = c->ir.next_label++, pack = c->ir.next_label++;
    if (wide) {
        ir_emit_je(c, hi, from_low);
        int rem = zc_alloc_temp(c);
        int leading = zc_emit_clz_nbits(c, hi, 64);
        zc_emit_128_shift_var(c, rem, sig, lo, hi, leading, TK_SHL, false);
        int top = zc_ovf_cmp_set_imm(c, rem, 0, CC_LT);
        int tail = zc_ovf_cmp_set_imm(c, rem, INT64_MIN, CC_NE);
        int odd = zc_alloc_temp(c), round = zc_alloc_temp(c);
        ir_emit_and(c, odd, sig, zc_x87_imm(c, 1));
        ir_emit_or(c, round, tail, odd);
        ir_emit_and(c, round, round, top);
        ir_emit_add(c, sig, sig, round);
        int carry = zc_ovf_cmp_set_imm(c, sig, 0, CC_EQ);
        int carry_bit = zc_alloc_temp(c);
        ir_emit_shl(c, carry_bit, carry, zc_x87_imm(c, 63));
        ir_emit_or(c, sig, sig, carry_bit);
        ir_emit_sub(c, exp, zc_x87_imm(c, 16383 + 127), leading);
        ir_emit_add(c, exp, exp, carry);
        ir_emit_jmp(c, pack);
    }
    ir_emit_label(c, from_low);
    ir_emit_je(c, lo, pack);
    int leading = zc_emit_clz_nbits(c, lo, 64);
    ir_emit_shl(c, sig, lo, leading);
    ir_emit_sub(c, exp, zc_x87_imm(c, 16383 + 63), leading);
    ir_emit_label(c, pack);
    int se = zc_alloc_temp(c);
    ir_emit_or(c, se, exp, sign);
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
    int32_t slot = c->loc.stack_frame;
    ir_emit_store(c, sig, BE(c)->fp_reg, -slot);
    ir_emit_store(c, se, BE(c)->fp_reg, -slot + 8);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    return addr;
}

/* C float-to-integer conversion truncates toward zero. For a result that
 * cannot be represented the language leaves behavior undefined; use zero
 * for exponent overflow, independent of the floating-point environment. */
static inline int zc_ext80_to_int(ZeroCCCompiler *c, int object, size_t size, bool is_unsigned) {
    int sig = zc_alloc_temp(c), se = zc_alloc_temp(c), e = zc_alloc_temp(c);
    int hi_addr = zc_alloc_temp(c);
    ir_emit_add(c, hi_addr, object, zc_x87_imm(c, 8));
    ir_emit_deref(c, sig, object);
    ir_emit_load_16(c, se, hi_addr);
    ir_emit_and(c, e, se, zc_x87_imm(c, 0x7fff));
    ir_emit_sub(c, e, e, zc_x87_imm(c, 16383));
    bool wide = size == 16;
    int lo = zc_x87_imm(c, 0), hi = zc_x87_imm(c, 0);
    uint16_t done = c->ir.next_label++, shift_right = c->ir.next_label++, apply_sign = c->ir.next_label++;
    ir_emit_jne(c, zc_ovf_cmp_set_imm(c, e, 0, CC_LT), done);
    ir_emit_jne(c, zc_ovf_cmp_set_imm(c, e, wide ? 127 : 63, CC_GT), done);
    if (wide) {
        ir_emit_jne(c, zc_ovf_cmp_set_imm(c, e, 63, CC_LE), shift_right);
        int count = zc_alloc_temp(c);
        ir_emit_sub(c, count, e, zc_x87_imm(c, 63));
        zc_emit_128_shift_var(c, lo, hi, sig, zc_x87_imm(c, 0), count, TK_SHL, false);
        ir_emit_jmp(c, apply_sign);
    }
    ir_emit_label(c, shift_right);
    int count = zc_alloc_temp(c);
    ir_emit_sub(c, count, zc_x87_imm(c, 63), e);
    ir_emit_shr(c, lo, sig, count);
    ir_emit_label(c, apply_sign);
    int sign = zc_alloc_temp(c);
    ir_emit_and(c, sign, se, zc_x87_imm(c, 0x8000));
    ir_emit_je(c, sign, done);
    if (wide) {
        int value = zc_alloc_temp(c), neg = zc_alloc_temp(c);
        ir_emit_mk128(c, value, lo, hi);
        ir_emit_neg128(c, neg, value);
        ir_emit_lo128(c, lo, neg);
        ir_emit_hi128(c, hi, neg);
    } else {
        ir_emit_neg(c, lo, lo);
    }
    ir_emit_label(c, done);
    c->expr.is_float = 0;
    c->expr.is_128 = wide;
    if (wide) {
        int result = zc_alloc_temp(c);
        ir_emit_mk128(c, result, lo, hi);
        return result;
    }
    if (size < 8) {
        if (is_unsigned) ir_emit_zext(c, lo, (int)size);
        else ir_emit_sext(c, lo, (int)size);
    }
    return lo;
}

#endif
