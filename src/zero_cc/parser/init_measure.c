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

/* Skip one value without treating a comma in a call, subscript, or compound
 * literal as an initializer separator. */
static size_t zc_init_value_end(const ZeroCCCompiler *c, size_t pos) {
    size_t paren = 0, bracket = 0, brace = 0;
    for (; pos < c->lex.token_count; pos++) {
        ZeroCCTokType kind = c->lex.tokens[pos].type;
        if (!paren && !bracket && !brace && (kind == TK_COMMA || kind == TK_RBRACE)) break;
        if (kind == TK_LPAREN) paren++;
        else if (kind == TK_RPAREN && paren) paren--;
        else if (kind == TK_LBRACKET) bracket++;
        else if (kind == TK_RBRACKET && bracket) bracket--;
        else if (kind == TK_LBRACE) brace++;
        else if (kind == TK_RBRACE && brace) brace--;
    }
    return pos;
}

/* Recognize whole record values used by the sizing pre-pass, without
 * parsing expressions that may allocate ASTs or lower code. */
static bool zc_init_whole_record(ZeroCCCompiler *c, size_t value, const ZeroCCType *type) {
    if (type->tag != TYPE_STRUCT && type->tag != TYPE_UNION) return false;
    if (zc_probe_clit_init(c, value, NULL, NULL)) return true;
    bool indirect = c->lex.tokens[value].type == TK_STAR;
    size_t pos = value + (indirect ? 1 : 0);
    if (pos + 1 >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return false;
    const char *name = c->lex.tokens[pos].str_val;
    ZeroCCTokType next = c->lex.tokens[pos + 1].type;
    const ZeroCCType *actual = NULL;
    if (next == TK_LPAREN) {
        ZeroCCFunction *fn = zero_cc_find_function(c, name);
        if (fn) actual = &fn->return_type;
    } else if (next == TK_LBRACKET || next == TK_COMMA || next == TK_RBRACE) {
        ZeroCCSym *sym = zero_cc_find_local(c, name);
        ZeroCCGlobalVar *global = sym ? NULL : find_global_var(c, name);
        actual = sym ? &sym->type : global ? &global->type : NULL;
        if (next == TK_LBRACKET) indirect = true;
    }
    if (indirect && actual) actual = actual->base;
    return actual && actual->tag == type->tag && actual->members == type->members;
}

size_t zc_measure_designated_array(ZeroCCCompiler *c, ZeroCCType *elem, size_t brace_pos) {
    if (!elem || !elem->size || brace_pos >= c->lex.token_count ||
        c->lex.tokens[brace_pos].type != TK_LBRACE) return 0;
    size_t pos = brace_pos + 1;
    /* Leave positional-only sizing alone, including whole-string arrays. */
    while (pos < c->lex.token_count && c->lex.tokens[pos].type != TK_LBRACKET) {
        pos = zc_init_value_end(c, pos);
        if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_COMMA) return 0;
        pos++;
    }
    ZeroCCType array = {.tag = TYPE_ARRAY, .base = elem, .align = elem->align};
    size_t per = zc_object_count_scalar_leaves(elem);
    if (!per) return 0;
    size_t saved = c->lex.token_pos, cursor = 0, extent = 0;
    c->lex.token_pos = brace_pos + 1;
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
        ZcInitTarget target = {0};
        bool designated, range;
        int64_t lo, hi;
        size_t step;
        if (!zc_init_parse_designators(c, &c->lex.token_pos, &array, 0, &target,
                                      &designated, &range, &lo, &hi, &step)) goto fail;
        size_t value = c->lex.token_pos;
        if (value >= c->lex.token_count) goto fail;
        if (!designated && !zc_init_resolve_positional(&array, &cursor, 0, 0, &target,
                                                      c->lex.tokens, value, c->lex.token_count)) goto fail;
        ZeroCCTokType kind = c->lex.tokens[value].type;
        bool whole = kind == TK_LBRACE || (kind == TK_STRING && target.arr_ctx_size) ||
                     target.val_type.is_complex ||
                     (!target.is_scalar && zc_init_whole_record(c, value, &target.val_type));
        size_t span = whole ? target.advance : 1;
        size_t start = designated ? target.leaf_idx : cursor;
        if (range) {
            uint64_t repeats = (uint64_t)hi - (uint64_t)lo;
            if (!target.advance || repeats > (SIZE_MAX - start) / target.advance) goto fail;
            size_t skipped = (size_t)repeats * target.advance;
            if (span > SIZE_MAX - skipped) goto fail;
            span += skipped;
        }
        if (!span || span > SIZE_MAX - start) goto fail;
        zc_init_advance_cursor(&cursor, designated, &target, span);
        if (cursor > extent) extent = cursor;
        size_t end = zc_init_value_end(c, value);
        if (end == value || end >= c->lex.token_count) goto fail;
        c->lex.token_pos = end;
        if (c->lex.tokens[end].type == TK_COMMA) c->lex.token_pos++;
    }
    c->lex.token_pos = saved;
    return extent / per + (extent % per != 0);
