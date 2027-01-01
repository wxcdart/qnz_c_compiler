/* Constant _Complex initializer folding and encoding, split out of
 * init_common.c (Sprint 973, SIZ001 ratchet): the typed complex
 * constant folder and zc_encode_complex_init, declared in
 * init_common.h. */

#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/types/emit_helpers.h"

#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/fp_const_value.h"

/* Keep integer parts exact until the final destination conversion. The
 * component type tracks width as well as signedness, so unsigned int
 * operations still wrap at 32 bits on a 64-bit host. */
typedef struct {
    ZeroCCType elem;
    zc_qval re, im;
    bool is_complex;
} ZcConstComplex;

static bool zc_cx_const_cast(ZeroCCCompiler *c, ZcConstComplex *v, ZeroCCType dst) {
    const ZeroCCType *elem = dst.is_complex ? dst.base : &dst;
    if (!elem || !zc_qv_cast(c, elem, &v->re)) return false;
    if (!dst.is_complex) v->im = (zc_qval){0};
    if (!zc_qv_cast(c, elem, &v->im)) return false;
    v->elem = *elem;
    v->is_complex = dst.is_complex;
    return true;
}

static ZeroCCType zc_cx_const_common(ZeroCCCompiler *c, ZeroCCType a, ZeroCCType b) {
    /* Sprint 1430: x86-64 _Complex _Float128 constants fold in binary128. */
    if (c->tgt.isa == ISA_X86_64 && (a.is_float128 || b.is_float128))
        return zero_cc_type_float128();
    if (zc_zt_is_ext80(c, &a) || zc_zt_is_ext80(c, &b)) return zero_cc_type_long_double();
    if (zc_rv_cx_quad_storage(c, 16)) {
        if (a.is_float128 || b.is_float128) return zero_cc_type_float128();
        if (a.is_long_double || b.is_long_double) return zero_cc_type_long_double();
    }
    if (a.tag == TYPE_DOUBLE || b.tag == TYPE_DOUBLE) return zero_cc_type_double();
    if (a.tag == TYPE_FLOAT || b.tag == TYPE_FLOAT) return zero_cc_type_float();
    if (a.size < 4) a = zero_cc_type_int();
    if (b.size < 4) b = zero_cc_type_int();
    if (a.size != b.size) return a.size > b.size ? a : b;
    return zero_cc_type_is_unsigned(&a) ? a : b;
}

static bool zc_cx_const_binop(ZeroCCCompiler *c, ZeroCCTokType op, ZcConstComplex *a, ZcConstComplex b) {
    ZeroCCType elem = zc_cx_const_common(c, a->elem, b.elem);
    bool complex = a->is_complex || b.is_complex;
    /* Convert the components to the operation type before arithmetic. */
    if (!zc_qv_cast(c, &elem, &a->re) || !zc_qv_cast(c, &elem, &a->im) ||
        !zc_qv_cast(c, &elem, &b.re) || !zc_qv_cast(c, &elem, &b.im)) return false;
    /* Float complex multiply/divide need wider intermediates: otherwise
     * finite products in the expression can become infinity before the
     * subtraction or division. Round only the final components to float. */
    if (complex && elem.tag == TYPE_FLOAT && (op == TK_STAR || op == TK_SLASH)) {
        ZeroCCType wide = zero_cc_type_double();
        zc_qv_cast(c, &wide, &a->re);
        zc_qv_cast(c, &wide, &a->im);
        zc_qv_cast(c, &wide, &b.re);
        zc_qv_cast(c, &wide, &b.im);
    }
    zc_qval re = {0}, im = {0}, x, y, den;
    if (op == TK_PLUS || op == TK_MINUS) {
        if (!zc_qv_binop(op, &a->re, &b.re, &re) || !zc_qv_binop(op, &a->im, &b.im, &im)) return false;
    } else if (!complex) {
        if (!zc_qv_binop(op, &a->re, &b.re, &re)) return false;
    } else if (op == TK_STAR) {
        if (!zc_qv_binop(TK_STAR, &a->re, &b.re, &x) || !zc_qv_binop(TK_STAR, &a->im, &b.im, &y) ||
            !zc_qv_binop(TK_MINUS, &x, &y, &re) ||
            !zc_qv_binop(TK_STAR, &a->re, &b.im, &x) || !zc_qv_binop(TK_STAR, &a->im, &b.re, &y) ||
            !zc_qv_binop(TK_PLUS, &x, &y, &im)) return false;
    } else if (op == TK_SLASH) {
        if (!zc_qv_binop(TK_STAR, &b.re, &b.re, &x) || !zc_qv_binop(TK_STAR, &b.im, &b.im, &y) ||
            !zc_qv_binop(TK_PLUS, &x, &y, &den) ||
            !zc_qv_binop(TK_STAR, &a->re, &b.re, &x) || !zc_qv_binop(TK_STAR, &a->im, &b.im, &y) ||
            !zc_qv_binop(TK_PLUS, &x, &y, &re) ||
            !zc_qv_binop(TK_STAR, &a->im, &b.re, &x) || !zc_qv_binop(TK_STAR, &a->re, &b.im, &y) ||
            !zc_qv_binop(TK_MINUS, &x, &y, &im) ||
            !zc_qv_binop(TK_SLASH, &re, &den, &re) || !zc_qv_binop(TK_SLASH, &im, &den, &im)) return false;
    } else {
        return false;
    }
    *a = (ZcConstComplex){elem, re, im, complex};
    return zc_qv_cast(c, &elem, &a->re) && zc_qv_cast(c, &elem, &a->im);
}

