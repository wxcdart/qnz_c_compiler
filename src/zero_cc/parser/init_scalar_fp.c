/* Scalar floating-point constant initializer expressions. */
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/init_common.h"

/* Evaluate a floating-point constant initializer (literal, char literal,
 * unary plus/minus, parenthesized, binary add/sub/mul/div - e.g.
 * `+1.0/0.0`, `1.0/0.0 - 1.0/0.0` (c-torture execute/ieee/fp-cmp-1,
 * mzero2)).  Advances token_pos past the consumed expression. */
double zc_eval_const_fp_additive(ZeroCCCompiler *c);

/* IEEE-754 exact negation = flip bit 63.  `v *= -1.0` is NOT equivalent
 * for NaN: on x86-64 `mulsd` clears the sign bit of a NaN result, so a
 * constant like `-__builtin_nan("")` lost its sign (c-torture
 * execute/ieee/copysign1/2 compare copysign's bit-surgery result against
 * the table with memcmp).  Sign-flip is exact for every class (±0,
 * ±inf, ±NaN). */
double zc_fp_negate(double v) {
    uint64_t b;
    memcpy(&b, &v, sizeof(b));
    b ^= 0x8000000000000000ULL;
    memcpy(&v, &b, sizeof(v));
    return v;
}
double zc_eval_const_fp_primary(ZeroCCCompiler *c) {
    double v = 0.0;
    double sign = 1.0;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS || c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_MINUS) sign = -sign;
        c->lex.token_pos++;
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        if (c->lex.token_pos + 1 < c->lex.token_count &&
            zero_cc_tok_is_type_start(c, c->lex.token_pos + 1)) {
            /* Cast prefix: `(type) operand` - skip the cast type and
             * evaluate the operand (Sprint 68: pr83222 `1 + (double) a`). */
            c->lex.token_pos++;
            zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_STAR) c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            v = zc_eval_const_fp_additive(c);
        } else {
            c->lex.token_pos++;
            v = zc_eval_const_fp_additive(c);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
        }
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_FLOAT) {
        v = c->lex.tokens[c->lex.token_pos].float_val;
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
        v = (double)c->lex.tokens[c->lex.token_pos].num_val;
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_CHAR_LIT) {
        v = (double)(int)c->lex.tokens[c->lex.token_pos].num_val;
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        /* FP special constants (Sprint 70, c-torture ieee/copysign1/2):
         * __builtin_inf() / __builtin_inff() -> +/-INFINITY, __builtin_nan(s)
         * / __builtin_nanf(s) -> quiet NaN. The string argument (when
         * present) is consumed and ignored; the call parens are optional
         * in the constant context. */
        const char *nm = c->lex.tokens[c->lex.token_pos].str_val;
        const ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, nm);
        if (strcmp(nm, "__builtin_inf") == 0 || strcmp(nm, "__builtin_inff") == 0 ||
            strcmp(nm, "__builtin_infl") == 0 ||
            strcmp(nm, "__builtin_nan") == 0 || strcmp(nm, "__builtin_nanf") == 0 ||
            strcmp(nm, "__builtin_nanl") == 0) {
            bool is_nan = (strcmp(nm, "__builtin_nan") == 0 ||
                           strcmp(nm, "__builtin_nanf") == 0 ||
                           strcmp(nm, "__builtin_nanl") == 0);
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                int pd = 1;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && pd > 0) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pd++;
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pd--;
                    c->lex.token_pos++;
                }
            }
            uint64_t fpbits = is_nan ? 0x7FF8000000000000ULL : 0x7FF0000000000000ULL;
            memcpy(&v, &fpbits, sizeof(v));
        } else if (c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN) {
            ZeroCCFunction *fn = zero_cc_find_function(c, nm);
            if (fn && fn->is_constexpr) {
                ZCConstVal cv = zero_cc_eval_const_expr_val(c);
                v = (cv.kind == ZC_CV_INT) ? (double)cv.i : cv.r;
            }
        } else if (ec) {
            v = (double)ec->value;
            c->lex.token_pos++;
        } else {
            /* Earlier global's value: `double d = (double) a;` where
             * `const char a = 0x42;` (Sprint 68). */
            bool g_is_f = false;
            int64_t g_i = 0;
            double g_d = 0.0;
            if (zc_const_global_scalar(c, c->lex.tokens[c->lex.token_pos].str_val, &g_is_f, &g_i, &g_d)) {
                v = g_is_f ? g_d : (double)g_i;
                c->lex.token_pos++;
            }
        }
    }
    if (sign < 0.0) v = zc_fp_negate(v);
    return v;
}

double zc_eval_const_fp_multiplicative(ZeroCCCompiler *c) {
    double v = zc_eval_const_fp_primary(c);
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_STAR || c->lex.tokens[c->lex.token_pos].type == TK_SLASH)) {
        bool div = (c->lex.tokens[c->lex.token_pos].type == TK_SLASH);
        c->lex.token_pos++;
        double r = zc_eval_const_fp_primary(c);
        if (div) v = v / r; else v = v * r;
    }
    return v;
}
double zc_eval_const_fp_additive(ZeroCCCompiler *c) {
    double v = zc_eval_const_fp_multiplicative(c);
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS || c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        bool sub = (c->lex.tokens[c->lex.token_pos].type == TK_MINUS);
        c->lex.token_pos++;
        double r = zc_eval_const_fp_multiplicative(c);
        if (sub) v = v - r; else v = v + r;
    }
    return v;
}
double zero_cc_eval_const_expr_float(ZeroCCCompiler *c) {
    return zc_eval_const_fp_additive(c);
}