fail:
    c->lex.token_pos = saved;
    return 0;
}

/* Measure (WITHOUT consuming tokens) the byte size of an unsized-array
 * initializer so the array can be fully sized (stack slot + data
 * reservation) BEFORE zero_cc_add_local / zero_cc_static_local_register.
 * `brace_pos` is the token index of the initializer's first token (the
 * '{' of a braced list, or the string literal for a whole-string char
 * initializer). Returns the object's byte size, or 0 when not measurable.
 * *out_count (optional) receives the element count (0 for whole-string). */
/* How many flat initializers fill one element when its braces are elided.
 * 0 when that needs more than counting (nested aggregates, bit-fields). */
static size_t zc_flat_leaves(const ZeroCCType *t) {
    if (t->is_complex) return 1;
    if (t->tag == TYPE_ARRAY) {
        if (!t->base || t->array_len <= 0) return 0;
        size_t inner = zc_flat_leaves(t->base);
        if (t->base->tag == TYPE_ARRAY && t->base->base && t->base->base->size == 1) return 0;
        return inner * (size_t)t->array_len;
    }
    if (t->tag != TYPE_STRUCT) return t->tag == TYPE_UNION ? 0 : 1;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->tag == TYPE_ARRAY || m->tag == TYPE_STRUCT || m->tag == TYPE_UNION || m->is_bitfield)
            return 0;
    }
    return t->member_count;
}

