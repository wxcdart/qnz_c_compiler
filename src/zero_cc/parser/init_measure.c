/* AST Parsing - unsized-array initializer measurement (split from decl_local.c). */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/types/types.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/semantic/decl.h"
/* BEFORE definitions.h: pulls in init_common.h (zero_cc_eval_const_expr_float,
 * zc_measure_fam_init_bytes, zero_cc_emit_brace_init_global) and ast_expr.h's
 * parse_expr_ast_internal forward declaration, all of which definitions.h
 * calls. Mirrors the historical parser.c TU ordering (ast_expr.h at the top). */
#include "zero_cc/parser/ast_expr.h"
#include "zero_cc/parser/definitions.h"
#include "zero_cc/parser/decl_local.h"

ZeroCCFunction *zero_cc_resolve_callee(ZeroCCCompiler *c, const char *name);

/* Best-effort parse-time _Complex expression test, for brace-init leaf
 * accounting: a complex value initializing a complex leaf consumes both
 * scalar leaves (re, im), where two scalar values would fill them one
 * at a time. Covers the shapes whose type is known at parse time. */
bool zc_init_expr_is_complex(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    switch (n->tag) {
        case NODE_IDENT: {
            if (!n->s.str) return false;
            ZeroCCSym *sym = zero_cc_find_local(c, n->s.str);
            if (sym) return zero_cc_type_is_complex(&sym->type);
            ZeroCCGlobalVar *gv = find_global_var(c, n->s.str);
            return gv && zero_cc_type_is_complex(&gv->type);
        }
        case NODE_BINOP:
            return zc_init_expr_is_complex(c, arena, n->left) ||
                   zc_init_expr_is_complex(c, arena, n->right);
        case NODE_UNOP:
            if (n->aux.op == TK_AMP || n->aux.op == TK_STAR || n->aux.op == '!') return false;
            return zc_init_expr_is_complex(c, arena, n->left);
        case NODE_TERNARY:
            return zc_init_expr_is_complex(c, arena, n->right) ||
                   zc_init_expr_is_complex(c, arena, (ASTRef)n->aux.alt);
        case NODE_CALL: {
            ZeroCCASTNode *callee = zero_cc_ast_get(arena, n->left);
            if (callee && callee->tag == NODE_IDENT && callee->s.str) {
                ZeroCCFunction *fn = zero_cc_resolve_callee(c, callee->s.str);
                if (fn) return zero_cc_type_is_complex(&fn->return_type);
            }
            return false;
        }
        case NODE_INDEX: {
            ZeroCCASTNode *base = zero_cc_ast_get(arena, n->left);
            if (base && base->tag == NODE_IDENT && base->s.str) {
                ZeroCCSym *sym = zero_cc_find_local(c, base->s.str);
                if (sym && sym->type.base) return zero_cc_type_is_complex(sym->type.base);
                ZeroCCGlobalVar *gv = find_global_var(c, base->s.str);
                if (gv && gv->type.base) return zero_cc_type_is_complex(gv->type.base);
            }
            return false;
        }
        case NODE_MEMBER: {
            ZeroCCASTNode *base = zero_cc_ast_get(arena, n->left);
            const ZeroCCType *bt = NULL;
            if (base && base->tag == NODE_IDENT && base->s.str) {
                ZeroCCSym *sym = zero_cc_find_local(c, base->s.str);
                if (sym) bt = &sym->type;
                else {
                    ZeroCCGlobalVar *gv = find_global_var(c, base->s.str);
                    if (gv) bt = &gv->type;
                }
            }
            if (bt && bt->tag == TYPE_PTR && bt->base) bt = bt->base;
            if (bt && (bt->tag == TYPE_STRUCT || bt->tag == TYPE_UNION) && n->s.str) {
                for (size_t i = 0; i < bt->member_count; i++) {
                    if (strcmp(bt->members[i].name, n->s.str) == 0)
                        return bt->members[i].is_complex;
                }
            }
            return false;
        }
        default:
            return false;
    }
}

/* Measure (WITHOUT consuming tokens) the byte size of an unsized-array
 * initializer so the array can be fully sized (stack slot + data
 * reservation) BEFORE zero_cc_add_local / zero_cc_static_local_register.
 * `brace_pos` is the token index of the initializer's first token (the
 * '{' of a braced list, or the string literal for a whole-string char
 * initializer). Returns the object's byte size, or 0 when not measurable.
 * *out_count (optional) receives the element count (0 for whole-string). */
