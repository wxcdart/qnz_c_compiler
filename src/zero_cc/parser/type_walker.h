#ifndef ZERO_CC_PARSER_TYPE_WALKER_H
#define ZERO_CC_PARSER_TYPE_WALKER_H

#include "zero_cc/types/type_info.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/types/types.h"
#include "zero_cc/types/registry.h"
#include "zero_cc/types/global_vars.h"

/* Unevaluated-expression type walker: computes the type of an
 * expression without emitting code (sizeof/_Alignof/typeof operands,
 * _Generic selection, VLA dimensions). Split out of type_parser.h
 * (Sprint 778, SIZ001); included by type_parser.h after the type-name
 * parser declarations below, which the walker calls back into. */
int64_t eval_sizeof(ZeroCCCompiler *c, size_t *pos);
int64_t eval_alignof(ZeroCCCompiler *c, size_t *pos);
bool zero_cc_tok_is_type_start(ZeroCCCompiler *c, size_t pos);
static inline ZeroCCType zero_cc_type_of_equality(ZeroCCCompiler *c, size_t *pos);
void zc_complete_array_from_init(ZeroCCCompiler *c, ZeroCCType *type, size_t brace_pos);
static inline ZeroCCType zero_cc_type_of_relational(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zero_cc_type_of_shift(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zc_type_arithmetic_result(ZeroCCType a, ZeroCCType b);
static inline ZeroCCType zero_cc_type_of_additive(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zero_cc_type_of_multiplicative(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zero_cc_type_of_unary(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zero_cc_type_of_primary(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zero_cc_type_find_member(ZeroCCCompiler *c, ZeroCCType base, size_t member_pos);
static inline ZeroCCType zero_cc_parse_type_name_at_pos(ZeroCCCompiler *c, size_t *pos);
static inline ZeroCCType zc_parse_struct_or_union_spec(ZeroCCCompiler *c, size_t *pos, ZeroCCTokType kw);
static inline ZeroCCType zc_parse_enum_spec(ZeroCCCompiler *c, size_t *pos);
static inline bool zero_cc_generic_select_span(ZeroCCCompiler *c, size_t *pos,
                                               size_t *out_sel_pos, size_t *out_end_pos);
static inline ZeroCCType zc_type_from_function(const ZeroCCFunction *fn);

/* C11 6.3.1.1p2: a bit-field operand becomes int when int holds all its
 * values, else unsigned int; wider bit-fields keep their declared type. */
static inline ZeroCCType zc_type_promote_bitfield(ZeroCCType t) {
    if (!t.is_bitfield || !t.promote_width || t.promote_width > 32) return t;
    if (t.promote_width == 32 && zero_cc_type_is_unsigned(&t)) return zero_cc_type_uint32();
    return zero_cc_type_int();
}

static inline bool zc_type_span_literal_zero(ZeroCCCompiler *c, size_t first, size_t end)
{
    while (end > first + 2 && c->lex.tokens[first].type == TK_LPAREN &&
           c->lex.tokens[end - 1].type == TK_RPAREN) {
        first++;
        end--;
    }
    return end == first + 1 && c->lex.tokens[first].type == TK_NUM &&
           c->lex.tokens[first].num_val == 0 && !(c->lex.tokens[first].int_suffix & 8);
}

static inline ZeroCCType zero_cc_type_of_equality(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType left = zero_cc_type_of_relational(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_EQ || op == TK_NE) {
            (*pos)++;
            zero_cc_type_of_relational(c, pos);
            left = zero_cc_type_int(); /* comparison yields int */
        } else {
            break;
        }
    }
    /* Sprint 981: bitwise/logical levels were missing from the walker,
     * so `sizeof (a & b)` / `sizeof (a && b)` left the operator
     * unconsumed and the caller reported a parse error on valid code.
     * Bitwise yields the usual-arithmetic result; logical yields int. */
    while (*pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op != TK_AMP && op != TK_PIPE && op != TK_CARET &&
            op != TK_LOGAND && op != TK_LOGOR) break;
        (*pos)++;
        ZeroCCType right = zero_cc_type_of_relational(c, pos);
        while (*pos < c->lex.token_count &&
               (c->lex.tokens[*pos].type == TK_EQ ||
                c->lex.tokens[*pos].type == TK_NE)) {
            (*pos)++;
            zero_cc_type_of_relational(c, pos);
            right = zero_cc_type_int();
        }
        if (op == TK_LOGAND || op == TK_LOGOR) left = zero_cc_type_int();
        else if (left.size > 8 || right.size > 8)
            left = left.size >= right.size ? left : right;
        else left = zc_type_arithmetic_result(left, right);
    }
    /* C99 6.5.15: conditional expression in a type context
     * (`sizeof ((c ? a : b).c)`).  Both operands must be compatible;
     * the result type is that of the (struct/union) operands. */
    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_QUESTION) {
        size_t t_start = ++(*pos);
        /* GNU `a ?: b`: the condition is also the first arm. */
        ZeroCCType t = c->lex.tokens[*pos].type == TK_COLON ? left : zero_cc_type_of_equality(c, pos);
        size_t t_end = *pos;
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COLON) (*pos)++;
        size_t f_start = *pos;
        ZeroCCType f = zero_cc_type_of_equality(c, pos);
        t = zc_type_promote_bitfield(t);
        f = zc_type_promote_bitfield(f);
        /* C11 6.3.2.1p3: an array operand is a pointer to its element. */
        if (t.tag == TYPE_ARRAY && t.base) t = zero_cc_type_ptr(t.base);
        if (f.tag == TYPE_ARRAY && f.base) f = zero_cc_type_ptr(f.base);
        if (f.tag == TYPE_PTR && zc_type_span_literal_zero(c, t_start, t_end)) {
            left = f;
        } else if (t.tag == TYPE_PTR && zc_type_span_literal_zero(c, f_start, *pos)) {
            left = t;
        } else if ((t.tag == TYPE_STRUCT && f.tag == TYPE_STRUCT) ||
            (t.tag == TYPE_UNION && f.tag == TYPE_UNION)) {
            left = t;
        } else if (t.tag == f.tag && t.long_rank == f.long_rank && t.is_long_double == f.is_long_double && t.is_complex == f.is_complex &&
            !(zero_cc_type_is_arithmetic(&t) && !zero_cc_type_is_vector(&t) && t.size < 4)) left = t;
        /* C11 6.5.15p5: arithmetic arms convert, so narrow ones promote
         * even when both have the same type. */
        else if (zero_cc_type_is_arithmetic(&t) || zero_cc_type_is_arithmetic(&f) || t.is_complex || f.is_complex)
            left = zc_type_arithmetic_result(t, f);
        else left = zero_cc_type_int();
        left = zero_cc_type_strip_qualifiers(left);
        left.is_bitfield = false; /* conditional result is a value */
    }
    /* Assignment in a type context (`sizeof ((p = b)[0])`): the result
     * type is the (unqualified) type of the left operand (C99 6.5.16);
     * consume the right operand so postfix suffixes stay reachable. */
    if (*pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_ASSIGN || op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
            op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN || op == TK_MOD_ASSIGN ||
            op == TK_AND_ASSIGN || op == TK_OR_ASSIGN || op == TK_XOR_ASSIGN ||
            op == TK_SHL_ASSIGN || op == TK_SHR_ASSIGN) {
            (*pos)++;
            zero_cc_type_of_equality(c, pos);
            left = zero_cc_type_strip_qualifiers(left);
            left.is_bitfield = false; /* assignment result is a value */
        }
    }
    return left;
}

/* Use only where a comma is an operator, not a list separator. Without a
 * comma the original operand type (including qualifiers) must survive. */
static inline ZeroCCType zero_cc_type_of_comma(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType ty = zero_cc_type_of_equality(c, pos);
    if (*pos >= c->lex.token_count || c->lex.tokens[*pos].type != TK_COMMA) return ty;
    do {
        (*pos)++;
        ty = zero_cc_type_of_equality(c, pos);
    } while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA);
    /* The right operand undergoes value conversions; no operand is evaluated. */
    if (ty.tag == TYPE_ARRAY && ty.base) {
        ty = zero_cc_type_normalize_array_qualifiers(ty);
        return zero_cc_type_ptr(ty.base);
    }
    return zero_cc_type_strip_qualifiers(zero_cc_type_adjust_function_param(ty));
}