size_t zero_cc_measure_array_init_at(ZeroCCCompiler *c, ZeroCCType *elem,
                                            size_t brace_pos, size_t *out_count) {
    size_t count = 0, total = 0;
    if (out_count) *out_count = 0;
    if (!elem || brace_pos >= c->lex.token_count) return 0;
    size_t elem_sz = (elem->size > 0) ? elem->size : 1;
    bool elem_is_ptr  = (elem->tag == TYPE_PTR);
    ZeroCCTokType first = c->lex.tokens[brace_pos].type;
    if (first == TK_STRING) {
        const ZeroCCToken *tok = &c->lex.tokens[brace_pos];
        size_t width = zc_token_string_width(tok);
        if (!zc_matches_string_units(elem->tag, width)) return 0;
        return zero_cc_token_str_len(tok) + width;
    }
    if (first != TK_LBRACE) return 0;
    size_t designated_count = zc_measure_designated_array(c, elem, brace_pos);
    if (designated_count && designated_count <= SIZE_MAX / elem_sz) {
        if (out_count) *out_count = designated_count;
        return designated_count * elem_sz;
    }
    size_t leaves = zc_flat_leaves(elem), filled = 0; /* brace elision */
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
            /* Inside an elided element a group initializes its next scalar. */
            if (filled > 0) { filled = (filled + 1) % leaves; continue; }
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
        if (tt == TK_STRING && leaves <= 1) {
            size_t width = zc_token_string_width(&c->lex.tokens[q]);
            if (elem_is_ptr) {
                total += 8;
            } else if (zc_matches_string_units(elem->tag, width)) {
                total += zero_cc_token_str_len(&c->lex.tokens[q]) + width;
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
            bool is_whole_struct = false;
            if ((elem->tag == TYPE_STRUCT || elem->tag == TYPE_UNION) && (elem_sz > 8 || leaves > 1)) {
                if (tt == TK_IDENT && c->lex.tokens[q].str_val[0]) {
                    const char *nm = c->lex.tokens[q].str_val;
                    ZeroCCTokType nt = (q + 1 < c->lex.token_count) ? c->lex.tokens[q + 1].type : TK_EOF;
                    if (nt == TK_LPAREN) {
                        ZeroCCFunction *fn = zero_cc_find_function(c, nm);
                        if (fn && (fn->return_type.tag == TYPE_STRUCT || fn->return_type.tag == TYPE_UNION)) {
                            is_whole_struct = true;
                        }
                    } else if (nt == TK_LBRACKET) {
                        ZeroCCSym *sym = zero_cc_find_local(c, nm);
                        const ZeroCCType *bt = sym ? sym->type.base : NULL;
                        if (!bt) {
                            ZeroCCGlobalVar *gv = find_global_var(c, nm);
                            if (gv) bt = gv->type.base;
                        }
                        if (bt && (bt->tag == TYPE_STRUCT || bt->tag == TYPE_UNION)) {
                            is_whole_struct = true;
                        }
                    } else if (nt != TK_DOT && nt != TK_ARROW) {
                        ZeroCCSym *sym = zero_cc_find_local(c, nm);
                        if (sym && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION)) {
                            is_whole_struct = true;
                        } else if (!sym) {
                            ZeroCCGlobalVar *gv = find_global_var(c, nm);
                            if (gv && (gv->type.tag == TYPE_STRUCT || gv->type.tag == TYPE_UNION)) {
                                is_whole_struct = true;
                            }
                        }
                    }
                } else if (tt == TK_LPAREN) {
                    int pd = 1;
                    size_t qp = q + 1;
                    while (qp < c->lex.token_count && pd > 0) {
                        if (c->lex.tokens[qp].type == TK_LPAREN) pd++;
                        else if (c->lex.tokens[qp].type == TK_RPAREN) pd--;
                        qp++;
                    }
                    if (qp < c->lex.token_count && c->lex.tokens[qp].type == TK_LBRACE) {
                        is_whole_struct = true;
                    }
                } else if (tt == TK_STAR && q + 1 < c->lex.token_count &&
                           c->lex.tokens[q + 1].type == TK_IDENT && c->lex.tokens[q + 1].str_val[0]) {
                    const char *nm = c->lex.tokens[q + 1].str_val;
                    ZeroCCSym *sym = zero_cc_find_local(c, nm);
                    const ZeroCCType *bt = sym ? sym->type.base : NULL;
                    if (!bt) {
                        ZeroCCGlobalVar *gv = find_global_var(c, nm);
                        if (gv) bt = gv->type.base;
                    }
                    if (bt && (bt->tag == TYPE_STRUCT || bt->tag == TYPE_UNION)) {
                        is_whole_struct = true;
                    }
                }
            }
            if (leaves > 1) {
                bool whole = is_whole_struct ||
                             (tt == TK_STRING && elem->tag == TYPE_ARRAY && elem->base &&
                              elem->base->size == 1);
                if (whole || filled == 0) total += elem_sz;
                filled = whole ? 0 : (filled + 1) % leaves;
            } else {
                total += is_whole_struct ? elem_sz : ((elem_is_aggr && elem_sz >= 8) ? 8 : elem_sz);
            }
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
    if (out_count) *out_count = count;
    return total;
}
