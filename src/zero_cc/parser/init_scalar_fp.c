/* Scalar floating-point constant initializer expressions. */
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/init_common.h"

/* Evaluate a floating-point constant initializer (literal, char literal,
 * unary plus/minus, parenthesized, binary add/sub/mul/div - e.g.
 * `+1.0/0.0`, `1.0/0.0 - 1.0/0.0` (c-torture execute/ieee/fp-cmp-1,
 * mzero2)).  Advances token_pos past the consumed expression. */
double zc_eval_const_fp_additive(ZeroCCCompiler *c);
static double zc_eval_const_fp_conditional(ZeroCCCompiler *c);

/* Precedence for the signed int subset of arithmetic constant initializers.
 * Zero is a token outside that grammar. */
static int zc_fp_int_precedence(ZeroCCTokType op) {
    switch (op) {
    case TK_LOGOR: return 1;
    case TK_LOGAND: return 2;
    case TK_PIPE: return 3;
    case TK_CARET: return 4;
    case TK_AMP: return 5;
    case TK_EQ: case TK_NE: return 6;
    case TK_LT: case TK_LE: case TK_GT: case TK_GE: return 7;
    case TK_SHL: case TK_SHR: return 8;
    case TK_PLUS: case TK_MINUS: return 9;
    case TK_STAR: case TK_SLASH: case TK_PERCENT: return 10;
    default: return 0;
    }
}

static bool zc_fp_int_binary(ZeroCCTokType op, int64_t a, int64_t b, int64_t *out) {
    /* Inputs fit in int32_t, so arithmetic here cannot overflow the host. */
    switch (op) {
    case TK_PLUS: *out = a + b; break;
    case TK_MINUS: *out = a - b; break;
    case TK_STAR: *out = a * b; break;
    case TK_SLASH: if (!b) return false; *out = a / b; break;
    case TK_PERCENT: if (!b || (a == INT32_MIN && b == -1)) return false; *out = a % b; break;
    case TK_SHL: if (a < 0 || b < 0 || b >= 32) return false; *out = a << b; break;
    case TK_SHR: if (b < 0 || b >= 32) return false; *out = a >> b; break;
    case TK_AMP: *out = a & b; break;
    case TK_PIPE: *out = a | b; break;
    case TK_CARET: *out = a ^ b; break;
    case TK_EQ: *out = a == b; break;
    case TK_NE: *out = a != b; break;
    case TK_LT: *out = a < b; break;
    case TK_LE: *out = a <= b; break;
    case TK_GT: *out = a > b; break;
    case TK_GE: *out = a >= b; break;
    case TK_LOGAND: *out = a && b; break;
    case TK_LOGOR: *out = a || b; break;
    default: return false;
    }
    return *out >= INT32_MIN && *out <= INT32_MAX;
}

static bool zc_fp_int_expr(ZeroCCCompiler *c, size_t *pos, int min_prec,
                           unsigned depth, bool evaluate, int64_t *out) {
    if (*pos >= c->lex.token_count || depth > 128) return false;
    const ZeroCCToken *t = &c->lex.tokens[(*pos)++];
    int64_t v = 0;
    switch (t->type) {
    case TK_NUM:
        if (t->int_suffix || t->num_val < 0 || t->num_val > INT32_MAX) return false;
        v = t->num_val;
        break;
    case TK_CHAR_LIT:
        if (t->int_suffix & 1) return false;
        v = t->num_val;
        break;
    case TK_TRUE: v = 1; break;
    case TK_FALSE: break;
    case TK_IDENT: {
        const ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, t->str_val);
        if (!ec) return false;
        v = ec->value;
        break;
    }
    case TK_LPAREN:
        if (!zc_fp_int_expr(c, pos, 0, depth + 1, evaluate, &v) ||
            *pos >= c->lex.token_count || c->lex.tokens[(*pos)++].type != TK_RPAREN) return false;
        break;
    case TK_PLUS: case TK_MINUS: case TK_TILDE: case TK_BANG:
        if (!zc_fp_int_expr(c, pos, 11, depth + 1, evaluate, &v)) return false;
        if (t->type == TK_MINUS) v = -v;
        else if (t->type == TK_TILDE) v = ~v;
        else if (t->type == TK_BANG) v = !v;
        break;
    default: return false;
    }
    if (v < INT32_MIN || v > INT32_MAX) return false;
    while (*pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        int prec = zc_fp_int_precedence(op);
        if (!prec || prec < min_prec) break;
        (*pos)++;
        int64_t r;
        bool rhs = evaluate && !(op == TK_LOGAND && !v) && !(op == TK_LOGOR && v);
        if (!zc_fp_int_expr(c, pos, prec + 1, depth + 1, rhs, &r) ||
            (evaluate && !zc_fp_int_binary(op, v, r, &v))) return false;
    }
    if (!min_prec && *pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_QUESTION) {
        (*pos)++;
        int64_t yes = v, no;
        if ((c->lex.tokens[*pos].type != TK_COLON &&
             !zc_fp_int_expr(c, pos, 0, depth + 1, evaluate && v, &yes)) ||
            *pos >= c->lex.token_count || c->lex.tokens[(*pos)++].type != TK_COLON ||
            !zc_fp_int_expr(c, pos, 0, depth + 1, evaluate && !v, &no)) return false;
        v = v ? yes : no;
    }
    *out = evaluate ? v : 0;
    return true;
}