size_t zero_cc_measure_array_init_at(ZeroCCCompiler *c, ZeroCCType *elem,
                                            size_t brace_pos, size_t *out_count) {
    size_t count = 0, total = 0;
    if (out_count) *out_count = 0;
    if (!elem || brace_pos >= c->lex.token_count) return 0;
    size_t elem_sz = (elem->size > 0) ? elem->size : 1;
    bool elem_is_ptr  = (elem->tag == TYPE_PTR);
    bool elem_is_char = (elem->tag == TYPE_INT8 || elem->tag == TYPE_UINT8);
    ZeroCCTokType first = c->lex.tokens[brace_pos].type;
    if (first == TK_STRING) {
        if (c->lex.tokens[brace_pos].is_wide) {
            if (elem_sz != 4) return 0;
            return zero_cc_token_str_len(&c->lex.tokens[brace_pos]) + 4;
        }
        if (!elem_is_char) return 0;
        return zero_cc_token_str_len(&c->lex.tokens[brace_pos]) + 1;
    }
    if (first != TK_LBRACE) return 0;
    size_t q = brace_pos + 1; /* first token after '{' */
    while (q < c->lex.token_count) {
        ZeroCCTokType tt = c->lex.tokens[q].type;
        if (tt == TK_COMMA) { q++; continue; }          /* top-level separator */
        if (tt == TK_RBRACE) { q++; break; }            /* the array's '}' */
        if (tt == TK_LBRACE) {                          /* nested grouping brace */
            int d2 = 1; q++;
            while (q < c->lex.token_count && d2 > 0) {
                if (c->lex.tokens[q].type == TK_LBRACE) d2++;
                else if (c->lex.tokens[q].type == TK_RBRACE) d2--;
                q++;
            }
            count++;
            /* Each nested group initializes ONE FULL element (e.g. one 16-byte
             * struct row) - charge the full element size, not an 8-byte cap
             * (that capped size made `struct S a[] = { {..}, {..} }` infer
             * too few rows for elements > 8 bytes). */
            total += elem_sz;
            continue;
        }
        /* A top-level element. */
        count++;
        if (tt == TK_STRING) {
            bool is_wide_str = c->lex.tokens[q].is_wide;
            bool elem_is_wide = (elem->tag == TYPE_INT32 || elem->tag == TYPE_UINT32);
            if (elem_is_ptr) {
                total += 8;
            } else if (elem_is_char && !is_wide_str) {
                total += zero_cc_token_str_len(&c->lex.tokens[q]) + 1;
            } else if (elem_is_wide && is_wide_str) {
                total += zero_cc_token_str_len(&c->lex.tokens[q]) + 4;
            } else {
                total += (elem_sz < 8) ? elem_sz : 8;
            }
            q++;
        } else {
            /* A scalar element (including 16-byte __int128) is one token
             * run of its full size; aggregate elements may take several
             * flat initializers each, so those stay capped at 8. */
            bool elem_is_aggr = (elem->tag == TYPE_STRUCT || elem->tag == TYPE_UNION ||
                                 elem->tag == TYPE_ARRAY);
            total += (elem_is_aggr && elem_sz >= 8) ? 8 : elem_sz;
            /* Skip the constant-expression tokens up to a top-level ',' or '}'. */
            int paren = 0, brace = 0;
            for (;;) {
                if (q >= c->lex.token_count) break;
                ZeroCCTokType ct = c->lex.tokens[q].type;
                if (ct == TK_LPAREN) { paren++; q++; continue; }
                if (ct == TK_RPAREN) { if (paren > 0) paren--; q++; continue; }
                /* A compound literal `(T){...}` carries its own braces and
                 * commas; they belong to this element, not to the array. */
                if (ct == TK_LBRACE) { brace++; q++; continue; }
                if (ct == TK_RBRACE && brace > 0) { brace--; q++; continue; }
                if (paren == 0 && brace == 0 && (ct == TK_COMMA || ct == TK_RBRACE)) break;
                q++;
            }
        }
    }
    /* C99 6.7.8p12: a top-level `[N]` designator forces the inferred bound to
     * at least N+1 (`int a[] = {[3] = 7, [0] = 1}` is a 4-element array, not
     * the 2 that element counting gives). The implicitly initialized elements
     * are zero-filled full-size objects, so pad `total` with elem_sz each. */
    int64_t dmax = zc_designator_max_index(c, brace_pos);
    if (dmax >= 0 && (size_t)(dmax + 1) > count) {
        total += ((size_t)(dmax + 1) - count) * elem_sz;
        count = (size_t)(dmax + 1);
    }
    if (out_count) *out_count = count;
    return total;
}
