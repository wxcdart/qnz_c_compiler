#ifndef ZERO_CC_X87_NAMED_ARG_H
#define ZERO_CC_X87_NAMED_ARG_H

#include "zero_cc/ir/lowering/internal.h"

static inline int zc_x87_imm(ZeroCCCompiler *c, int64_t value) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, value);
    return t;
}

/* SysV named scalar long double arguments: preserve signaling NaNs when
 * crossing between the internal binary64 model and the x87 stack slot.
 * The ordinary x87 conversion applies to all other inputs. */
static inline void zc_x87_named_out(ZeroCCCompiler *c, int32_t src, int32_t dst) {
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

/* Call after all named and variadic argument registers have been saved. */
static inline void zc_x87_named_in(ZeroCCCompiler *c, int32_t src, int32_t dst) {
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
#endif