static inline ZeroCCType zero_cc_type_of_relational(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType left = zero_cc_type_of_shift(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_LT || op == TK_GT || op == TK_LE || op == TK_GE) {
            (*pos)++;
            zero_cc_type_of_shift(c, pos);
            left = zero_cc_type_int();
        } else {
            break;
        }
    }
    return left;
}

/* Sprint 981: shift level (C99 6.5.7) was missing, so `sizeof (a << 1)`
 * was a parse error. The result is the promoted left operand type. */
static inline ZeroCCType zero_cc_type_of_shift(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType left = zero_cc_type_of_additive(c, pos);
    while (*pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op != TK_SHL && op != TK_SHR) break;
        (*pos)++;
        zero_cc_type_of_additive(c, pos);
        left = zc_type_promote_bitfield(zero_cc_type_strip_qualifiers(left));
        left.is_bitfield = false;
        if (left.size < 4) left = zero_cc_type_int();
    }
    return left;
}

/* The unevaluated-expression walker needs the complex domain and
 * component width, even though it never emits complex arithmetic. */
static inline ZeroCCType zc_type_complex_arithmetic(ZeroCCType a, ZeroCCType b) {
    const ZeroCCType *l = a.is_complex ? a.base : &a;
    const ZeroCCType *r = b.is_complex ? b.base : &b;
    if (!zero_cc_type_is_arithmetic(l) || !zero_cc_type_is_arithmetic(r)) return zero_cc_type_int();
    ZeroCCType elem;
    if (l->is_long_double || r->is_long_double) elem = zero_cc_type_long_double();
    else if (l->is_float128 || r->is_float128) elem = zero_cc_type_float128();
    else if (l->tag == TYPE_DOUBLE || r->tag == TYPE_DOUBLE) elem = zero_cc_type_double();
    else if (l->tag == TYPE_FLOAT || r->tag == TYPE_FLOAT) elem = zero_cc_type_float();
    else if (l->size != r->size) elem = l->size > r->size ? *l : *r;
    else elem = zero_cc_type_is_unsigned(l) ? *l : *r;
    return zero_cc_type_complex(&elem);
}

