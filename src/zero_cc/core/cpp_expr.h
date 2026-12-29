#ifndef ZERO_CC_CORE_CPP_EXPR_H
#define ZERO_CC_CORE_CPP_EXPR_H

#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* Preprocessor #if expression evaluator (C99 6.10.1).
 *
 * Signed operands act as intmax_t and unsigned ones as uintmax_t; a value
 * carries which it is, and the usual conversions make a mix unsigned. Bits
 * are computed in uint64_t so signed overflow wraps instead of being
 * undefined here.
 */
typedef struct { uint64_t v; bool u; } ZeroCCPPValue;

/* The evaluator walks `&cursor.p`; `p` stays first so a character constant
 * can reach the target's plain-char signedness from it. */
typedef struct { const char *p; bool char_unsigned, wchar_unsigned; } ZeroCCPPCursor;

static inline ZeroCCPPValue zero_cc_pp_int(uint64_t v) { return (ZeroCCPPValue){v, false}; }

static inline bool zero_cc_pp_less(ZeroCCPPValue a, ZeroCCPPValue b) {
    return (a.u || b.u) ? a.v < b.v : (int64_t)a.v < (int64_t)b.v;
}

static inline ZeroCCPPValue zero_cc_pp_divide(ZeroCCPPValue a, ZeroCCPPValue b, bool rem) {
    ZeroCCPPValue r = {0, a.u || b.u};
    if (b.v == 0) return r;
    if (r.u) r.v = rem ? a.v % b.v : a.v / b.v;
    else if (b.v == UINT64_MAX) r.v = rem ? 0 : 0 - a.v; /* INT64_MIN / -1 */
    else r.v = (uint64_t)(rem ? (int64_t)a.v % (int64_t)b.v : (int64_t)a.v / (int64_t)b.v);
    return r;
}

static inline void zero_cc_cpp_skip_expr_ws(const char **p) {
    while (**p) {
        if (isspace((unsigned char)**p)) {
            (*p)++;
        } else if (**p == '/' && (*p)[1] == '/') {
            *p += 2;
            while (**p && **p != '\n') (*p)++;
        } else if (**p == '/' && (*p)[1] == '*') {
            *p += 2;
            while (**p && !(**p == '*' && (*p)[1] == '/')) (*p)++;
            if (**p) *p += 2;
        } else {
            break;
        }
    }
}