/* Probe without moving the floating parser. Only consume a complete signed
 * int expression; leave other types and existing IEEE constants to it. */
static bool zc_try_integer_fp_initializer(ZeroCCCompiler *c, double *out) {
    size_t pos = c->lex.token_pos;
    int64_t value;
    if (!zc_fp_int_expr(c, &pos, 0, 0, true, &value) || pos >= c->lex.token_count) return false;
    ZeroCCTokType end = c->lex.tokens[pos].type;
    if (end != TK_COMMA && end != TK_RBRACE && end != TK_SEMI &&
        end != TK_RPAREN && end != TK_EOF) return false;
    c->lex.token_pos = pos;
    *out = (double)value;
    return true;
}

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
            v = zc_eval_const_fp_conditional(c);
        } else {
            c->lex.token_pos++;
            if (!zc_try_integer_fp_initializer(c, &v)) v = zc_eval_const_fp_conditional(c);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
        }
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_FLOAT) {
        v = c->lex.tokens[c->lex.token_pos].float_val;
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
        /* A negative literal value is a wrapped unsigned 64-bit constant. */
        v = (double)(uint64_t)c->lex.tokens[c->lex.token_pos].num_val;
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_CHAR_LIT) {
        v = (double)c->lex.tokens[c->lex.token_pos].num_val;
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
static double zc_eval_const_fp_comparison(ZeroCCCompiler *c) {
    double v = zc_eval_const_fp_additive(c);
    while (c->lex.token_pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        if (op != TK_LT && op != TK_GT && op != TK_LE && op != TK_GE && op != TK_EQ && op != TK_NE)
            break;
        c->lex.token_pos++;
        double r = zc_eval_const_fp_additive(c);
        v = op == TK_LT ? v < r : op == TK_GT ? v > r : op == TK_LE ? v <= r :
            op == TK_GE ? v >= r : op == TK_EQ ? v == r : v != r;
    }
    return v;
}

/* `a ? b : c` and `a ?: c` around the arithmetic above. */
static double zc_eval_const_fp_conditional(ZeroCCCompiler *c) {
    double v = zc_eval_const_fp_comparison(c);
    if (c->lex.token_pos >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos].type != TK_QUESTION) return v;
    c->lex.token_pos++;
    double yes = c->lex.tokens[c->lex.token_pos].type == TK_COLON ? v : zc_eval_const_fp_conditional(c);
    if (c->lex.tokens[c->lex.token_pos].type == TK_COLON) c->lex.token_pos++;
    double no = zc_eval_const_fp_conditional(c);
    return v != 0 ? yes : no;
}

double zero_cc_eval_const_expr_float(ZeroCCCompiler *c) {
    double v;
    return zc_try_integer_fp_initializer(c, &v) ? v : zc_eval_const_fp_conditional(c);
}
