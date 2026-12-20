#ifndef ZERO_CC_X87_EXT80_CLASS_H
#define ZERO_CC_X87_EXT80_CLASS_H

#include "zero_cc/ir/lowering/x87_ext80_value.h"

typedef enum {
    ZC_XC_ISINF, ZC_XC_ISINF_SIGN, ZC_XC_ISNAN, ZC_XC_ISFINITE,
    ZC_XC_ISNORMAL, ZC_XC_SIGNBIT, ZC_XC_ISSIGNALING
} ZcExt80ClassOp;

static inline int zc_ext80_classify(ZeroCCCompiler *c, int obj, ZcExt80ClassOp op) {
    int se = zc_ext80_signexp(c, obj);
    if (op == ZC_XC_SIGNBIT) {
        int sign = zc_alloc_temp(c);
        ir_emit_shr(c, sign, se, zc_x87_imm(c, 15));
        return sign;
    }
    int exp = zc_ext80_bit_and(c, se, 0x7fff);
    if (op == ZC_XC_ISFINITE) return zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_NE);
    if (op == ZC_XC_ISNORMAL) {
        int finite = zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_NE);
        return zc_ovf_and(c, finite, zc_ovf_cmp_set_imm(c, exp, 0, CC_NE));
    }
    int special = zc_ovf_cmp_set_imm(c, exp, 0x7fff, CC_EQ);
    int sig = zc_alloc_temp(c);
    ir_emit_deref(c, sig, obj);
    if (op == ZC_XC_ISINF || op == ZC_XC_ISINF_SIGN) {
        int hit = zc_ovf_and(c, special, zc_ovf_cmp_set_imm(c, sig, INT64_MIN, CC_EQ));
        if (op == ZC_XC_ISINF) return hit;
        int sign = zc_ext80_bit_and(c, se, 0x8000), mask = zc_alloc_temp(c);
        int flipped = zc_alloc_temp(c), signed_hit = zc_alloc_temp(c);
        ir_emit_shl(c, mask, sign, zc_x87_imm(c, 48));
        ir_emit_sar(c, mask, mask, zc_x87_imm(c, 63));
        ir_emit_xor(c, flipped, hit, mask);
        ir_emit_sub(c, signed_hit, flipped, mask);
        return signed_hit;
    }
    int nan = zc_ovf_and(c, special, zc_ovf_cmp_set_imm(c, sig, INT64_MIN, CC_NE));
    if (op == ZC_XC_ISNAN) return nan;
    int quiet = zc_ext80_bit_and(c, sig, INT64_C(0x4000000000000000));
    return zc_ovf_and(c, nan, zc_ovf_cmp_set_imm(c, quiet, 0, CC_EQ));
}

static inline int zc_ext80_copy_sign(ZeroCCCompiler *c, int value, int sign_source) {
    int sig = zc_alloc_temp(c);
    ir_emit_deref(c, sig, value);
    int exp = zc_ext80_bit_and(c, zc_ext80_signexp(c, value), 0x7fff);
    if (sign_source != (int)TEMP_NONE) {
        int sign = zc_ext80_bit_and(c, zc_ext80_signexp(c, sign_source), 0x8000);
        ir_emit_or(c, exp, exp, sign);
    }
    return zc_ext80_pack_object(c, sig, exp);
}

#endif
