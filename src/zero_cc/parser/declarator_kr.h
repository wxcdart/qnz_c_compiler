#ifndef ZERO_CC_PARSER_DECLARATOR_KR_H
#define ZERO_CC_PARSER_DECLARATOR_KR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/types/types.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/decl_struct.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/ast_expr.h"
#include "zero_cc/parser/ast_arena.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/semantic/visitor.h"
#include "zero_cc/semantic/decl.h"

/* K&R parameter-declaration parser, split out of
 * zero_cc_declarator_stack.h (Sprint 778, SIZ001); included by it. */
/* Sprint 65: K&R (old-style, C89 6.7.4.2) parameter-declaration statement.
 * Parses one declaration in the K&R block - a type-specifier run (any
 * order, `long long`, struct/union/enum tags, typedef names, pointers,
 * qualifiers), a comma list of declarators `name [dims]`, and the `;`.
 * Each declarator is recorded in out_names/out_types (array suffixes decay
 * to pointers - correct for parameters; aux local arrays are modeled as
 * pointer slots). Returns the number of declarators, or -1 on error (the
 * token stream is left at the faulting token). */
static inline int zero_cc_parse_kr_decl(ZeroCCCompiler *c, const char **out_names, ZeroCCType *out_types, int max) {
    /* C89 6.4.2: only `register` may prefix a parameter declaration;
     * `static`/`auto`/`extern` are errors ("storage class specified for
     * parameter 'x'" - c-torture probe vs gcc -std=gnu89). */
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_REGISTER) {
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count &&
               (c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
                c->lex.tokens[c->lex.token_pos].type == TK_AUTO ||
                c->lex.tokens[c->lex.token_pos].type == TK_EXTERN)) {
        return -1;
    }
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    /* C99 6.7.2.3 prefix complex: `_Complex double *a` - consume the
     * specifier; the base type follows and gets wrapped below. */
    bool p_prefix_complex = false;
    if (t == TK_IDENT && zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val)) {
        p_prefix_complex = true;
        c->lex.token_pos++;
        t = c->lex.tokens[c->lex.token_pos].type;
    }
    bool starts_type = (t == TK_INT || t == TK_CHAR || t == TK_SHORT || t == TK_LONG ||
                        t == TK_SIGNED || t == TK_UNSIGNED || t == TK_FLOAT_KW ||
                        t == TK_DOUBLE_KW || t == TK_VOID ||
                        t == TK_STRUCT || t == TK_UNION || t == TK_ENUM ||
                        t == TK_TYPEOF || t == TK_TYPEOF_UNQUAL ||
                        t == TK_CONST || t == TK_VOLATILE || t == TK_RESTRICT ||
                        (t == TK_IDENT && (zero_cc_find_typedef(c, c->lex.tokens[c->lex.token_pos].str_val) ||
                         zero_cc_find_struct(c, c->lex.tokens[c->lex.token_pos].str_val) ||
                         zero_cc_find_enum(c, c->lex.tokens[c->lex.token_pos].str_val))));
    if (!starts_type) return -1;

    bool p_is_const = false, p_is_volatile = false;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
            c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) p_is_const = true;
        if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) p_is_volatile = true;
        c->lex.token_pos++;
    }
    size_t save = c->lex.token_pos, probe = 0, vec_size = 0;
    if (zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
        if (c->lex.token_pos < c->lex.token_count &&
            (c->lex.tokens[c->lex.token_pos].type == TK_INT || c->lex.tokens[c->lex.token_pos].type == TK_CHAR ||
             c->lex.tokens[c->lex.token_pos].type == TK_SHORT || c->lex.tokens[c->lex.token_pos].type == TK_LONG ||
             c->lex.tokens[c->lex.token_pos].type == TK_SIGNED || c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED ||
             c->lex.tokens[c->lex.token_pos].type == TK_FLOAT_KW || c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW)) {
            vec_size = probe;
        } else {
            c->lex.token_pos = save;
            vec_size = 0;
        }
    }
    ZeroCCType pt;
    if (c->lex.tokens[c->lex.token_pos].type == TK_TYPEOF || c->lex.tokens[c->lex.token_pos].type == TK_TYPEOF_UNQUAL) {
        pt = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
    } else {
        ZeroCCTokType t0 = c->lex.tokens[c->lex.token_pos].type;
        const char *nm = c->lex.tokens[c->lex.token_pos].str_val;
        ZeroCCType *found = (t0 == TK_IDENT) ? zero_cc_find_typedef(c, nm) : NULL;
        if (!found && t0 == TK_IDENT) found = zero_cc_find_struct(c, nm);
        if (!found && t0 == TK_IDENT) found = zero_cc_find_enum(c, nm);
        if (t0 != TK_IDENT && (t0 == TK_STRUCT || t0 == TK_UNION || t0 == TK_ENUM)) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                nm = c->lex.tokens[c->lex.token_pos].str_val;
                found = (t0 == TK_ENUM) ? zero_cc_find_enum(c, nm) : zero_cc_find_struct(c, nm);
                if (!found) found = zero_cc_find_typedef(c, nm);
                c->lex.token_pos++;
            }
        } else if (found) {
            c->lex.token_pos++;
        }
        bool p_has_unsigned = (t0 == TK_UNSIGNED), p_has_signed = (t0 == TK_SIGNED), p_has_char = (t0 == TK_CHAR),
             p_has_short = (t0 == TK_SHORT), p_has_float = (t0 == TK_FLOAT_KW),
             p_has_double = (t0 == TK_DOUBLE_KW), p_has_void = (t0 == TK_VOID);
        int p_longs = 0; /* the loop below also counts t0 */
        if (t0 == TK_SIGNED || t0 == TK_UNSIGNED || t0 == TK_SHORT || t0 == TK_LONG ||
            t0 == TK_INT || t0 == TK_CHAR) {
            found = NULL;
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_SIGNED ||
                    c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED ||
                    c->lex.tokens[c->lex.token_pos].type == TK_SHORT ||
                    c->lex.tokens[c->lex.token_pos].type == TK_LONG ||
                    c->lex.tokens[c->lex.token_pos].type == TK_INT ||
                    c->lex.tokens[c->lex.token_pos].type == TK_CHAR)) {
                switch (c->lex.tokens[c->lex.token_pos].type) {
                    case TK_UNSIGNED: p_has_unsigned = true; break;
                    case TK_SIGNED: p_has_signed = true; break;
                    case TK_CHAR: p_has_char = true; break;
                    case TK_SHORT: p_has_short = true; break;
                    case TK_LONG: p_longs++; break;
                    default: break;
                }
                c->lex.token_pos++;
            }
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_FLOAT_KW) { p_has_float = true; c->lex.token_pos++; }
        else if (c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) { p_has_double = true; c->lex.token_pos++; }
        else if (c->lex.tokens[c->lex.token_pos].type == TK_VOID) { p_has_void = true; c->lex.token_pos++; }
        /* C99 6.7.2.3 suffix complex: `double _Complex *a`. */
        if (!p_prefix_complex && c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
            zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val)) {
            p_prefix_complex = true; /* reuse flag: complex wraps the base */
            c->lex.token_pos++;
        }
        if (found) {
            pt = *found;
        } else if (p_has_void) {
            pt = zero_cc_type_void();
        } else if (p_has_float) {
            pt = zero_cc_type_float();
        } else if (p_has_double) {
            pt = zero_cc_type_double();
        } else if (p_has_char) {
            pt = p_has_signed ? zero_cc_type_schar() : zero_cc_type_plain_char(c);
        } else if (p_has_short) {
            pt = zero_cc_type_int16();
        } else if (p_longs > 0) {
            if (p_longs >= 2 || !zc_target_is_32bit(c)) {
                pt = zero_cc_type_int64();
            } else {
                pt = zero_cc_type_int();
            }
            pt.long_rank = zc_target_is_32bit(c) ? p_longs == 1 : p_longs >= 2;
        } else {
            pt = zero_cc_type_int();
        }
        if (p_has_unsigned) {
            pt.is_plain_char = false;
            if (pt.tag == TYPE_INT8) pt.tag = TYPE_UINT8;
            else if (pt.tag == TYPE_INT16) pt.tag = TYPE_UINT16;
            else if (pt.tag == TYPE_INT32) pt.tag = TYPE_UINT32;
            else if (pt.tag == TYPE_INT64) pt.tag = TYPE_UINT64;
        }
        if (p_prefix_complex && !zero_cc_type_is_complex(&pt)) {
            zc_reject_complex_decimal(c, &pt);
            pt = zero_cc_type_complex(&pt);
        }
    }
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) p_is_const = true;
        if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) p_is_volatile = true;
        c->lex.token_pos++;
    }
    /* Pointer stars are consumed PER-DECLARATOR in the loop below
     * (`int *a, b;` - each declarator owns its own `*` run).  Applying a
     * base `*` run here as well would over-count: `int *o1, *o2;` would
     * type o1 as int* but o2 as int** (Sprint 70, c-torture 961004-1: the
     * K&R params came out with mismatched types and every cross
     * assignment REJECTed as incompatible). */
    pt.is_const = p_is_const;
    pt.is_volatile = p_is_volatile;
    if (vec_size > 0 && !zero_cc_type_is_vector(&pt)) pt = zero_cc_type_vector(&pt, vec_size);

    int count = 0;
    for (;;) {
        /* Per-declarator pointer suffixes (`int *a, *b;`): each declarator
         * may carry its own `*` run with qualifiers. */
        int d_ptr = 0;
        bool d_const = pt.is_const, d_volatile = pt.is_volatile;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
            d_ptr++;
            c->lex.token_pos++;
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) d_const = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) d_volatile = true;
                c->lex.token_pos++;
            }
        }
        /* Sprint 72: function-pointer K&R parameter (`void * (*chunkfun)
         * ();` - c-torture compile/cp.c): the declarator is
         * `(*name)(params)`; the parameter's type is a pointer to a
         * function whose return type is the base + this declarator's
         * star run. */
        bool d_func_ptr = false;
        int d_inner_stars = 0;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
            c->lex.token_pos + 1 < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
            c->lex.token_pos++; /* ( */
            /* All stars inside the group: `(*f)()`, `(**f)()` (pointer to
             * pointer to function - c-torture compile/callind). */
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                d_inner_stars++;
                c->lex.token_pos++;
            }
            d_func_ptr = true;
            /* Qualifier between `*` and the name: `(*const f)(...)` / `(*const f)()`
             * (const function-pointer parameter, c-torture 20040909-1). */
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) d_const = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) d_volatile = true;
                c->lex.token_pos++;
            }
        }
        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) return -1;
        const char *dn = c->lex.tokens[c->lex.token_pos].str_val;
        c->lex.token_pos++;
        bool is_array = false;
        if (d_func_ptr) {
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            /* Skip the parameter list `( ... )` (depth-counted) */
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                int pdepth = 1;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && pdepth > 0) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pdepth++;
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pdepth--;
                    c->lex.token_pos++;
                }
            }
        } else {
            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                is_array = true;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++; /* skip ']' */
            }
        }
        if (count >= max) return -1;
        ZeroCCType dt = pt;
        dt.is_const = d_const;
        dt.is_volatile = d_volatile;
        for (int dp = 0; dp < d_ptr; dp++) dt = zero_cc_type_ptr(&dt);
        if (d_func_ptr) {
            /* `ret * (*name) ()` - pointer to function returning `ret *`.
             * Extra stars in the group (`(**name) ()`) wrap the function
             * pointer in more pointer levels. */
            ZeroCCType fpt = zero_cc_type_ptr(&dt);
            fpt.is_func_ptr = true;
            dt = fpt;
            for (int isp = 1; isp < d_inner_stars; isp++) {
                dt = zero_cc_type_ptr(&dt);
            }
        } else if (is_array && dt.tag != TYPE_PTR && !dt.is_func_ptr) {
            dt = zero_cc_type_ptr(&dt);
        } else if (dt.tag == TYPE_ARRAY) {
            /* C99 6.7.6.3p7: array parameter (via typedef/typeof) decays to pointer */
            ZeroCCType elem = dt.base ? *dt.base : zero_cc_type_int64();
            dt = zero_cc_type_ptr(&elem);
            dt.is_const = d_const;
            dt.is_volatile = d_volatile;
        }
        out_names[count] = dn;
        out_types[count] = zero_cc_type_adjust_function_param(dt);
        count++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
            c->lex.token_pos++;
            continue;
        }
        break;
    }
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_SEMI) return -1;
    c->lex.token_pos++; /* skip ';' */
    return count;
}

#endif /* ZERO_CC_PARSER_DECLARATOR_KR_H */
