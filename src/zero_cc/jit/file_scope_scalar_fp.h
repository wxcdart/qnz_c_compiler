#ifndef ZERO_CC_FILE_SCOPE_SCALAR_FP_H
#define ZERO_CC_FILE_SCOPE_SCALAR_FP_H

#include "zero_cc/core/core.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/semantic/diagnostics.h"

static inline void zc_emit_global_scalar_fp(ZeroCCCompiler *c, ZeroCCType gtype, size_t elem_size, size_t size) {
    /* Float/double scalar initializer: emit IEEE-754 bits.
     * For a 4-byte float, convert to float first so the
     * stored bits are the float pattern (not the low
     * 32 bits of the double, which are often zero). */
    if (gtype.is_decimal && c->tgt.isa == ISA_X86_64) {
        /* C23 decimal global: emit the exact
         * BID pattern from the typed decimal
         * constant folder (literals and
         * arithmetic alike); shapes the
         * folder rejects fall back to the
         * evaluated double value, converted
         * exactly. */
        int dw = gtype.dec_width;
        uint64_t dlo = 0, dhi = 0;
        int dr = zc_dec_const_bits(c, dw, &dlo, &dhi);
        if (!dr) {
            double dvq = zero_cc_eval_const_expr_float(c);
            zc_dec_bits_from_double(dw, dvq, &dlo, &dhi);
        }
        size_t nb = dw == 32 ? 4 : dw == 64 ? 8 : 16;
        for (size_t i = 0; i < nb; i++) {
            uint64_t w = i < 8 ? dlo : dhi;
            zero_cc_emit_u8(&c->out.data_section, (uint8_t)(w >> (8 * (i & 7))));
        }
        for (size_t i = elem_size; i < size; i++) {
            zero_cc_emit_u8(&c->out.data_section, 0);
        }
    } else if (c->opts.ext80_long_double && gtype.is_long_double && gtype.tag == TYPE_DOUBLE) {
        uint64_t sig = 0, se = 0;
        if (!zc_ext80_const_bits(c, &sig, &se)) {
            diag_report_error_at_token(c, "unsupported static initializer for x86-64 long double");
            (void)zero_cc_eval_const_expr_float(c);
        }
        zero_cc_emit_u64(&c->out.data_section, sig);
        zero_cc_emit_u64(&c->out.data_section, se);
    } else if (zc_zt_is_quad(c, &gtype)) {
        /* __float128 global (quad model): emit the
         * exact binary128 pattern from the typed
         * constant folder (literals and arithmetic
         * alike); shapes the folder rejects fall
         * back to the evaluated double value,
         * extended exactly. */
        uint64_t qlo = 0, qhi = 0;
        int qr = zc_quad_const_bits(c, &qlo, &qhi);
        if (!qr) {
            double dvq = zero_cc_eval_const_expr_float(c);
            zc_quad_from_double(dvq, &qlo, &qhi);
        }
        for (int i = 0; i < 8; i++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(qlo >> (8 * i)));
        for (int i = 0; i < 8; i++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(qhi >> (8 * i)));
        for (size_t i = elem_size; i < size; i++) {
            zero_cc_emit_u8(&c->out.data_section, 0);
        }
    } else {
        double dv = zero_cc_eval_const_expr_float(c);
        uint64_t bits = 0;
        if (gtype.is_half && elem_size == 2) {
            bits = zero_cc_double_to_half_bits(dv);
        } else if (gtype.is_bf16 && elem_size == 2) {
            bits = zero_cc_double_to_bf16_bits(dv);
        } else if (gtype.tag == TYPE_BOOL) {
            /* Conversion to _Bool is value != 0, not the FP pattern. */
            bits = (dv != 0.0) ? 1 : 0;
        } else if (gtype.tag != TYPE_FLOAT && gtype.tag != TYPE_DOUBLE) {
            /* Integer/enum global from a floating constant truncates. */
            bits = (uint64_t)(int64_t)dv;
        } else if (elem_size <= 4) {
            float fv = (float)dv;
            memcpy(&bits, &fv, sizeof(fv));
        } else {
            memcpy(&bits, &dv, sizeof(bits));
        }
        zero_cc_emit_scalar_bytes(&c->out.data_section, elem_size > 8 ? 8 : elem_size, bits);
        for (size_t i = elem_size; i < size; i++) {
            zero_cc_emit_u8(&c->out.data_section, 0);
        }
    }
}

#endif