/* Usual arithmetic conversions (unevaluated walker): sizeof(7.5L + 1) is 16. */
static inline ZeroCCType zc_type_arithmetic_result(ZeroCCType a, ZeroCCType b) {
    a = zc_type_promote_bitfield(a);
    b = zc_type_promote_bitfield(b);
    if (a.is_complex || b.is_complex) return zc_type_complex_arithmetic(a, b);
    if (!zero_cc_type_is_arithmetic(&a) || !zero_cc_type_is_arithmetic(&b)) return zero_cc_type_int();
    if (a.is_long_double || b.is_long_double) return zero_cc_type_long_double();
    if (a.is_float128 || b.is_float128) return zero_cc_type_float128();
    if (a.is_decimal || b.is_decimal) return (a.dec_width >= b.dec_width) ? a : b;
    if (a.tag == TYPE_DOUBLE || b.tag == TYPE_DOUBLE) return zero_cc_type_double();
    if (a.tag == TYPE_FLOAT || b.tag == TYPE_FLOAT) return zero_cc_type_float();
    /* The result takes the higher rank among operands of the result width. */
    bool a64 = a.tag == TYPE_INT64 || a.tag == TYPE_UINT64;
    bool b64 = b.tag == TYPE_INT64 || b.tag == TYPE_UINT64;
    ZeroCCType res;
    if (a.tag == TYPE_UINT64 || b.tag == TYPE_UINT64) res = zero_cc_type_uint64();
    else if (a64 || b64) res = zero_cc_type_int64();
    else if (a.tag == TYPE_UINT32 || b.tag == TYPE_UINT32) res = zero_cc_type_uint32();
    else res = zero_cc_type_int();
    res.long_rank = (a64 || b64) ? (a64 && a.long_rank) || (b64 && b.long_rank)
                                 : a.long_rank || b.long_rank;
    return res;
}
static inline ZeroCCType zero_cc_type_of_additive(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType left = zero_cc_type_of_multiplicative(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_PLUS || op == TK_MINUS) {
            (*pos)++;
            ZeroCCType right = zero_cc_type_of_multiplicative(c, pos);
            /* Array operands decay to pointers (C99 6.3.2.1): without
             * this `sizeof (b + 1)` typed as int and a following
             * subscript in `sizeof ((b + 1)[0])` was left unconsumed. */
            if (left.tag == TYPE_ARRAY && left.base) {
                ZeroCCType elem = *left.base;
                left = zero_cc_type_ptr(&elem);
            }
            if (right.tag == TYPE_ARRAY && right.base) {
                ZeroCCType elem = *right.base;
                right = zero_cc_type_ptr(&elem);
            }
            if (left.tag == TYPE_PTR && right.tag == TYPE_PTR) left = zc_target_is_32bit(c) ? zero_cc_type_int() : zero_cc_type_int64(); /* ptrdiff_t */
            else if ((left.tag == TYPE_PTR || right.tag == TYPE_PTR) &&
                     zero_cc_type_is_integer(left.tag == TYPE_PTR ? &right : &left)) {
                if (left.tag != TYPE_PTR) left = right; /* int + ptr */
            } else left = zc_type_arithmetic_result(left, right);
            left = zero_cc_type_strip_qualifiers(left); /* a value */
        } else break;
    }
    return left;
}
static inline ZeroCCType zero_cc_type_of_multiplicative(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCType left = zero_cc_type_of_unary(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_STAR || op == TK_SLASH || op == TK_PERCENT) {
            (*pos)++;
            ZeroCCType right = zero_cc_type_of_unary(c, pos);
            left = zc_type_arithmetic_result(left, right);
        } else break;
    }
    return left;
}

static inline ZeroCCType zero_cc_type_of_unary(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCTokType t = c->lex.tokens[*pos].type;
    /* GNU part operators bind at unary precedence without evaluation here. */
    if (t == TK_IDENT) {
        const char *name = c->lex.tokens[*pos].str_val;
        if (strcmp(name, "__real__") == 0 || strcmp(name, "__real") == 0 ||
            strcmp(name, "__imag__") == 0 || strcmp(name, "__imag") == 0) {
            (*pos)++;
            ZeroCCType operand = zero_cc_type_of_unary(c, pos);
            /* GNU: on a real operand the part has the operand's own type
             * (glibc <tgmath.h> below GCC 8 relies on it). */
            return operand.is_complex && operand.base ? *operand.base : operand;
        }
    }
    if (t == TK_INC || t == TK_DEC || t == TK_PLUS || t == TK_MINUS || t == TK_TILDE) {
        (*pos)++;
        ZeroCCType operand = zero_cc_type_of_unary(c, pos);
        /* C11 6.5.3.3: unary + - ~ apply the integer promotions, so
         * sizeof(~(unsigned char)1) == sizeof(int); ++/-- keep the
         * operand type. Vector/complex operands keep theirs. */
        operand = zero_cc_type_strip_qualifiers(operand);
        if (t != TK_INC && t != TK_DEC) operand = zc_type_promote_bitfield(operand);
        operand.is_bitfield = false; /* promotion: sizeof(+s.a) is valid */
        if (t != TK_INC && t != TK_DEC && !operand.is_complex &&
            !zero_cc_type_is_vector(&operand) &&
            (operand.tag == TYPE_BOOL || operand.tag == TYPE_INT8 ||
             operand.tag == TYPE_UINT8 || operand.tag == TYPE_INT16 ||
             operand.tag == TYPE_UINT16)) {
            return zero_cc_type_int();
        }
        return operand;
    }
    if (t == TK_BANG) {
        (*pos)++;
        zero_cc_type_of_unary(c, pos); /* consume the operand */
        return zero_cc_type_int();
    }
    if (t == TK_SIZEOF) {
        eval_sizeof(c, pos);
        return zc_target_size_type(c);
    }
    if (t == TK_ALIGNOF) {
        eval_alignof(c, pos);
        return zero_cc_type_uint64();
    }
    if (t == TK_STAR) { /* dereference */
        (*pos)++;
        ZeroCCType operand = zero_cc_type_of_unary(c, pos);
        if ((operand.tag == TYPE_PTR || operand.tag == TYPE_ARRAY) && operand.base) {
            return *operand.base;
        }
        return operand;
    }
    if (t == TK_AMP) { /* address-of */
        (*pos)++;
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
            const char *aname = c->lex.tokens[*pos].str_val;
            if (!zero_cc_find_local(c, aname) && !find_global_var(c, aname) &&
                !zero_cc_find_tls(c, aname)) {
                ZeroCCFunction *fn = zero_cc_find_function(c, aname);
                if (fn) {
                    (*pos)++;
                    return zc_type_from_function(fn);
                }
            }
        }
        ZeroCCType operand = zero_cc_type_of_unary(c, pos);
        return zero_cc_type_ptr(&operand);
    }
    return zero_cc_type_of_primary(c, pos);
}