static inline ZeroCCPPValue zero_cc_cpp_eval_comma(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_ternary(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_lor(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_land(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_bor(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_bxor(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_band(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_eq(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_rel(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_shift(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_add(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_mul(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_unary(const char **p);
static inline ZeroCCPPValue zero_cc_cpp_eval_primary(const char **p);

static inline ZeroCCPPValue zero_cc_cpp_eval_primary(const char **p) {
    zero_cc_cpp_skip_expr_ws(p);
    if (!**p) return zero_cc_pp_int(0);

    if (**p == '(') {
        (*p)++;
        ZeroCCPPValue val = zero_cc_cpp_eval_comma(p);
        zero_cc_cpp_skip_expr_ws(p);
        if (**p == ')') (*p)++;
        return val;
    }

    /* Character constant: 'x', '\n', L'x', etc. */
    bool is_wide_char = false;
    char prefix = 0;
    if ((**p == 'L' || **p == 'u' || **p == 'U') && (*p)[1] == '\'') {
        is_wide_char = true;
        prefix = **p;
        (*p)++;
    }
    if (**p == '\'') {
        (*p)++;
        uint64_t val = 0;
        int chars = 0;
        while (**p && **p != '\'') {
            int ch = 0;
            if (**p == '\\') {
                (*p)++;
                char esc = 0;
                if (!zero_cc_handle_escape(p, NULL, &esc, &ch)) {
                    ch = (unsigned char)(**p);
                }
                if (**p) (*p)++;
            } else {
                ch = (unsigned char)(**p);
                (*p)++;
            }
            chars++;
            if (is_wide_char) {
                val = ch;
            } else {
                val = (val << 8) | (ch & 0xFF);
            }
        }
        if (**p == '\'') (*p)++;
        /* A plain constant is an int; one character has plain char's sign.
         * char16_t and char32_t are unsigned. */
        /* As GCC does, a constant of an unsigned plain char or wchar_t type
         * is unsigned here even though C would promote it to int. */
        const ZeroCCPPCursor *target = (const void *)p;
        bool is_unsigned = prefix == 'u' || prefix == 'U' || (prefix == 'L' && target->wchar_unsigned) ||
                           (!is_wide_char && chars == 1 && target->char_unsigned);
        if (!is_unsigned) val = (uint64_t)(int64_t)(!is_wide_char && chars == 1 ? (int8_t)val : (int32_t)val);
        return (ZeroCCPPValue){val, is_unsigned};
    }

    /* Integer literal */
    if (isdigit((unsigned char)**p)) {
        char *end = NULL;
        int base = 10;
        if (**p == '0' && ((*p)[1] == 'x' || (*p)[1] == 'X')) {
            base = 16;
            *p += 2;
        } else if (**p == '0' && ((*p)[1] == 'b' || (*p)[1] == 'B')) {
            base = 2;
            *p += 2;
        } else if (**p == '0' && isdigit((unsigned char)(*p)[1])) {
            base = 8;
        }
        uint64_t val = strtoull(*p, &end, base);
        bool is_unsigned = val > INT64_MAX;
        if (end && end != *p) {
            *p = end;
            while (**p == 'u' || **p == 'U' || **p == 'l' || **p == 'L') {
                is_unsigned |= **p == 'u' || **p == 'U';
                (*p)++;
            }
        }
        return (ZeroCCPPValue){val, is_unsigned};
    }

    /* Identifier: remaining identifiers in preprocessor expressions evaluate to 0 */
    if (isalpha((unsigned char)**p) || **p == '_') {
        char id[128];
        size_t l = 0;
        while (**p && (isalnum((unsigned char)**p) || **p == '_')) {
            if (l + 1 < sizeof(id)) id[l++] = **p;
            (*p)++;
        }
        id[l] = '\0';
        return zero_cc_pp_int(strcmp(id, "true") == 0);
    }

    /* Skip unexpected char */
    (*p)++;
    return zero_cc_pp_int(0);
}

static inline ZeroCCPPValue zero_cc_cpp_eval_unary(const char **p) {
    zero_cc_cpp_skip_expr_ws(p);
    char op = **p;
    if (op != '+' && op != '-' && op != '~' && op != '!') return zero_cc_cpp_eval_primary(p);
    (*p)++;
    ZeroCCPPValue v = zero_cc_cpp_eval_unary(p);
    if (op == '-') v.v = 0 - v.v;
    else if (op == '~') v.v = ~v.v;
    else if (op == '!') v = zero_cc_pp_int(!v.v);
    return v;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_mul(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_unary(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        char op = **p;
        if ((op != '*' && op != '/' && op != '%') || (*p)[1] == '=') break;
        if (op == '/' && ((*p)[1] == '/' || (*p)[1] == '*')) break;
        (*p)++;
        ZeroCCPPValue right = zero_cc_cpp_eval_unary(p);
        if (op == '*') left = (ZeroCCPPValue){left.v * right.v, left.u || right.u};
        else left = zero_cc_pp_divide(left, right, op == '%');
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_add(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_mul(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        char op = **p;
        if ((op != '+' && op != '-') || (*p)[1] == op || (*p)[1] == '=' || (op == '-' && (*p)[1] == '>')) break;
        (*p)++;
        ZeroCCPPValue right = zero_cc_cpp_eval_mul(p);
        left.v = op == '+' ? left.v + right.v : left.v - right.v;
        left.u |= right.u;
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_shift(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_add(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        char op = **p;
        if ((op != '<' && op != '>') || (*p)[1] != op) break;
        *p += 2;
        ZeroCCPPValue right = zero_cc_cpp_eval_add(p);
        /* The result has the left operand's type. */
        bool negative = !left.u && (int64_t)left.v < 0;
        if (op == '<') left.v = right.v < 64 ? left.v << right.v : 0;
        else if (right.v >= 64) left.v = negative ? UINT64_MAX : 0;
        else left.v = negative ? ~(~left.v >> right.v) : left.v >> right.v;
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_rel(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_shift(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        char op = **p;
        if ((op != '<' && op != '>') || (*p)[1] == op) break;
        bool or_equal = (*p)[1] == '=';
        *p += or_equal ? 2 : 1;
        ZeroCCPPValue right = zero_cc_cpp_eval_shift(p);
        ZeroCCPPValue a = op == '<' ? left : right, b = op == '<' ? right : left;
        left = zero_cc_pp_int(or_equal ? !zero_cc_pp_less(b, a) : zero_cc_pp_less(a, b));
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_eq(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_rel(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        char op = **p;
        if ((op != '=' && op != '!') || (*p)[1] != '=') break;
        *p += 2;
        ZeroCCPPValue right = zero_cc_cpp_eval_rel(p);
        left = zero_cc_pp_int((left.v == right.v) == (op == '='));
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_band(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_eq(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != '&' || (*p)[1] == '&') break;
        (*p)++;
        ZeroCCPPValue right = zero_cc_cpp_eval_eq(p);
        left = (ZeroCCPPValue){left.v & right.v, left.u || right.u};
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_bxor(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_band(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != '^') break;
        (*p)++;
        ZeroCCPPValue right = zero_cc_cpp_eval_band(p);
        left = (ZeroCCPPValue){left.v ^ right.v, left.u || right.u};
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_bor(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_bxor(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != '|' || (*p)[1] == '|') break;
        (*p)++;
        ZeroCCPPValue right = zero_cc_cpp_eval_bxor(p);
        left = (ZeroCCPPValue){left.v | right.v, left.u || right.u};
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_land(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_bor(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != '&' || (*p)[1] != '&') break;
        *p += 2;
        ZeroCCPPValue right = zero_cc_cpp_eval_bor(p);
        left = zero_cc_pp_int(left.v && right.v);
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_lor(const char **p) {
    ZeroCCPPValue left = zero_cc_cpp_eval_land(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != '|' || (*p)[1] != '|') break;
        *p += 2;
        ZeroCCPPValue right = zero_cc_cpp_eval_land(p);
        left = zero_cc_pp_int(left.v || right.v);
    }
    return left;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_ternary(const char **p) {
    ZeroCCPPValue cond = zero_cc_cpp_eval_lor(p);
    zero_cc_cpp_skip_expr_ws(p);
    if (**p != '?') return cond;
    (*p)++;
    ZeroCCPPValue then_val = zero_cc_cpp_eval_comma(p);
    zero_cc_cpp_skip_expr_ws(p);
    ZeroCCPPValue else_val = zero_cc_pp_int(0);
    if (**p == ':') {
        (*p)++;
        else_val = zero_cc_cpp_eval_ternary(p);
    }
    ZeroCCPPValue out = cond.v ? then_val : else_val;
    out.u = then_val.u || else_val.u;
    return out;
}

static inline ZeroCCPPValue zero_cc_cpp_eval_comma(const char **p) {
    ZeroCCPPValue val = zero_cc_cpp_eval_ternary(p);
    while (1) {
        zero_cc_cpp_skip_expr_ws(p);
        if (**p != ',') break;
        (*p)++;
        val = zero_cc_cpp_eval_ternary(p);
    }
    return val;
}

#endif /* ZERO_CC_CORE_CPP_EXPR_H */