static bool zc_cx_const_expr(ZeroCCCompiler *c, ZcConstComplex *v, int min_prec);

/* __builtin_complex(re, im): two real parts of one floating type. */
static bool zc_cx_const_builtin(ZeroCCCompiler *c, ZcConstComplex *v) {
    ZcConstComplex im;
    if (c->lex.token_pos + 1 >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos + 1].type != TK_LPAREN) return false;
    c->lex.token_pos += 2;
    if (!zc_cx_const_expr(c, v, 1) || v->is_complex || c->lex.token_pos >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos++].type != TK_COMMA) return false;
    if (!zc_cx_const_expr(c, &im, 1) || im.is_complex || c->lex.token_pos >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos++].type != TK_RPAREN) return false;
    if (!zc_cx_const_cast(c, &im, v->elem)) return false;
    v->im = im.re;
    v->is_complex = true;
    return true;
}

static bool zc_cx_const_unary(ZeroCCCompiler *c, ZcConstComplex *v) {
    if (c->lex.token_pos >= c->lex.token_count) return false;
    const ZeroCCToken *t = &c->lex.tokens[c->lex.token_pos];
    if (t->type == TK_PLUS || t->type == TK_MINUS) {
        c->lex.token_pos++;
        if (!zc_cx_const_unary(c, v)) return false;
        if (!v->is_complex && zero_cc_type_is_integer(&v->elem) && v->elem.size < 4) {
            if (!zc_cx_const_cast(c, v, zero_cc_type_int())) return false;
        }
        if (t->type == TK_PLUS) return true;
        if (zc_zt_is_ext80(c, &v->elem)) {
            if (!zc_qv_cast(c, &v->elem, &v->re) || !zc_qv_cast(c, &v->elem, &v->im)) return false;
            v->re.hi ^= ZC_EXT80_SIGN;
            v->im.hi ^= ZC_EXT80_SIGN;
        } else if ((zc_rv_cx_quad_storage(c, 16) || c->tgt.isa == ISA_X86_64) &&
                   zc_zt_is_quad(c, &v->elem)) {
            if (!zc_qv_cast(c, &v->elem, &v->re) || !zc_qv_cast(c, &v->elem, &v->im)) return false;
            v->re.hi ^= UINT64_C(1) << 63;
            v->im.hi ^= UINT64_C(1) << 63;
        } else if (v->elem.tag == TYPE_FLOAT || v->elem.tag == TYPE_DOUBLE) {
            v->re.d = zc_fp_negate(zc_qv_to_double(&v->re));
            v->im.d = zc_fp_negate(zc_qv_to_double(&v->im));
            v->re.kind = v->im.kind = ZC_QV_DOUBLE;
        } else {
            zc_qval zero = {0};
            if (!zc_qv_binop(TK_MINUS, &zero, &v->re, &v->re) ||
                !zc_qv_binop(TK_MINUS, &zero, &v->im, &v->im)) return false;
        }
        return zc_qv_cast(c, &v->elem, &v->re) && zc_qv_cast(c, &v->elem, &v->im);
    }
    if (t->type == TK_LPAREN) {
        c->lex.token_pos++;
        bool is_cast = zero_cc_tok_is_type_start(c, c->lex.token_pos);
        ZeroCCType dst;
        if (is_cast) dst = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
        else if (!zc_cx_const_expr(c, v, 1)) return false;
        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) return false;
        c->lex.token_pos++;
        if (is_cast && c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            /* Sprint 973: compound literal `(T){ init }` in a constant
             * complex initializer (global/static/const): the value is
             * the scalar initializer converted to T. Excess elements
             * are warned about and ignored, as GCC does for a scalar
             * compound literal (`(double _Complex){3,4}` is 3+0i). */
            unsigned braces = 0;
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                c->lex.token_pos++;
                braces++;
            }
            *v = (ZcConstComplex){.elem = zero_cc_type_int()};
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type != TK_RBRACE &&
                !zc_cx_const_expr(c, v, 1)) return false;
            while (braces > 0) {
                braces--;
                if (c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                    c->lex.token_pos++;
                    if (c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
                        diag_report_warning_at_token(c,
                            "excess elements in scalar initializer");
                        int depth = 0;
                        while (c->lex.token_pos < c->lex.token_count) {
                            ZeroCCTokType qt = c->lex.tokens[c->lex.token_pos].type;
                            if (qt == TK_LBRACE || qt == TK_LPAREN || qt == TK_LBRACKET) depth++;
                            else if (qt == TK_RBRACE) {
                                if (depth == 0) break;
                                depth--;
                            } else if ((qt == TK_RPAREN || qt == TK_RBRACKET) && depth > 0) depth--;
                            c->lex.token_pos++;
                        }
                    }
                }
                if (c->lex.token_pos >= c->lex.token_count ||
                    c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) return false;
                c->lex.token_pos++;
            }
            return zc_cx_const_cast(c, v, dst);
        }
        return !is_cast || (zc_cx_const_unary(c, v) && zc_cx_const_cast(c, v, dst));
    }
    *v = (ZcConstComplex){.elem = zero_cc_type_int()};
    zc_qval value = {0};
    if (t->type == TK_NUM) {
        v->elem = zc_type_integer_literal(c, t->int_suffix, t->num_val);
        value.kind = zero_cc_type_is_unsigned(&v->elem) ? ZC_QV_UINT : ZC_QV_INT;
        value.u = (uint64_t)t->num_val;
        value.i = t->num_val;
    } else if (t->type == TK_FLOAT) {
        uint8_t suf = t->int_suffix;
        bool explicit_quad = ((suf & 32) && !(suf & 1)) || (suf & 128);
        if ((zc_rv_cx_quad_storage(c, 16) && ((suf & 2) || explicit_quad)) ||
            (c->tgt.isa == ISA_X86_64 && explicit_quad)) {
            v->elem = explicit_quad ? zero_cc_type_float128() : zero_cc_type_long_double();
            value = (zc_qval){.kind = ZC_QV_QUAD, .lo = t->quad_lo, .hi = t->quad_hi};
        } else if (c->opts.ext80_long_double && (suf & 2)) {
            v->elem = zero_cc_type_long_double();
            value.kind = ZC_QV_EXT80;
            value.lo = t->ext80_sig;
            value.hi = t->ext80_sign_exp;
        } else {
            v->elem = (t->int_suffix & 1) ? zero_cc_type_float() : zero_cc_type_double();
            value.kind = ZC_QV_DOUBLE;
            value.d = t->float_val;
        }
    } else if (t->type == TK_CHAR_LIT || t->type == TK_TRUE || t->type == TK_FALSE) {
        value.i = t->type == TK_CHAR_LIT ? t->num_val : t->type == TK_TRUE;
    } else if (t->type == TK_IDENT && strcmp(t->str_val, "__builtin_complex") == 0) {
        return zc_cx_const_builtin(c, v);
    } else if (t->type == TK_IDENT) {
        const ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, t->str_val);
        if (ec) value.i = ec->value;
        else {
            const ZeroCCGlobalVar *g = find_global_var(c, t->str_val);
            bool fp;
            if (!g || g->type.is_complex || g->type.tag == TYPE_ARRAY ||
                !zc_const_global_scalar(c, t->str_val, &fp, &value.i, &value.d)) return false;
            v->elem = g->type;
            value.kind = fp ? ZC_QV_DOUBLE : zero_cc_type_is_unsigned(&v->elem) ? ZC_QV_UINT : ZC_QV_INT;
            value.u = (uint64_t)value.i;
        }
    } else {
        return false;
    }
    if (!zc_qv_cast(c, &v->elem, &value)) return false;
    if ((t->type == TK_NUM || t->type == TK_FLOAT) && (t->int_suffix & 8)) {
        v->is_complex = true;
        v->im = value;
    } else {
        v->re = value;
    }
    c->lex.token_pos++;
    return true;
}