/* Sprint 1393: a decimal constant without `u` past INT_MAX is signed and
 * 64-bit (long on LP64, long long elsewhere), unlike hex or octal. */
static inline uint16_t zc_decimal_width_suffix(ZeroCCCompiler *c, const ZeroCCToken *tok) {
    if (tok->int_nondecimal || (tok->int_suffix & (16 | 8 | 4 | 1)) ||
        tok->num_val <= INT32_MAX || tok->num_val > (int64_t)UINT32_MAX)
        return 0;
    return zc_target_is_32bit(c) ? 4 : 2;
}

static inline ZeroCCType zc_type_integer_literal(ZeroCCCompiler *c, uint8_t suf, int64_t v) {
    bool uns = (suf & 1) != 0;
    ZeroCCType elem;
    if (suf & (16 | 4)) {
        elem = uns ? zero_cc_type_uint64() : zero_cc_type_int64();
        elem.long_rank = (suf & 4) && !zc_target_is_32bit(c);
    } else if (suf & 2) {
        if (zc_target_is_32bit(c)) {
            elem = uns || (v > INT32_MAX && v <= (int64_t)UINT32_MAX) ? zero_cc_type_uint32() : zero_cc_type_int();
            elem.long_rank = true;
        } else elem = uns ? zero_cc_type_uint64() : zero_cc_type_int64();
    } else if (uns) elem = v > (int64_t)0xFFFFFFFF ? zero_cc_type_uint64() : zero_cc_type_uint32();
    else if (v < 0) elem = zero_cc_type_uint64(); /* wrapped 64-bit hex literal */
    else if (v > (int64_t)0xFFFFFFFF) elem = zero_cc_type_int64();
    else if (v > INT32_MAX) elem = zero_cc_type_uint32();
    else elem = zero_cc_type_int();
    return elem;
}

/* Consume one unevaluated subscript after a known array/pointer operand. */
static inline ZeroCCType zc_type_of_subscript(ZeroCCCompiler *c, size_t *pos, ZeroCCType ty) {
    (*pos)++; /* '[' */
    zero_cc_type_of_equality(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) {
        (*pos)++;
        zero_cc_type_of_equality(c, pos);
    }
    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
    if ((ty.tag == TYPE_ARRAY || ty.tag == TYPE_PTR) && ty.base) return *ty.base;
    return ty;
}

/* Locals and globals have the same suffix grammar in the type walker. */
/* A call applied to a function type or function pointer: consume the argument
 * list and give the result type. A function type carries its return type in
 * the type itself; a pointer's base is the return type, which may again be a
 * function pointer (`f()()`). */
static inline ZeroCCType zc_type_builtin_result(ZeroCCCompiler *c, const char *name) {
    ZeroCCType ret = zero_cc_type_int();
    if (strncmp(name, "__builtin_", 10) != 0) return ret;
    Arena *scratch = arena_create(1024);
    if (!scratch) return ret;
    const TypeInfo *ti = type_builtin_libc_return(scratch, name, zc_long_double_is_double(c),
                                                  c->is_win64_abi);
    if (ti) ret = typeinfo_to_zero_cc_type(ti);
    arena_destroy(scratch);
    /* Two things TypeInfo does not carry: the target's plain-char
     * signedness, and `long` rank where long is 32 bits wide. */
    if (ret.tag == TYPE_PTR && ret.base && ret.base->is_plain_char) {
        ZeroCCType ch = zero_cc_type_plain_char(c);
        ret = zero_cc_type_ptr(&ch);
    }
    const ZcBuiltinLibm *m = zc_builtin_libm(name + 10, NULL);
    if (m && m->sig[0] == 'l' && ret.tag == TYPE_INT32) ret.long_rank = true;
    return ret;
}

static inline ZeroCCType zc_type_call_result(ZeroCCCompiler *c, size_t *pos, ZeroCCType ty) {
    int depth = 0;
    while (*pos < c->lex.token_count) {
        ZeroCCTokType at = c->lex.tokens[(*pos)++].type;
        if (at == TK_LPAREN) depth++;
        else if (at == TK_RPAREN && --depth == 0) break;
    }
    if (ty.is_func_ptr && ty.base) ty = *ty.base;
    else ty.is_func_ptr = false;
    ty.is_func = false;
    return ty;
}

static inline ZeroCCType zc_type_symbol_postfix(ZeroCCCompiler *c, size_t *pos, ZeroCCType ty) {
    while (true) {
        ZeroCCTokType mt = c->lex.tokens[*pos].type;
        if (mt == TK_LPAREN && (ty.is_func || ty.is_func_ptr)) {
            ty = zc_type_call_result(c, pos, ty);
            continue;
        }
        if (mt == TK_INC || mt == TK_DEC) {
            (*pos)++;
            continue;
        }
        if (mt == TK_DOT || mt == TK_ARROW) {
            (*pos)++;
            if (c->lex.tokens[*pos].type == TK_IDENT) {
                ty = zero_cc_type_find_member(c, ty, (*pos)++);
            }
            continue;
        }
        if (mt == TK_LBRACKET) { /* array indexing */
            (*pos)++;
            zero_cc_type_of_equality(c, pos); /* consume index */
            if (c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
            if (ty.tag == TYPE_ARRAY && ty.base) {
                ty = *ty.base;
            } else if (ty.tag == TYPE_PTR && ty.base) {
                ty = *ty.base;
            }
            continue;
        }
        break;
    }
    return ty;
}

/* Grouping does not terminate a postfix operand: `(a)[i]`,
 * `((c ? a : b).c)` or `(x)++` keep the suffix inside sizeof. */
static inline ZeroCCType zc_type_of_suffixes(ZeroCCCompiler *c, size_t *pos, ZeroCCType ty) {
    while (*pos < c->lex.token_count) {
        ZeroCCTokType pt = c->lex.tokens[*pos].type;
        if (pt == TK_INC || pt == TK_DEC) { (*pos)++; continue; }
        if (pt == TK_LBRACKET && (ty.tag == TYPE_ARRAY || ty.tag == TYPE_PTR)) {
            ty = zc_type_of_subscript(c, pos, ty);
            continue;
        }
        if (pt == TK_DOT || pt == TK_ARROW) {
            (*pos)++;
            if (c->lex.tokens[*pos].type == TK_IDENT) {
                ty = zero_cc_type_find_member(c, ty, (*pos)++);
            }
            continue;
        }
        if (pt == TK_LPAREN && (ty.is_func || ty.is_func_ptr)) {
            /* `sizeof ((f)(3))`: a call through a parenthesized designator. */
            ty = zc_type_call_result(c, pos, ty);
            continue;
        }
        break;
    }
    return ty;
}

/* The value type of a block whose last item starts at token `last`, typed
 * while the block's own declarations are still in scope. */
static inline void zc_type_of_block_tail(ZeroCCCompiler *c, size_t last, ZeroCCType *value) {
    while (last + 1 < c->lex.token_count && c->lex.tokens[last].type == TK_IDENT &&
           c->lex.tokens[last + 1].type == TK_COLON)
        last += 2; /* `label: expr;` */
    ZeroCCTokType first = c->lex.tokens[last].type;
    if (first == TK_LBRACE || first == TK_RBRACE || first == TK_IF || first == TK_FOR ||
        first == TK_WHILE || first == TK_SWITCH || first == TK_DO || first == TK_RETURN ||
        (first != TK_LPAREN && zero_cc_tok_is_type_start(c, last)))
        return;
    *value = zero_cc_type_of_comma(c, &last);
}

/* The type of `({ ... })`, entered with *pos on the `{`. The block is parsed
 * for its declarations; its locals are never lowered, so their names go. */
static inline ZeroCCType zc_type_of_stmt_expr(ZeroCCCompiler *c, size_t *pos) {
    size_t saved_pos = c->lex.token_pos, entry = c->loc.count;
    ZeroCCType value = zero_cc_type_void();
    ZeroCCASTArena scratch;
    zero_cc_ast_arena_init(&scratch, 64);
    c->lex.token_pos = *pos;
    c->loc.block_value = &value;
    (void)zero_cc_parse_stmt_ast(c, &scratch, c->sem_ctx);
    size_t end = c->lex.token_pos;
    zero_cc_ast_arena_free(&scratch);
    c->lex.token_pos = saved_pos;
    *pos = end; /* after the restore: `pos` may be &c->lex.token_pos */
    for (size_t i = entry; i < c->loc.count; i++) c->loc.syms[i].name[0] = '\0';

    if (c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
    return value;
}

static inline ZeroCCType zero_cc_type_of_primary(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCTokType t = c->lex.tokens[*pos].type;
    if (t == TK_NUM) {
        /* C99 6.4.4.1p6: the suffix (bit0=u, bit1=l, bit2=ll) fixes the
         * literal's type and an unsuffixed constant takes the first type in
         * which its value fits, so sizeof(0x12345678ABCDEF0LLU) is 8, not
         * sizeof(int). */
        uint8_t suf = c->lex.tokens[*pos].int_suffix;
        int64_t v = c->lex.tokens[*pos].num_val;
        bool nondec = c->lex.tokens[*pos].int_nondecimal;
        (*pos)++;
        ZeroCCType elem = zc_type_integer_literal(c, suf, v);
        /* An unsuffixed decimal constant past INT_MAX is signed (64-bit). */
        if (!nondec && !(suf & (16 | 4 | 1)) && (!(suf & 2) || zc_target_is_32bit(c)) && v > INT32_MAX && v <= (int64_t)UINT32_MAX)
            elem = zero_cc_type_int64();
        return suf & 8 ? zero_cc_type_complex(&elem) : elem;
    }
    if (t == TK_FLOAT) {
        uint8_t suf = c->lex.tokens[*pos].int_suffix;
        uint8_t dw = c->lex.tokens[*pos].dec_width;
        (*pos)++;
        if (dw == 32) return zero_cc_type_decimal32();
        if (dw == 64) return zero_cc_type_decimal64();
        if (dw == 128) return zero_cc_type_decimal128();
        if (suf & 8) {
            /* Imaginary element follows f/l: 1.0iL is _Complex long double. */
            ZeroCCType elem = (suf & 1) ? zero_cc_type_float() :
                ((suf & 2) && !zc_long_double_is_double(c)) ? zero_cc_type_long_double() : zero_cc_type_double();
            return zero_cc_type_complex(&elem);
        }
        if (suf & 4) return zero_cc_type_bf16();
        if (suf & 16) return zero_cc_type_half();
        if (suf == 1) return zero_cc_type_float();
        /* Q/q suffix (bit 5) or _Float128 width suffix (bit 7) -> __float128 */
        if (suf & 32) return zero_cc_type_float128();
        if (suf & 128) return zero_cc_type_float128();
        if ((suf & 2) && !zc_long_double_is_double(c)) return zero_cc_type_long_double(); /* l/L */
        return zero_cc_type_double();
    }
    if (t == TK_CHAR_LIT) {
        uint8_t kind = c->lex.tokens[(*pos)++].int_suffix;
        return (kind & 64) ? zero_cc_type_uint8() : (kind & 128) ? zero_cc_type_uint16() :
               (kind & 1) ? zero_cc_type_uint32() : zero_cc_type_int();
    }
    if (t == TK_TRUE || t == TK_FALSE) {
        (*pos)++;
        return zero_cc_type_bool(); /* _Bool */
    }
    if (t == TK_NULLPTR) {
        (*pos)++;
        return zero_cc_type_nullptr();
    }
    if (t == TK_STRING) {
        size_t width = zc_token_string_width(&c->lex.tokens[*pos]);
        size_t slen = zero_cc_token_str_len(&c->lex.tokens[*pos]);
        bool unsigned_units = c->lex.tokens[(*pos)++].int_suffix != 0;
        ZeroCCType elem = width == 2 ? zero_cc_type_uint16() :
            width == 4 ? (unsigned_units ? zero_cc_type_uint32() : zero_cc_type_int()) : zero_cc_type_plain_char(c);
        ZeroCCType ty = zero_cc_type_array(&elem, (ssize_t)(slen / width + 1));
        /* Postfix subscripts on a string literal (`""[__x]` - the glibc
         * ctype.h element-size idiom; c-torture compile/split-path-5):
         * consume the index chain and peel to the element type, exactly
         * like the identifier-primary postfix loop. */
        while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
            (*pos)++;
            zero_cc_type_of_equality(c, pos); /* consume index */
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
            if (ty.tag == TYPE_ARRAY && ty.base) {
                ty = *ty.base;
            }
        }
        return ty;
    }
    /* Type keywords as primary (for sizeof(type)/_Alignof(type)) */
    if (t == TK_STRUCT || t == TK_UNION) {
        return zc_parse_struct_or_union_spec(c, pos, t);
    } else if (t == TK_ENUM) {
        return zc_parse_enum_spec(c, pos);
    }
    if (t == TK_GENERIC) {
        size_t sel_pos = 0, end_pos = 0;
        if (zero_cc_generic_select_span(c, pos, &sel_pos, &end_pos)) {
            ZeroCCType gty = zero_cc_type_of_equality(c, &sel_pos);
            *pos = end_pos;
            return gty;
        }
        return zero_cc_type_int();
    }
    if (t == TK_INT) { (*pos)++; return zero_cc_type_int(); }
    if (t == TK_CHAR) { (*pos)++; return zero_cc_type_plain_char(c); }
    if (t == TK_VOID) { (*pos)++; return zero_cc_type_void(); }
    if (t == TK_FLOAT_KW) { (*pos)++; return zero_cc_type_float(); }
    if (t == TK_DOUBLE_KW) { (*pos)++; return zero_cc_type_double(); }
    if (t == TK_BOOL_KW) { (*pos)++; return zero_cc_type_bool(); }
    if (t == TK_TYPEOF || t == TK_TYPEOF_UNQUAL) {
        return zero_cc_parse_type_name_at_pos(c, pos);
    }
    if (t == TK_SHORT || t == TK_LONG || t == TK_SIGNED || t == TK_UNSIGNED) {
        /* Multi-word types (long long, unsigned long, signed short, ...) */
        return zero_cc_parse_type_name_at_pos(c, pos);
    }
    if (t == TK_ATOMIC) { (*pos)++; if (c->lex.tokens[*pos].type == TK_LPAREN) { (*pos)++; } ZeroCCType ty = zero_cc_type_of_primary(c, pos); if (c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++; ty.is_atomic = true; return ty; }
    if (t == TK_LPAREN) {
        (*pos)++;
        if (c->lex.tokens[*pos].type == TK_LBRACE && c->syms.fn_typedef_base) {
            ZeroCCType value = zc_type_of_stmt_expr(c, pos);
            return zc_type_of_suffixes(c, pos, value);
        }
        /* Could be cast, compound literal, or parenthesized expression */
        if (*pos < c->lex.token_count && zero_cc_tok_is_type_start(c, *pos)) {
            /* Cast: (type) expr, or Compound Literal: (type){ ... } */
            ZeroCCType cast_ty = zero_cc_parse_type_name_at_pos(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACE) {
                /* `(T[]){...}` takes its length from the initializer. */
                zc_complete_array_from_init(c, &cast_ty, *pos);
                int bdepth = 1;
                (*pos)++;
                while (*pos < c->lex.token_count && bdepth > 0) {
                    if (c->lex.tokens[*pos].type == TK_LBRACE) bdepth++;
                    else if (c->lex.tokens[*pos].type == TK_RBRACE) bdepth--;
                    (*pos)++;
                }
                while (*pos < c->lex.token_count) {
                    ZeroCCTokType pt = c->lex.tokens[*pos].type;
                    if (pt == TK_DOT || pt == TK_ARROW) {
                        (*pos)++;
                        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
                            cast_ty = zero_cc_type_find_member(c, cast_ty, (*pos)++);
                        }
                        continue;
                    }
                    if (pt == TK_LBRACKET) {
                        (*pos)++;
                        zero_cc_type_of_equality(c, pos);
                        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                        if ((cast_ty.tag == TYPE_ARRAY || cast_ty.tag == TYPE_PTR) && cast_ty.base) {
                            cast_ty = *cast_ty.base;
                        }
                        continue;
                    }
                    break;
                }
            } else {
                ZeroCCType expr_ty = zero_cc_type_of_unary(c, pos);
                (void)expr_ty; /* ignore - cast result is cast_ty */
                return zero_cc_type_strip_qualifiers(cast_ty); /* a value */
            }
            return cast_ty;
        }
        ZeroCCType ty = zero_cc_type_of_comma(c, pos);
        if (c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
        return zc_type_of_suffixes(c, pos, ty);
    }
    if (t == TK_IDENT) {
        const char *name = c->lex.tokens[*pos].str_val;
        (*pos)++;
        /* Check for function call: func(...) */
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) {
            (*pos)++;
            int pdepth = 1;
            while (*pos < c->lex.token_count && pdepth > 0) {
                if (c->lex.tokens[*pos].type == TK_LPAREN) pdepth++;
                else if (c->lex.tokens[*pos].type == TK_RPAREN) pdepth--;
                (*pos)++;
            }
            /* A function-pointer object hides a same-named function, and
             * its result type is what the call has (Sprint 1311). */
            const ZeroCCSym *obj = zero_cc_find_local(c, name);
            const ZeroCCGlobalVar *ogv = obj ? NULL : find_global_var(c, name);
            const ZeroCCType *ot = obj ? &obj->type : (ogv ? &ogv->type : NULL);
            ZeroCCFunction *fn = ot ? NULL : zero_cc_find_function(c, name);
            if (ot && ot->is_func_ptr && ot->base) {
                ZeroCCType ret = *ot->base;
                ret.is_func = false; /* a function pointer result stays callable */
                return zc_type_symbol_postfix(c, pos, zero_cc_type_strip_qualifiers(ret));
            }
            if (!fn) {
                /* An undeclared __builtin_ call still has its real result
                 * type in sizeof, typeof and _Generic. */
                ZeroCCType ret = zc_type_builtin_result(c, name);
                return zc_type_symbol_postfix(c, pos, ret);
            }
            /* `f()->m`, `f().a[1]`: members apply to the result too. */
            return zc_type_symbol_postfix(c, pos,
                                          zero_cc_type_strip_qualifiers(fn->return_type));
        }
        ZeroCCSym *sym = zero_cc_find_local(c, name);
        if (sym) return zc_type_symbol_postfix(c, pos, sym->type);
        /* Check for thread-local variable */
        void *tls = zero_cc_find_tls(c, name);
        if (tls) {
            /* Get type from TLS slots array */
            for (size_t i = 0; i < c->thread_local_count; i++) {
                if (strcmp(c->thread_locals[i].name, name) == 0) {
                    ZeroCCType ty = c->thread_locals[i].type;
                    /* Handle member access and postfix on TLS variable */
                    while (true) {
                        ZeroCCTokType mt = c->lex.tokens[*pos].type;
                        if (mt == TK_INC || mt == TK_DEC) {
                            (*pos)++;
                            continue;
                        }
                        if (mt == TK_DOT || mt == TK_ARROW) {
                            (*pos)++;
                            if (c->lex.tokens[*pos].type == TK_IDENT) {
                                ty = zero_cc_type_find_member(c, ty, (*pos)++);
                            }
                            continue;
                        }
                        if (mt == TK_LBRACKET) { /* array indexing */
                            (*pos)++;
                            zero_cc_type_of_equality(c, pos); /* consume index */
                            if (c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                            if (ty.tag == TYPE_ARRAY && ty.base) {
                                ty = *ty.base;
                            } else if (ty.tag == TYPE_PTR && ty.base) {
                                ty = *ty.base;
                            }
                            continue;
                        }
                        break;
                    }
                    return ty;
                }
            }
        }
        ZeroCCGlobalVar *gv = find_global_var(c, name);
        if (gv) return zc_type_symbol_postfix(c, pos, gv->type);
        /* Check for function: the operand decays to a function pointer
         * (C99 6.3.2.1) - sizeof of a function name is the pointer size.
         * Extern objects registered in the function table (is_object) carry
         * the variable's type in return_type and may have postfix indexing
         * or member access. */
        ZeroCCFunction *fn = zero_cc_find_function(c, name);
        if (fn) {
            if (fn->is_object) {
                ZeroCCType ty = zero_cc_type_strip_qualifiers(fn->return_type);
                while (true) {
                    ZeroCCTokType mt = c->lex.tokens[*pos].type;
                    if (mt == TK_INC || mt == TK_DEC) {
                        (*pos)++;
                        continue;
                    }
                    if (mt == TK_DOT || mt == TK_ARROW) {
                        (*pos)++;
                        if (c->lex.tokens[*pos].type == TK_IDENT) {
                            ty = zero_cc_type_find_member(c, ty, (*pos)++);
                        }
                        continue;
                    }
                    if (mt == TK_LBRACKET) {
                        (*pos)++;
                        zero_cc_type_of_equality(c, pos);
                        if (c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                        if (ty.tag == TYPE_ARRAY && ty.base) {
                            ty = *ty.base;
                        } else if (ty.tag == TYPE_PTR && ty.base) {
                            ty = *ty.base;
                        }
                        continue;
                    }
                    break;
                }
                return ty;
            }
            return zc_type_from_function(fn);
        }
        /* Check for typedef/struct/enum */
        ZeroCCType *tdef = zero_cc_find_typedef(c, name);
        if (!tdef) tdef = zero_cc_find_struct(c, name);
        if (!tdef) tdef = zero_cc_find_enum(c, name);
        if (tdef) {
            ZeroCCType ty = *tdef;
            /* Handle member access on type name (e.g., S.x) */
            while (c->lex.tokens[*pos].type == TK_DOT) {
                (*pos)++;
                if (c->lex.tokens[*pos].type == TK_IDENT) {
                    ty = zero_cc_type_find_member(c, ty, (*pos)++);
                }
            }
            return ty;
        }
        const ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, name);
        if (ec) {
            if (ec->value >= INT32_MIN && ec->value <= INT32_MAX) return zero_cc_type_int();
            if (ec->value < 0) return zero_cc_type_int64();
            return ec->value <= (int64_t)UINT32_MAX ? zero_cc_type_uint32() : zero_cc_type_uint64();
        }
        /* Unknown identifier */
        diag_report_error_at_token(c, "unknown identifier '%s'", c->lex.tokens[*pos - 1].str_val);
        ZeroCCType unknown_ty;
        memset(&unknown_ty, 0, sizeof(unknown_ty));
        return unknown_ty;
    }
    /* Should not reach here for valid constant expression */
    diag_report_error_at_token(c, "invalid constant expression");
    ZeroCCType unknown_ty;
    memset(&unknown_ty, 0, sizeof(unknown_ty));
    return unknown_ty;
}

/* Type selection compares more than tag and size: carry the declared
 * flavor and qualifiers, which live on the member record. */
static inline void zc_member_type_identity(const ZeroCCCompiler *c, ZeroCCType *t,
                                           const ZeroCCStructMember *m) {
    /* Where long double is double, type names carry no long double flavor. */
    bool ld = m->is_long_double && !zc_long_double_is_double(c);
    t->is_const = m->is_const;
    t->is_volatile = m->is_volatile;
    t->is_atomic = m->is_atomic;
    t->is_restrict = m->is_restrict;
    if (m->tag == TYPE_PTR) {
        t->is_func_ptr = m->is_func_ptr || (m->base && m->base->is_func);
        return;
    }
    if (m->tag == TYPE_ARRAY) {
        t->array_len = (m->base && m->base->size > 0) ? m->size / m->base->size : 0;
        if (m->base && m->base->is_long_double && zc_long_double_is_double(c)) {
            ZeroCCType el = *m->base;
            el.is_long_double = false;
            t->base = zero_cc_type_alloc_base(&el);
        }
        return;
    }
    t->is_plain_char = m->is_plain_char;
    t->long_rank = m->long_rank;
    t->is_long_double = ld;
    t->is_float128 = m->is_float128;
    t->is_half = m->is_half;
    t->is_bf16 = m->is_bf16;
    t->is_float32 = m->is_float32;
    zero_cc_type_set_decimal_width(t, m->dec_width);
    if (m->is_complex) {
        ZeroCCType el = *t;
        el.size = m->size / 2;
        el.is_const = el.is_volatile = el.is_atomic = el.is_restrict = false;
        ZeroCCType cx = zero_cc_type_complex(&el);
        cx.is_long_double = ld;
        cx.is_const = t->is_const;
        cx.is_volatile = t->is_volatile;
        cx.is_atomic = t->is_atomic;
        *t = cx;
    }
}

/* A member of a const or volatile object is so qualified (C 6.5.2.3); an
 * array passes that on to its elements. */
static inline void zc_qualify_member(ZeroCCType *t, bool is_const, bool is_volatile) {
    if (t->tag == TYPE_ARRAY && t->base && (is_const || is_volatile)) {
        ZeroCCType el = *t->base;
        zc_qualify_member(&el, is_const, is_volatile);
        t->base = zero_cc_type_alloc_base(&el);
        return;
    }
    t->is_const |= is_const;
    t->is_volatile |= is_volatile;
}

static inline ZeroCCType zero_cc_type_find_member(ZeroCCCompiler *c, ZeroCCType base, size_t member_pos)
{
    const ZeroCCToken *tok = &c->lex.tokens[member_pos];
    const char *member_name = tok->allocated_str ? tok->allocated_str : tok->str_val;
    if (base.tag == TYPE_PTR && base.base) {
        base = *base.base;
    }
    if (!zero_cc_type_is_struct_or_union(&base)) {
        return zero_cc_type_int();
    }
    const ZeroCCStructMember *m = zero_cc_type_find_member_info(&base, member_name);
    if (m) {
        if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
            ZeroCCType r = *m->base;
            r.is_atomic |= m->is_atomic;
            zc_qualify_member(&r, m->is_const || base.is_const, m->is_volatile || base.is_volatile);
            return r;
        }
        ZeroCCType member_ty;
        memset(&member_ty, 0, sizeof(member_ty));
        member_ty.tag = m->tag;
        member_ty.is_bitfield = m->is_bitfield;
        member_ty.promote_width = m->is_bitfield ? m->bit_width : 0;
        member_ty.size = m->size;
        member_ty.align = m->align;
        member_ty.base = m->base;
        zc_member_type_identity(c, &member_ty, m);
        zc_qualify_member(&member_ty, base.is_const, base.is_volatile);
        if (m->base && (m->base->tag == TYPE_STRUCT || m->base->tag == TYPE_UNION)) {
            snprintf(member_ty.struct_name, sizeof(member_ty.struct_name), "%s", m->base->struct_name);
        } else {
            snprintf(member_ty.struct_name, sizeof(member_ty.struct_name), "%s", m->name);
        }
        return member_ty;
    }
    /* Unevaluated operands still require valid member lookup (C 6.5.2.3).
     * Diagnose a known layout, not a memberless/incomplete snapshot. */
    if (base.members) {
        size_t saved_pos = c->lex.token_pos;
        c->lex.token_pos = member_pos;
        diag_report_error_at_token(c, "'%s' has no member named '%s'",
                                   base.struct_name[0] ? base.struct_name :
                                   (base.tag == TYPE_UNION ? "union" : "struct"), member_name);
        c->lex.token_pos = saved_pos;
    }
    return zero_cc_type_int();
}

#endif /* ZERO_CC_PARSER_TYPE_WALKER_H */