static bool zc_cx_const_expr(ZeroCCCompiler *c, ZcConstComplex *v, int min_prec) {
    if (!zc_cx_const_unary(c, v)) return false;
    while (c->lex.token_pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        int prec = op == TK_PLUS || op == TK_MINUS ? 1 :
                   op == TK_STAR || op == TK_SLASH || op == TK_PERCENT ? 2 : 0;
        if (prec < min_prec) break;
        c->lex.token_pos++;
        ZcConstComplex rhs;
        if (!zc_cx_const_expr(c, &rhs, prec + 1) || !zc_cx_const_binop(c, op, v, rhs)) return false;
    }
    return true;
}

/* Encode both static-duration components to the target data layout.
 * A success consumes one scalar initializer, optionally grouped in braces. */
bool zc_encode_complex_init(ZeroCCCompiler *c, const ZeroCCType *type, uint8_t *dst, size_t dst_cap) {
    size_t save = c->lex.token_pos;
    if (!type->base || c->lex.token_pos >= c->lex.token_count) return false;
    const size_t half = type->base->size;
    const bool padded_ld = c->tgt.isa == ISA_X86_64 && half == 16 &&
                           type->base->is_long_double && !zc_zt_is_quad(c, type->base);
    const bool quad_storage = (zc_rv_cx_quad_storage(c, half) ||
                               c->tgt.isa == ISA_X86_64) && zc_zt_is_quad(c, type->base);
    if ((!padded_ld && !quad_storage && half != 1 && half != 2 && half != 4 && half != 8) ||
        type->size != half * 2 || type->size > dst_cap) return false;
    unsigned braces = 0;
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
        c->lex.token_pos++;
        braces++;
    }
    ZcConstComplex v = {.elem = zero_cc_type_int()};
    if (c->lex.token_pos >= c->lex.token_count) goto fail;
    if ((!braces || c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) &&
        !zc_cx_const_expr(c, &v, 1)) goto fail;
    /* Retain ZeroCC's existing two-scalar brace spelling, { re, im }. */
    bool two_parts = braces && c->lex.token_pos + 1 < c->lex.token_count &&
                     c->lex.tokens[c->lex.token_pos].type == TK_COMMA &&
                     c->lex.tokens[c->lex.token_pos + 1].type != TK_RBRACE;
    ZcConstComplex imag;
    if (two_parts) {
        c->lex.token_pos++;
        if (v.is_complex || !zc_cx_const_expr(c, &imag, 1) || imag.is_complex ||
            !zc_cx_const_cast(c, &imag, *type->base)) goto fail;
    }
    while (braces > 0) {
        braces--;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) goto fail;
        c->lex.token_pos++;
    }
    ZeroCCTokType end = c->lex.token_pos < c->lex.token_count ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
    /* TK_RPAREN: a static compound literal's brace list is followed
     * by the enclosing `)` of the call/parenthesized context
     * (`creal((static double _Complex){100})`); the patch caller
     * restores token_pos, so nothing past the braces is consumed. */
    if (end != TK_SEMI && end != TK_COMMA && end != TK_RBRACE &&
        end != TK_RPAREN && end != TK_EOF) goto fail;
    if (!v.is_complex) v.im = (zc_qval){0};
    if (!zc_cx_const_cast(c, &v, *type)) goto fail;
    zc_qval parts[2] = {v.re, two_parts ? imag.re : v.im};
    for (size_t i = 0; i < 2; i++) {
        uint64_t bits;
        if (quad_storage) {
            uint64_t halves[2];
            zc_qv_to_quad(&parts[i], &halves[0], &halves[1]);
            for (size_t byte = 0; byte < 16; byte++)
                dst[i * half + byte] = (uint8_t)(halves[byte / 8] >> (8 * (byte % 8)));
            continue;
        }
        if (zc_zt_is_ext80(c, type->base)) {
            ZcExt80 x = zc_qv_to_ext80(&parts[i]);
            zc_write_ext80(dst, i * half, dst_cap, x.sig, x.se);
            continue;
        }
        if (padded_ld) {
            /* The constant folder may now represent long double as quad;
             * this x86-64 storage path still writes the double model. */
            double payload = zc_qv_to_double(&parts[i]);
            memcpy(&bits, &payload, sizeof(bits));
        } else if (parts[i].kind == ZC_QV_FLOAT) {
            uint32_t word;
            memcpy(&word, &parts[i].f, sizeof(word));
            bits = word;
        } else if (parts[i].kind == ZC_QV_DOUBLE) {
            memcpy(&bits, &parts[i].d, sizeof(bits));
        } else {
            bits = zc_qv_to_u64(&parts[i]);
        }
        /* A wide long-double component has the scalar double-model
         * payload in its low 8 bytes and zero-filled slot padding. */
        for (size_t byte = 0; byte < half; byte++)
            dst[i * half + byte] = byte < 8 ? (uint8_t)(bits >> (byte * 8)) : 0;
    }
    return true;
fail:
    c->lex.token_pos = save;
    return false;
}

