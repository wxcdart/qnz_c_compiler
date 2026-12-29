/* Expression parsing (AST) (Sprint 114 Tier C: converted from ast_expr.h; the
 * header keeps the prototypes). */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/types/registry.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/vla_struct.h"

/* True for an array type with at least one runtime bound, all of them saved. */
static bool zc_typedef_vm_bounds_known(const ZeroCCType *type) {
    bool runtime = false;
    for (; type->tag == TYPE_ARRAY && type->base; type = type->base) {
        if (!type->is_vla) continue;
        if (!type->vla_dim) return false;
        runtime = true;
    }
    return runtime;
}
#include "zero_cc/types/type_info.h"

#include "zero_cc/parser/ast_expr.h"

/* Forward declaration for statement parsing */
ASTRef zero_cc_parse_stmt_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena, SemContext *ctx);

/* Intern binary128, decimal BID, or extended x87 payloads by exact bytes. */
static uint32_t zc_intern_wide_literal(ZeroCCCompiler *c, uint64_t lo, uint64_t hi) {
    for (size_t i = 0; i < c->quad_const_count; i++) {
        if (c->quad_consts[i][0] == lo && c->quad_consts[i][1] == hi) return (uint32_t)i + 1;
    }
    if (c->quad_const_count >= c->quad_const_cap) {
        size_t cap = c->quad_const_cap ? c->quad_const_cap * 2 : 16;
        uint64_t (*next)[2] = realloc(c->quad_consts, cap * sizeof(*next));
        if (!next) return 0;
        c->quad_consts = next;
        c->quad_const_cap = cap;
    }
    size_t i = c->quad_const_count++;
    c->quad_consts[i][0] = lo;
    c->quad_consts[i][1] = hi;
    return (uint32_t)i + 1;
}

/* Helper: Check if token is a primary expression */
bool is_primary_token(ZeroCCTokType t) {
    return (t == TK_NUM || t == TK_CHAR_LIT || t == TK_FLOAT || t == TK_STRING ||
            t == TK_NULLPTR || t == TK_TRUE || t == TK_FALSE ||
            t == TK_IDENT || t == TK_GENERIC || t == TK_LPAREN);
}

/* Helper: Check if token is an assignment operator */
bool is_assign_op(ZeroCCTokType t) {
    return (t == TK_ASSIGN || t == TK_ADD_ASSIGN || t == TK_SUB_ASSIGN ||
            t == TK_MUL_ASSIGN || t == TK_DIV_ASSIGN || t == TK_MOD_ASSIGN ||
            t == TK_AND_ASSIGN || t == TK_OR_ASSIGN || t == TK_XOR_ASSIGN ||
            t == TK_SHL_ASSIGN || t == TK_SHR_ASSIGN);
}

/* Forward declarations */
bool is_type_specifier(ZeroCCCompiler *c, ZeroCCTokType t);
bool is_type_specifier_at(ZeroCCCompiler *c, size_t pos, ZeroCCTokType t);
ASTRef parse_expr_ast_internal(ZeroCCCompiler *c, ZeroCCASTArena *arena);
ASTRef parse_assignment_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);
ASTRef parse_ternary_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);
ASTRef parse_unary_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);

/* Sprint 537: parse-time type of an initializer element, as far as
 * whole-vector detection needs it (semantic analysis has not run, so
 * only compound literals/casts carry TypeInfo). Returns a borrowed
 * type or NULL when unknown/scalar. */
static const ZeroCCType *zc_init_expr_type(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                           ASTRef ref, int depth) {
    if (ref == AST_NULL || depth > 16) return NULL;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return NULL;
    switch (n->tag) {
    case NODE_IDENT: {
        return zc_init_object_type(c, n->s.str);
    }
    case NODE_MEMBER: {
        const ZeroCCType *bt = zc_init_expr_type(c, arena, n->left, depth + 1);
        if (bt && bt->tag == TYPE_PTR) bt = bt->base;
        if (!bt || (bt->tag != TYPE_STRUCT && bt->tag != TYPE_UNION)) return NULL;
        if (!bt->members && bt->struct_name[0]) {
            ZeroCCType *def = zero_cc_find_struct(c, bt->struct_name);
            if (def) bt = def;
        }
        for (size_t mi = 0; bt->members && mi < bt->member_count; mi++) {
            if (strcmp(bt->members[mi].name, n->s.str) == 0)
                return bt->members[mi].base;
        }
        return NULL;
    }
    case NODE_INDEX: {
        const ZeroCCType *bt = zc_init_expr_type(c, arena, n->left, depth + 1);
        if (!bt) return NULL;
        if (bt->tag == TYPE_ARRAY || bt->tag == TYPE_PTR ||
            (bt->tag == TYPE_USER_0 && zero_cc_type_is_vector(bt)))
            return bt->base;
        return NULL;
    }
    case NODE_CALL: {
        ZeroCCASTNode *cal = zero_cc_ast_get(arena, n->left);
        if (cal && cal->tag == NODE_IDENT) {
            const ZeroCCSym *obj = zero_cc_find_local(c, cal->s.str);
            const ZeroCCGlobalVar *ogv = obj ? NULL : find_global_var(c, cal->s.str);
            const ZeroCCType *ot = obj ? &obj->type : (ogv ? &ogv->type : NULL);
            if (ot) return (ot->is_func_ptr && ot->base) ? ot->base : NULL;
            ZeroCCFunction *fn = zero_cc_find_function(c, cal->s.str);
            if (fn) return &fn->return_type;
        }
        return NULL;
    }
    case NODE_UNOP: {
        if (n->aux.op == TK_STAR) {
            const ZeroCCType *bt = zc_init_expr_type(c, arena, n->left, depth + 1);
            return (bt && bt->tag == TYPE_PTR) ? bt->base : NULL;
        }
        return zc_init_expr_type(c, arena, n->left, depth + 1);
    }
    default:
        return NULL;
    }
}

static bool zc_init_elem_is_vector(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                   ASTRef ref, int depth) {
    if (ref == AST_NULL || depth > 16) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    TypeInfo *ti = ast_node_get_typeinfo(c, n);
    if (ti && type_is_vector(ti)) return true;
    const ZeroCCType *t = zc_init_expr_type(c, arena, ref, depth);
    if (t && t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) return true;
    if (n->tag == NODE_BINOP || n->tag == NODE_ASSIGN)
        return zc_init_elem_is_vector(c, arena, n->right, depth + 1) ||
               zc_init_elem_is_vector(c, arena, n->left, depth + 1);
    if (n->tag == NODE_TERNARY)
        return zc_init_elem_is_vector(c, arena, n->right, depth + 1) ||
               zc_init_elem_is_vector(c, arena, n->aux.alt, depth + 1);
    if (n->tag == NODE_COMMA)
        return zc_init_elem_is_vector(c, arena, n->right, depth + 1);
    return false;
}

/* Brace-initialized aggregate: parse `{ elems }` of an object with type
 * lit_type located at base_off within the outermost aggregate.
 *
 * Every emitted element node is STAMPED with its absolute placement
 * (NODE_FLAG_INIT_ABS; desig_idx = offset<<3 | size_code) so the lowering
 * places nested sub-aggregate designators at the correct member/element
 * offset (Sprint 44: fixes `.m = { .f = v }` / `.arr[i] = v` misplacement).
 * Positional elements advance *leaf_cursor (a shared cursor so transparent
 * grouping braces in array initializers continue the outer position). */
static bool zc_init_elem_is_struct(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int depth) {
    if (!arena || ref == AST_NULL || depth > 8) return false;
    ZeroCCASTNode *en = zero_cc_ast_get(arena, ref);
    if (!en) return false;
    TypeInfo *eti = ast_node_get_typeinfo(c, en);
    if (eti && (eti->kind == TYPE_KIND_STRUCT || eti->kind == TYPE_KIND_UNION)) return true;
    if (en->tag == NODE_IDENT && en->s.str) {
        const ZeroCCType *t = zc_init_object_type(c, en->s.str);
        return t && (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION);
    }
    if (en->tag == NODE_COMPOUND_LIT || en->tag == NODE_CALL || en->tag == NODE_MEMBER) {
        return true;
    }
    if (en->tag == NODE_INDEX || (en->tag == NODE_UNOP && en->aux.op == TK_STAR)) {
        ZeroCCASTNode *base = zero_cc_ast_get(arena, en->left);
        if (base && base->tag == NODE_IDENT && base->s.str) {
            const ZeroCCType *t = zc_init_object_type(c, base->s.str);
            if (t && t->base) {
                return t->base->tag == TYPE_STRUCT || t->base->tag == TYPE_UNION;
            }
        }
        return false;
    }
    if (en->tag == NODE_ASSIGN) return zc_init_elem_is_struct(c, arena, en->left, depth + 1);
    if (en->tag == NODE_COMMA) return zc_init_elem_is_struct(c, arena, en->right, depth + 1);
    if (en->tag == NODE_TERNARY) {
        return zc_init_elem_is_struct(c, arena, en->right, depth + 1) ||
               zc_init_elem_is_struct(c, arena, (ASTRef)en->aux.alt, depth + 1);
    }
    return false;
}

/* A member access or call is a whole record only if its type is one:
 * `v.a` and `f()` returning int fill a single leaf. Members are typed from
 * the tokens at pos; a call of unknown type (indirect) stays whole. */
static bool zc_init_value_is_scalar(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                    size_t pos) {
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    while (n && (n->tag == NODE_COMMA || n->tag == NODE_ASSIGN)) {
        ref = n->tag == NODE_COMMA ? n->right : n->left;
        n = zero_cc_ast_get(arena, ref);
        pos = zc_init_value_operand(c, pos);
    }
    if (!n || (n->tag != NODE_MEMBER && n->tag != NODE_CALL)) return false;
    ZeroCCType walked;
    const ZeroCCType *t = zc_init_expr_type(c, arena, ref, 0);
    if (!t && n->tag == NODE_MEMBER) {
        size_t saved = c->lex.token_pos;
        walked = zero_cc_type_of_equality(c, &pos);
        c->lex.token_pos = saved;
        t = &walked;
    }
    return t && !t->is_complex && t->tag != TYPE_VOID && t->tag != TYPE_STRUCT &&
           t->tag != TYPE_UNION && t->size > 0;
}

/* Sprint 932: insert stamped zero stores for union regions whose
 * initialized member switched (C11 6.7.9p19), in initializer order
 * before the switching element's own stores. */
static void zc_ast_append_union_zeros(ZeroCCASTArena *arena,
                                      const ZcUnionZero *zeros, size_t zero_count,
                                      ASTRef *head_expr, ASTRef *last_expr,
                                      size_t *elem_count) {
    for (size_t i = 0; i < zero_count; i++) {
        size_t off = zeros[i].off;
        size_t remaining = zeros[i].size;
        while (remaining > 0) {
            size_t chunk = 8;
            while (chunk > remaining || (off % chunk) != 0) chunk /= 2;
            ASTRef zr = zero_cc_ast_alloc_node(arena, NODE_INT);
            ZeroCCASTNode *zn = zero_cc_ast_get(arena, zr);
            zn->int_val = 0;
            zn->flags = NODE_FLAG_DESIGNATED;
            zn->desig_idx = ZC_INIT_ABS_STAMP(off, chunk);
            if (*head_expr == AST_NULL) *head_expr = zr;
            else if (*last_expr != AST_NULL) {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, *last_expr);
                if (ln) ln->next = zr;
            }
            *last_expr = zr;
            (*elem_count)++;
            off += chunk;
            remaining -= chunk;
        }
    }
}

static void zc_ast_apply_union_switch(ZcUnionTracker *tracker,
                                      const ZcInitTarget *tgt, bool whole_union,
                                      ZeroCCASTArena *arena,
                                      ASTRef *head_expr, ASTRef *last_expr,
                                      size_t *elem_count) {
    ZcUnionZero zeros[17];
    size_t zero_count = 0;
    zc_union_tracker_apply(tracker, tgt, zeros, &zero_count);
    if (whole_union)
        zc_union_tracker_apply_whole(tracker, &tgt->val_type, tgt->abs_off,
                                     zeros, &zero_count);
    zc_ast_append_union_zeros(arena, zeros, zero_count,
                              head_expr, last_expr, elem_count);
}

static ASTRef parse_brace_init_list_ast_impl(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                        ZeroCCType lit_type, size_t base_off,
                                        size_t *leaf_cursor, size_t *out_elem_count,
                                        ZcUnionTracker *tracker) {
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
        c->lex.token_pos++; /* consume '{' */
    }
    ASTRef head_expr = AST_NULL;
    ASTRef last_expr = AST_NULL;
    size_t elem_count = 0;

    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
        /* ---- designators: .field(.field2)*([i]) / [i..j] (shared engine) ---- */
        bool has_desig = false;
        bool is_range = false;
        int64_t desig_lo = 0, desig_hi = 0;
        size_t step = 0;
        ZcInitTarget tgt;
        memset(&tgt, 0, sizeof(tgt));
        bool desig_err = !zc_init_parse_designators(c, &c->lex.token_pos, &lit_type, base_off,
                                                    &tgt, &has_desig, &is_range,
                                                    &desig_lo, &desig_hi, &step);

        /* ---- positional: resolve via the shared leaf cursor ---- */
        if (!has_desig) {
            size_t cur = leaf_cursor ? *leaf_cursor : 0;
            if (!zc_init_resolve_positional(&lit_type, &cur, base_off, 0, &tgt,
                                            c->lex.tokens, c->lex.token_pos, c->lex.token_count)) {
                /* Excess elements (C99 6.7.9): warn and ignore the rest. */
                diag_report_warning_at_token(c, "excess elements in aggregate initializer");
                desig_err = true;
            }
        }
        if (desig_err) {
            /* Skip to the closing brace to keep recovery simple. */
            int depth = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) depth++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
                    if (depth == 0) break;
                    depth--;
                }
                c->lex.token_pos++;
            }
            break;
        }

        bool value_is_brace = (c->lex.token_pos < c->lex.token_count &&
                               c->lex.tokens[c->lex.token_pos].type == TK_LBRACE);
        /* Transparent grouping braces: a POSITIONAL scalar target with
         * braces does not introduce a new aggregate level (C99 6.7.9:
         * `int a[3] = {{1}, 2, {3}}`).  Designated scalar targets
         * (`.arr[i] = { v }`) take the sub-list path instead so ranges
         * re-apply the value per element. */
        bool transparent = value_is_brace && tgt.is_scalar && !has_desig;

        if (value_is_brace) {
            size_t sub_cursor = 0;
            size_t *sub_cursor_ptr = transparent ? leaf_cursor : &sub_cursor;
            ZeroCCType sub_type = transparent ? lit_type : tgt.val_type;
            size_t sub_base = transparent ? base_off : tgt.abs_off;
            size_t tok_start = c->lex.token_pos;
            size_t sub_count = 0;
            zc_ast_apply_union_switch(tracker, &tgt,
                                      !transparent && tgt.val_type.tag == TYPE_UNION,
                                      arena, &head_expr, &last_expr, &elem_count);
            ASTRef sub_head = parse_brace_init_list_ast_impl(c, arena, sub_type, sub_base,
                                                        sub_cursor_ptr, &sub_count, tracker);
            if (sub_head != AST_NULL) {
                if (head_expr == AST_NULL) {
                    head_expr = sub_head;
                } else if (last_expr != AST_NULL) {
                    ZeroCCASTNode *last_node = zero_cc_ast_get(arena, last_expr);
                    if (last_node) last_node->next = sub_head;
                }
                ASTRef cur_sub = sub_head;
                while (cur_sub != AST_NULL) {
                    last_expr = cur_sub;
                    ZeroCCASTNode *sn = zero_cc_ast_get(arena, cur_sub);
                    cur_sub = sn ? sn->next : AST_NULL;
                }
                elem_count += sub_count;
            }
            if (leaf_cursor && !transparent) {
                size_t cnt = is_range ? (size_t)(desig_hi - desig_lo + 1) : 1;
                zc_init_advance_cursor(leaf_cursor, has_desig, &tgt, has_desig ? cnt * tgt.advance : tgt.advance);
            }
            /* Range designator with a sub-aggregate value: re-parse the same
             * brace tokens for each element of the range (C99 6.7.9). */
            if (is_range && !transparent) {
                for (int64_t k = desig_lo + 1; k <= desig_hi; k++) {
                    c->lex.token_pos = tok_start;
                    sub_cursor = 0;
                    sub_count = 0;
                    if (tgt.val_type.tag == TYPE_UNION) {
                        ZcUnionZero zeros[1];
                        size_t zero_count = 0;
                        zc_union_tracker_apply_whole(
                            tracker, &tgt.val_type, base_off + (size_t)k * step,
                            zeros, &zero_count);
                        zc_ast_append_union_zeros(arena, zeros, zero_count,
                                                  &head_expr, &last_expr,
                                                  &elem_count);
                    }
                    ASTRef again = parse_brace_init_list_ast_impl(c, arena, sub_type,
                                                             base_off + (size_t)k * step,
                                                             &sub_cursor, &sub_count, tracker);
                    if (again != AST_NULL) {
                        if (head_expr == AST_NULL) {
                            head_expr = again;
                        } else if (last_expr != AST_NULL) {
                            ZeroCCASTNode *last_node = zero_cc_ast_get(arena, last_expr);
                            if (last_node) last_node->next = again;
                        }
                        ASTRef cur_sub = again;
                        while (cur_sub != AST_NULL) {
                            last_expr = cur_sub;
                            ZeroCCASTNode *sn = zero_cc_ast_get(arena, cur_sub);
                            cur_sub = sn ? sn->next : AST_NULL;
                        }
                        elem_count += sub_count;
                    }
                }
            }
        } else {
            /* ---- scalar value: string literal or expression ---- */
            bool stamped_any = false;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING &&
                tgt.arr_ctx_size > 0) {
                /* String literal filling a char / wchar_t array (C11 6.7.9p13):
                 * one stamped node per character/wchar_t (NUL included when it
                 * fits), starting at the value target. */
                zc_ast_apply_union_switch(tracker, &tgt, false, arena,
                                          &head_expr, &last_expr, &elem_count);
                const ZeroCCToken *stk = &c->lex.tokens[c->lex.token_pos];
                const char *sv = stk->allocated_str ? stk->allocated_str : stk->str_val;
                size_t sl = zero_cc_token_str_len(stk); /* may contain embedded NULs */
                size_t off_in_ctx = (tgt.abs_off >= tgt.arr_ctx_off) ?
                    (tgt.abs_off - tgt.arr_ctx_off) : 0;
                size_t cap = (off_in_ctx < tgt.arr_ctx_size) ?
                    (tgt.arr_ctx_size - off_in_ctx) : 0;
                c->lex.token_pos++;
                size_t width = zc_token_string_width(stk);
                if (width > 1) {
                    size_t copy_bytes = (sl + width <= cap) ? (sl + width) : cap;
                    size_t copy_words = copy_bytes / width;
                    size_t sl_words = sl / width;
                    for (size_t wi = 0; wi < copy_words; wi++) {
                        uint32_t wval = 0;
                        if (wi < sl_words) memcpy(&wval, sv + wi * width, width);
                        ASTRef br = zero_cc_ast_alloc_node(arena, NODE_INT);
                        ZeroCCASTNode *bn = zero_cc_ast_get(arena, br);
                        bn->line = (uint32_t)stk->line;
                        bn->col = (uint32_t)stk->col;
                        bn->int_val = (int64_t)(int32_t)wval;
                        bn->flags = NODE_FLAG_DESIGNATED;
                        bn->desig_idx = ZC_INIT_ABS_STAMP(tgt.abs_off + wi * width, width);
                        if (head_expr == AST_NULL) head_expr = br;
                        else if (last_expr != AST_NULL) {
                            ZeroCCASTNode *ln = zero_cc_ast_get(arena, last_expr);
                            if (ln) ln->next = br;
                        }
                        last_expr = br;
                        elem_count++;
                        stamped_any = true;
                    }
                    if (leaf_cursor) {
                        size_t str_adv = tgt.is_scalar ?
                            (tgt.in_member ? (tgt.arr_ctx_size / width) : copy_words) : tgt.advance;
                        zc_init_advance_cursor(leaf_cursor, has_desig, &tgt, str_adv);
                    }
                } else {
                    size_t copy = (sl + 1 <= cap) ? (sl + 1) : cap;
                    for (size_t bi = 0; bi < copy; bi++) {
                        ASTRef br = zero_cc_ast_alloc_node(arena, NODE_INT);
                        ZeroCCASTNode *bn = zero_cc_ast_get(arena, br);
                        bn->line = (uint32_t)stk->line;
                        bn->col = (uint32_t)stk->col;
                        bn->int_val = (bi < sl) ? (int64_t)(unsigned char)sv[bi] : 0;
                        bn->flags = NODE_FLAG_DESIGNATED;
                        bn->desig_idx = ZC_INIT_ABS_STAMP(tgt.abs_off + bi, 1);
                        if (head_expr == AST_NULL) head_expr = br;
                        else if (last_expr != AST_NULL) {
                            ZeroCCASTNode *ln = zero_cc_ast_get(arena, last_expr);
                            if (ln) ln->next = br;
                        }
                        last_expr = br;
                        elem_count++;
                        stamped_any = true;
                    }
                    if (leaf_cursor) {
                        /* A string fully consumes an aggregate char-array
                         * target (row / member) and a char-array member; into
                         * a top-level char-array element it consumes just the
                         * copied bytes. */
                        size_t str_adv = tgt.is_scalar ?
                            (tgt.in_member ? tgt.arr_ctx_size : copy) : tgt.advance;
                        zc_init_advance_cursor(leaf_cursor, has_desig, &tgt, str_adv);
                    }
                }
            }
            if (!stamped_any) {
                size_t value_pos = c->lex.token_pos;
                ASTRef elem = parse_assignment_ast(c, arena);
                if (elem != AST_NULL) {
                    /* Elided braces (C99 6.7.9p14): a scalar value into an
                     * aggregate target fills leaf `local_leaf` of that
                     * aggregate and consumes one leaf of the cursor. */
                    size_t off = tgt.abs_off;
                    size_t sz = tgt.scalar_sz;
                    size_t adv = tgt.advance;
                    bool is_bf = tgt.is_bitfield;
                    uint8_t boff = tgt.bit_offset;
                    uint8_t bw = tgt.bit_width;
                    bool lsso = false; /* bit-field unit stored big-endian (SSO) */
                    bool is_float_leaf = false;
                    bool is_struct_val = false;
                    if (!tgt.is_scalar && (tgt.val_type.tag == TYPE_STRUCT || tgt.val_type.tag == TYPE_UNION)) {
                        is_struct_val = zc_init_elem_is_struct(c, arena, elem, 0) &&
                                        !zc_init_value_is_scalar(c, arena, elem, value_pos);
                    }
                    /* Sprint 537: a whole-vector value into a vector
                     * member/element target consumes every lane (the
                     * lowering copies the object); treating it as an
                     * elided scalar lane stamped one lane width,
                     * advanced the cursor by one, and stored the
                     * vector's address bytes as lane data. */
                    bool is_vector_val = !tgt.is_scalar &&
                        tgt.val_type.tag == TYPE_USER_0 &&
                        zero_cc_type_is_vector(&tgt.val_type) &&
                        tgt.local_leaf == 0 &&
                        zc_init_elem_is_vector(c, arena, elem, 0);
                    if (is_vector_val) {
                        off = tgt.abs_off;
                        sz = tgt.val_type.size;
                        adv = tgt.advance;
                    } else if (is_struct_val) {
                        sz = tgt.val_type.size;
                    } else if (!tgt.is_scalar) {
                        size_t loff = 0, lsz = 0;
                        uint8_t lsso_unit = 0;
                        zc_object_resolve_scalar_leaf_bf(&tgt.val_type, tgt.local_leaf,
                                                         &loff, &lsz, &is_bf, &boff, &bw, NULL,
                                                         &lsso, &lsso_unit, NULL);
                        (void)zc_object_resolve_scalar_leaf(&tgt.val_type, tgt.local_leaf,
                                                            &loff, &lsz, &is_float_leaf);
                        off += loff;
                        sz = lsz ? lsz : 4;
                        adv = 1;
                    } else {
                        is_float_leaf = (tgt.val_type.tag == TYPE_FLOAT || tgt.val_type.tag == TYPE_DOUBLE);
                    }
                    /* Sprint 522: a whole-complex initializer (complex
                     * or scalar) consumes both leaves; see OKF. */
                    /* Sprint 753: stamp the complex object's own size
                     * (4 for _Complex _Float16), not a hardcoded 8. */
                    if (tgt.val_type.is_complex && tgt.local_leaf == 0) { off = tgt.abs_off; sz = tgt.val_type.size; adv = 2; }
                    if (sz > 8) sz = 8; if (sz == 0) sz = 4;
                    /* Sprint 450: the stamped access width must cover
                     * the whole field within its container - a packed
                     * field can cross its declared type's boundary
                     * (boff + bw beyond sz * 8), and the RMW load/store
                     * would truncate it. */
                    if (is_bf) {
                        size_t need = ((size_t)boff + bw + 7) / 8;
                        while (sz < need && sz < 8) sz *= 2;
                    }
                    /* Sprint 113: wide bit-field (boff + bw > 64, 16-byte
                     * unit) - the narrow BF stamp's 6-bit boff/bw fields
                     * cannot encode it; use the wide stamp (size code 4).
                     * The unit offset is 16-aligned, so the wide encoding
                     * is lossless up to 32 KB aggregates. */
                    bool wide_bf = is_bf && (boff + bw) > 64;
                    if (wide_bf) sz = 16;
                    /* Sprint 932: union member switch zeroes before the
                     * value store.  A whole-union object value counts as
                     * its own member; an elided scalar initializes the
                     * target's positional leaf instead. */
                    if (!is_struct_val && !is_vector_val && !tgt.is_scalar)
                        zc_init_collect_positional_crossings(&tgt.val_type,
                                                             tgt.local_leaf,
                                                             tgt.abs_off, &tgt);
                    zc_ast_apply_union_switch(
                        tracker, &tgt,
                        is_struct_val && tgt.val_type.tag == TYPE_UNION,
                        arena, &head_expr, &last_expr, &elem_count);
                    for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                        ASTRef node_ref = (k == 0) ? elem : zero_cc_ast_clone(arena, elem, arena);
                        ZeroCCASTNode *en = zero_cc_ast_get(arena, node_ref);
                        if (en) {
                            en->next = AST_NULL;
                            if (has_desig) en->flags |= NODE_FLAG_DESIGNATED;
                            if (is_float_leaf) en->flags |= NODE_FLAG_ABS_FLOAT;
                            if (!is_struct_val && !is_vector_val) {
                                if (zc_init_target_is_ext80(c, &tgt)) en->flags |= NODE_FLAG_ABS_EXT80;
                                if (zc_init_target_is_quad(c, &tgt)) en->flags |= NODE_FLAG_ABS_QUAD;
                            }
                            size_t e_off = off + (size_t)k * step;
                            en->desig_idx = wide_bf ? ZC_INIT_WIDE_BF_STAMP(e_off, boff, bw)
                              : (is_bf ? ZC_INIT_BF_STAMP(e_off, sz, boff, bw)
                                       : ZC_INIT_ABS_STAMP(e_off, sz));
                        }
                        if (head_expr == AST_NULL) head_expr = node_ref;
                        else if (last_expr != AST_NULL) {
                            ZeroCCASTNode *last_node = zero_cc_ast_get(arena, last_expr);
                            if (last_node) last_node->next = node_ref;
                        }
                        last_expr = node_ref;
                        elem_count++;
                    }
                    if (leaf_cursor) {
                        size_t cnt = is_range ? (size_t)(desig_hi - desig_lo + 1) : 1;
                        zc_init_advance_cursor(leaf_cursor, has_desig, &tgt, has_desig ? cnt * adv : adv);
                    }
                }
            }
        }

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
            c->lex.token_pos++;
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            /* Safety: if an element was not followed by ',' or '}' (e.g. GNU
             * `field: val` syntax or stray token), report an error and skip to
             * the closing brace instead of looping forever. */
            diag_report_error_at_token(c, "unexpected token in brace initializer");
            int depth = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) depth++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
                    if (depth == 0) break;
                    depth--;
                }
                c->lex.token_pos++;
            }
            break;
        }
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
        c->lex.token_pos++;
    }
    if (out_elem_count) *out_elem_count = elem_count;
    return head_expr;
}

ASTRef parse_brace_init_list_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCType lit_type, size_t base_off,
                                 size_t *leaf_cursor, size_t *out_elem_count) {
    ZcUnionTracker tracker;
    zc_union_tracker_init(&tracker);
    ASTRef head = parse_brace_init_list_ast_impl(c, arena, lit_type, base_off,
                                                 leaf_cursor, out_elem_count,
                                                 &tracker);
    zc_union_tracker_free(&tracker);
    return head;
}

static inline ASTRef zc_offsetof_binop(ZeroCCASTArena *arena, ASTRef left, ASTRef right, uint32_t op) {
    ZeroCCASTNode *ln = zero_cc_ast_get(arena, left);
    ZeroCCASTNode *rn = zero_cc_ast_get(arena, right);
    if (ln && rn && ln->tag == NODE_INT && rn->tag == NODE_INT) {
        if (op == (uint32_t)TK_PLUS) {
            ln->int_val += rn->int_val;
            return left;
        } else if (op == (uint32_t)TK_STAR) {
            ln->int_val *= rn->int_val;
            return left;
        }
    }
    ASTRef bin_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
    ZeroCCASTNode *bn = zero_cc_ast_get(arena, bin_ref);
    bn->left = left;
    bn->right = right;
    bn->aux.op = op;
    return bin_ref;
}

static ASTRef parse_builtin_offsetof_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        c->lex.token_pos++;
    }
    ZeroCCType ty = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
        c->lex.token_pos++;
    }

    ASTRef offset_expr = zero_cc_ast_alloc_node(arena, NODE_INT);
    zero_cc_ast_get(arena, offset_expr)->int_val = 0;

    ZeroCCType cur_ty = ty;

    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_DOT) {
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            const char *mname = c->lex.tokens[c->lex.token_pos].str_val;
            c->lex.token_pos++;
            bool found = false;
            if (cur_ty.tag == TYPE_STRUCT || cur_ty.tag == TYPE_UNION) {
                for (size_t m = 0; m < cur_ty.member_count; m++) {
                    if (strcmp(cur_ty.members[m].name, mname) == 0) {
                        int64_t m_off = (int64_t)cur_ty.members[m].offset;
                        if (m_off != 0) {
                            ASTRef off_node = zero_cc_ast_alloc_node(arena, NODE_INT);
                            zero_cc_ast_get(arena, off_node)->int_val = m_off;
                            offset_expr = zc_offsetof_binop(arena, offset_expr, off_node, (uint32_t)TK_PLUS);
                        }
                        if (cur_ty.members[m].base && (cur_ty.members[m].tag == TYPE_STRUCT || cur_ty.members[m].tag == TYPE_UNION)) {
                            cur_ty = *cur_ty.members[m].base;
                        } else if (cur_ty.members[m].base && cur_ty.members[m].tag == TYPE_ARRAY) {
                            cur_ty.base = cur_ty.members[m].base;
                            cur_ty.tag = TYPE_ARRAY;
                            cur_ty.size = cur_ty.members[m].size;
                            cur_ty.is_vla = cur_ty.members[m].is_vla;
                            cur_ty.vla_dim = cur_ty.members[m].vla_dim;
                        } else {
                            cur_ty.tag = cur_ty.members[m].tag;
                            cur_ty.size = cur_ty.members[m].size;
                            cur_ty.base = cur_ty.members[m].base;
                            cur_ty.is_vla = cur_ty.members[m].is_vla;
                            cur_ty.vla_dim = cur_ty.members[m].vla_dim;
                            cur_ty.member_count = 0;
                        }
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
            c->lex.token_pos++; /* consume '[' */
            ASTRef idx_ast = parse_assignment_ast(c, arena);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                c->lex.token_pos++; /* consume ']' */
            }
            ASTRef stride_ast = AST_NULL;
            if (cur_ty.base && cur_ty.base->is_vla && cur_ty.base->vla_dim != 0) {
                size_t sub_elem_sz = (cur_ty.base->size > 0) ? cur_ty.base->size : 4;
                ASTRef sub_sz_node = zero_cc_ast_alloc_node(arena, NODE_INT);
                zero_cc_ast_get(arena, sub_sz_node)->int_val = (int64_t)sub_elem_sz;
                stride_ast = zc_offsetof_binop(arena, (ASTRef)cur_ty.base->vla_dim, sub_sz_node, (uint32_t)TK_STAR);
            } else {
                size_t elem_sz = (cur_ty.base && cur_ty.base->size > 0) ? cur_ty.base->size : (cur_ty.size > 0 ? cur_ty.size : 4);
                stride_ast = zero_cc_ast_alloc_node(arena, NODE_INT);
                zero_cc_ast_get(arena, stride_ast)->int_val = (int64_t)elem_sz;
            }
            ASTRef term = zc_offsetof_binop(arena, idx_ast, stride_ast, (uint32_t)TK_STAR);
            offset_expr = zc_offsetof_binop(arena, offset_expr, term, (uint32_t)TK_PLUS);
            if (cur_ty.base) {
                cur_ty = *cur_ty.base;
            }
        } else {
            break;
        }
    }

    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
        c->lex.token_pos++;
    }
    return offset_expr;
}

/* `({ ...; l: x; })` has the value of x: rewrite to `l: ;` then `x;`. */
static void zc_unwrap_final_label(ZeroCCASTArena *arena, ASTRef block_ref) {
    ZeroCCASTNode *block = zero_cc_ast_get(arena, block_ref);
    ZeroCCASTNode *last = block && block->left != AST_NULL ? zero_cc_ast_get(arena, block->left) : NULL;
    while (last && last->next != AST_NULL) last = zero_cc_ast_get(arena, last->next);
    while (last && last->tag == NODE_LABEL && last->left != AST_NULL) {
        ZeroCCASTNode *inner = zero_cc_ast_get(arena, last->left);
        if (!inner || (inner->tag != NODE_EXPR_STMT && inner->tag != NODE_LABEL)) return;
        last->next = last->left, last->left = AST_NULL;
        last = inner;
    }
}

/* Primary Expressions: literals, identifiers, parenthesized expressions */
ASTRef parse_primary_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    if (c->lex.token_pos >= c->lex.token_count) return AST_NULL;
    ZeroCCToken *tok = &c->lex.tokens[c->lex.token_pos];

    /* GNU `__extension__` (a marker for diagnostics of non-ISO syntax):
     * a no-op prefix in expression position - consume and re-dispatch
     * (e.g. `(T) (__extension__ 1.0iF)`, c-torture compile/pr54559). */
    if (tok->type == TK_IDENT &&
        strcmp(tok->str_val, "__extension__") == 0) {
        c->lex.token_pos++;
        return parse_primary_ast(c, arena);
    }

    /* Switch for simple primary tokens */
    switch (tok->type) {
        case TK_NUM: {
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            n->int_val = tok->num_val;
            /* Save the literal's type suffix (bit0=u, bit1=l, bit2=ll):
             * C11 6.4.4.1 - the suffix fixes the literal's type even when
             * the value fits in a narrower type (1ULL is long long, not
             * int). Consumers: zero_cc_operand_int_width (C99 width
             * semantics) and literal-type inference. */
            n->flags = (uint16_t)(tok->int_suffix | zc_decimal_width_suffix(c, tok));
            return ref;
        }

        case TK_CHAR_LIT: {
            /* Character constant: value and prefix type from the lexer */
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            n->int_val = tok->num_val;
            n->flags = (uint16_t)tok->int_suffix;
            if (tok->num_val >= 0 || tok->int_suffix) return ref;
            /* A negative value in a NODE_INT reads as a wrapped unsigned
             * literal, so spell '\xff' as the negation of 1. */
            n->int_val = -tok->num_val;
            ASTRef neg = zero_cc_ast_alloc_node(arena, NODE_UNOP);
            ZeroCCASTNode *un = zero_cc_ast_get(arena, neg);
            un->line = (uint32_t)tok->line;
            un->col = (uint32_t)tok->col;
            un->left = ref;
            un->aux.op = TK_MINUS;
            return neg;
        }

        case TK_FLOAT: {
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_FLOAT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            n->float_val = tok->float_val;
            /* Literal type suffix (bit0=f, bit1=l, bit3=imaginary) lives in
             * flags: aux.extra is reused by the semantic pass for the
             * attached TypeInfo pointer and would clobber it. */
            n->flags = (uint16_t)tok->int_suffix;
            /* Quad literals (Q / f128 / f64x suffix): the lexer's
             * double cannot hold the value, so intern the binary128
             * pattern the lexer computed into the token. */
            if (((tok->int_suffix & 32) && !(tok->int_suffix & 1)) ||
                (tok->int_suffix & 128) || (tok->int_suffix & 2)) {
                n->quad_idx = zc_intern_wide_literal(c, tok->quad_lo, tok->quad_hi);
            }
            if (tok->dec_width) {
                /* Width code in flags bits 8-9 (1=32, 2=64, 3=128). */
                n->flags |= (uint16_t)((tok->dec_width == 32 ? 1 : tok->dec_width == 64 ? 2 : 3) << 8);
                n->dec_idx = zc_intern_wide_literal(c, tok->dec_lo, tok->dec_hi);
            } else if (tok->int_suffix & 2) {
                n->ext80_idx = zc_intern_wide_literal(c, tok->ext80_sig, tok->ext80_sign_exp);
            }
            return ref;
        }

        case TK_STRING: {
            bool is_wide = tok->is_wide;
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_STRING);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            if (is_wide) n->flags |= NODE_FLAG_WIDE | (tok->int_suffix ? NODE_STRING_UNSIGNED : 0);
            if (tok->is_utf16) n->flags |= NODE_STRING_UTF16;
            const char *s = tok->allocated_str ? tok->allocated_str : tok->str_val;
            size_t sl = zero_cc_token_str_len(tok); /* may contain embedded NULs */
            /* Intern short strings (allocated_str is already stable heap); the
             * length-aware copy preserves embedded NUL bytes. */
            n->s.str = (tok->allocated_str) ? s : zero_cc_intern_string_len(c, s, sl);
            n->s_len = sl;
            return ref;
        }

        case TK_NULLPTR: {
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_NULLPTR);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            return ref;
        }

        case TK_TRUE:
        case TK_FALSE: {
            /* A `true`/`false` followed by `(` is a CALL to a function
             * named true/false (C: they are identifiers unless <stdbool.h>
             * is included - c-torture execute/loop-9).  Emit an identifier
             * so the postfix call handling wraps it in NODE_CALL. */
            if (c->lex.token_pos + 1 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN) {
                c->lex.token_pos++;
                ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_IDENT);
                ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
                n->s.str = zero_cc_intern_string(c, tok->str_val);
                n->line = (uint32_t)tok->line;
                n->col = (uint32_t)tok->col;
                return ref;
            }
            c->lex.token_pos++;
            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_BOOL);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            n->int_val = (tok->type == TK_TRUE) ? 1 : 0;
            return ref;
        }

        case TK_IDENT: {
            c->lex.token_pos++;
            /* Check for __builtin_offsetof(type, member) */
            if (strcmp(tok->str_val, "__builtin_offsetof") == 0) {
                return parse_builtin_offsetof_ast(c, arena);
            }

            /* Check for __builtin_types_compatible_p(type1, type2) */
            if (strcmp(tok->str_val, "__builtin_types_compatible_p") == 0) {
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) c->lex.token_pos++;
                ZeroCCType t1 = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                ZeroCCType t2 = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
                bool compat = zero_cc_types_compatible_builtin(t1, t2);
                ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
                ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
                n->line = (uint32_t)tok->line;
                n->col = (uint32_t)tok->col;
                n->int_val = compat ? 1 : 0;
                return ref;
            }

            /* __builtin_convertvector(expr, dest_type) - GNU vector conversion.
             * The second argument is a TYPE name, not an expression (c-torture
             * compile/pr96426: `__builtin_convertvector (*v, W);` where W is a
             * vector typedef). Parse the source as an assignment expression
             * (stops at the top-level comma), then the destination type name,
             * and lower as a cast - same-size vectors reinterpret bit-for-bit. */
            if (strcmp(tok->str_val, "__builtin_convertvector") == 0) {
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) c->lex.token_pos++;
                ASTRef src_ref = parse_assignment_ast(c, arena);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                ZeroCCType cv_dt = zero_cc_parse_type_name(c);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
                ASTRef cv_ref = zero_cc_ast_alloc_node(arena, NODE_CAST);
                ZeroCCASTNode *cv_n = zero_cc_ast_get(arena, cv_ref);
                cv_n->line = (uint32_t)tok->line;
                cv_n->col = (uint32_t)tok->col;
                cv_n->left = src_ref;
                if (c->sem_ctx && c->sem_ctx->perm_arena) {
                    TypeInfo *cv_ti = zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, cv_dt);
                    ast_node_set_typeinfo(c, cv_n, cv_ti);
                }
                return cv_ref;
            }

            /* Check for __builtin_va_arg(ap, type) - special variadic argument extraction */
            if (strcmp(tok->str_val, "__builtin_va_arg") == 0) {
                c->lex.token_pos++; /* skip __builtin_va_arg */
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) c->lex.token_pos++; /* skip '(' */

                ASTRef va_arg_ref = zero_cc_ast_alloc_node(arena, NODE_VA_ARG);
                ZeroCCASTNode *va_arg_node = zero_cc_ast_get(arena, va_arg_ref);

                /* Parse the va_list argument */
                ASTRef ap_ref = parse_assignment_ast(c, arena);
                va_arg_node = zero_cc_ast_get(arena, va_arg_ref);
                va_arg_node->left = ap_ref;

                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++; /* skip ',' */

                /* Parse the type (e.g., int, double, char*, StructName) */
                ZeroCCType va_t = zero_cc_parse_type_name(c);
                va_arg_node = zero_cc_ast_get(arena, va_arg_ref);
                va_arg_node->aux.extra = 0;
                if (c->sem_ctx && c->sem_ctx->perm_arena) {
                    TypeInfo *va_ti = zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, va_t);
                    size_t off = arena_index_of(c->sem_ctx->perm_arena, va_ti);
                    if (off != (size_t)-1) {
                        va_arg_node->aux.step = (uint32_t)(off + 1);
                    }
                }

                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++; /* skip ')' */
                return va_arg_ref;
            }

            /* Check for __builtin_va_start(ap, last) - special variadic start initialization */
            if (strcmp(tok->str_val, "__builtin_va_start") == 0) {
                c->lex.token_pos++; /* skip __builtin_va_start */
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) c->lex.token_pos++; /* skip '(' */

                ASTRef va_start_ref = zero_cc_ast_alloc_node(arena, NODE_VA_START);
                ZeroCCASTNode *va_start_node = zero_cc_ast_get(arena, va_start_ref);

                /* Parse the va_list argument (ap) */
                va_start_node->left = parse_assignment_ast(c, arena);

                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                    c->lex.token_pos++; /* skip ',' */
                    /* Parse the last fixed argument */
                    va_start_node->right = parse_assignment_ast(c, arena);
                } else {
                    va_start_node->right = AST_NULL;
                }

                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++; /* skip ')' */

                return va_start_ref;
            }

            ZeroCCEnumConst *ec = zero_cc_find_local(c, tok->str_val) ? NULL : zero_cc_find_enum_const(c, tok->str_val);
            if (ec) {
                ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
                ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
                n->line = (uint32_t)tok->line;
                n->col = (uint32_t)tok->col;
                n->int_val = ec->value;
                n->flags = 32u; /* enum constant */
                return ref;
            }

            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_IDENT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->line = (uint32_t)tok->line;
            n->col = (uint32_t)tok->col;
            /* Intern: tok->str_val dies when the token buffer grows */
            n->s.str = zero_cc_intern_string(c, tok->str_val);
            n->s_len = strlen(n->s.str);
            return ref;
        }

        /* Fall through to handle complex cases */
        case TK_GENERIC:
        case TK_LPAREN:
            break;

        default:
            return AST_NULL;
    }

    /* Complex cases requiring lookahead and nested parsing */

    /* C11 _Generic compile-time selection */
    if (tok->type == TK_GENERIC) {
        size_t sel_pos = 0, end_pos = 0;
        if (zero_cc_generic_select_span(c, &c->lex.token_pos, &sel_pos, &end_pos)) {
            c->lex.token_pos = sel_pos;
            ASTRef selected_expr = parse_assignment_ast(c, arena);
            c->lex.token_pos = end_pos;
            return selected_expr;
        }
        return AST_NULL;
    }

    /* Parenthesized expressions, statement expressions, and casts */
    if (tok->type == TK_LPAREN) {
        if (c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_LBRACE) {
            /* GNU Statement Expression: ({ ... }) */
            uint32_t line = (uint32_t)tok->line;
            uint32_t col = (uint32_t)tok->col;
            c->lex.token_pos++; /* consume '('; next token is '{' */
            ASTRef block_ref = zero_cc_parse_stmt_ast(c, arena, c->sem_ctx);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                c->lex.token_pos++; /* consume ')' */
            } else {
                diag_report_error_at_token(c, "expected ')' after statement expression");
            }
            zc_unwrap_final_label(arena, block_ref);
            ASTRef se_ref = zero_cc_ast_alloc_node(arena, NODE_STMT_EXPR);
            ZeroCCASTNode *se_node = zero_cc_ast_get(arena, se_ref);
            if (se_node) {
                se_node->line = line;
                se_node->col = col;
                se_node->left = block_ref;
            }
            return se_ref;
        }
        size_t cast_start = c->lex.token_pos;
        int cast_type_at = (c->lex.token_pos + 1 < c->lex.token_count) ? (int)(c->lex.token_pos + 1) : -1;
        if (cast_type_at >= 0 && c->lex.tokens[cast_type_at].type == TK_IDENT &&
            strcmp(c->lex.tokens[cast_type_at].str_val, "__zc_vector_size__") == 0) {
            /* ( __zc_vector_size__(N) type ){...} - vector marker cast: skip
             * the marker's balanced paren group, then check the specifier. */
            int mp = 0;
            cast_type_at++;
            if (cast_type_at >= (int)c->lex.token_count || c->lex.tokens[cast_type_at].type != TK_LPAREN) {
                cast_type_at = -1;
            } else {
                while (cast_type_at < (int)c->lex.token_count) {
                    if (c->lex.tokens[cast_type_at].type == TK_LPAREN) mp++;
                    else if (c->lex.tokens[cast_type_at].type == TK_RPAREN) { mp--; if (mp == 0) break; }
                    cast_type_at++;
                }
                if (cast_type_at >= (int)c->lex.token_count) cast_type_at = -1;
                else cast_type_at++;  /* token after the marker's ')' */
            }
            while (cast_type_at >= 0 && cast_type_at < (int)c->lex.token_count &&
                   c->lex.tokens[cast_type_at].type == TK_STAR) cast_type_at++;
        }
        if (cast_type_at >= 0 && cast_type_at < (int)c->lex.token_count &&
            is_type_specifier_at(c, cast_type_at, c->lex.tokens[cast_type_at].type)) {
            size_t type_pos = cast_start + 1;
            ZeroCCType lit_type = zero_cc_parse_type_name_at_pos(c, &type_pos);
            if (type_pos < c->lex.token_count && c->lex.tokens[type_pos].type == TK_RPAREN) {
                size_t after_rparen = type_pos + 1;
                if (after_rparen < c->lex.token_count && c->lex.tokens[after_rparen].type == TK_LBRACE) {
                    /* Compound literal: (type){ ... } */
                    c->lex.token_pos = after_rparen; /* at '{' */
                    size_t elem_count = 0;
                    size_t cl_top_cursor = 0;
                    ASTRef head_expr = parse_brace_init_list_ast(c, arena, lit_type, 0,
                                                                 &cl_top_cursor, &elem_count);

                    if (lit_type.tag == TYPE_ARRAY) {
                        if (lit_type.array_len == 0) {
                            lit_type.array_len = elem_count > 0 ? elem_count : 1;
                        }
                        size_t unit_sz = (lit_type.base && lit_type.base->size > 0) ? lit_type.base->size : 4;
                        lit_type.size = unit_sz * lit_type.array_len;
                        lit_type.align = (lit_type.base && lit_type.base->align > 0) ? lit_type.base->align : 4;
                    } else if (lit_type.tag != TYPE_STRUCT && lit_type.tag != TYPE_UNION) {
                        if (lit_type.size == 0) lit_type.size = 4;
                        if (lit_type.align == 0) lit_type.align = 4;
                    }

                    static uint32_t s_clit_id = 0;
                    char clit_name[48];
                    snprintf(clit_name, sizeof(clit_name), "__clit_%u", s_clit_id++);
                    ZeroCCSym *sym = zero_cc_add_local(c, clit_name, lit_type);
                    if (sym && lit_type.is_static) {
                        sym->is_static_local = true;
                        sym->static_addr_taken = true;
                        zero_cc_static_local_register(c, sym);
                        if (lit_type.is_constexpr) sym->is_const = true;
                        size_t cur = c->lex.token_pos;
                        c->lex.token_pos = after_rparen;
                        zero_cc_static_local_patch_init(c, sym);
                        c->lex.token_pos = cur;
                    }

                    ASTRef comp_ref = zero_cc_ast_alloc_node(arena, NODE_COMPOUND_LIT);
                    ZeroCCASTNode *cn = zero_cc_ast_get(arena, comp_ref);
                    cn->left = head_expr;
                    if (sym) {
                        cn->s.str = zero_cc_intern_string(c, sym->name);
                        cn->s_len = strlen(sym->name);
                        cn->aux.step = (uint32_t)((size_t)(sym - c->loc.syms)) + 1;
                    }
                    if (c->sem_ctx && c->sem_ctx->perm_arena) {
                        TypeInfo *ti = zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, lit_type);
                        ast_node_set_typeinfo(c, cn, ti);
                    }
                    return comp_ref;
                }
                /* It's a cast: create NODE_CAST with the expression */
                c->lex.token_pos = after_rparen;
                ASTRef cast_ref = zero_cc_ast_alloc_node(arena, NODE_CAST);
                ZeroCCASTNode *cast_node = zero_cc_ast_get(arena, cast_ref);
                if (c->sem_ctx && c->sem_ctx->perm_arena) {
                    TypeInfo *ti = zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, lit_type);
                    ast_node_set_typeinfo(c, cast_node, ti);
                }
                /* Parse the expression to be cast. C11 6.5.4: the cast operand is
                 * another cast-expression (a unary-expression), NOT a full
                 * assignment-expression. Using parse_unary_ast keeps `(int)x == 1`
                 * grouped as `((int)x) == 1` instead of `(int)(x == 1)`. */
                cast_node->left = parse_unary_ast(c, arena);
                return cast_ref;
            }
            c->lex.token_pos = cast_start;
        }
        if (c->expr.depth >= 150) {
            diag_report_error_at_token(c, "expression nesting depth exceeds parser limit");
            c->diag.had_error = 1;
            c->lex.token_pos++;
            return AST_NULL;
        }

        c->lex.token_pos++;
        c->expr.depth++;
        /* C99 6.5.9: a parenthesized expression must contain an expression.
         * `()` is not a valid expression — GCC: "expected expression before
         * ')' token". Rejecting it at the parse level (Sprint 151 side
         * finding: an empty () used to lower to an undefined-value temp,
         * which made differential tests non-deterministic at -O0). */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            diag_report_error_at_token(c, "expected expression before ')' token");
            c->diag.had_error = 1;
            c->expr.depth--;
            c->lex.token_pos++; /* consume ')' */
            return AST_NULL;
        }
        ASTRef inner = parse_expr_ast_internal(c, arena);
        c->expr.depth--;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }
        return inner;
    }

    return AST_NULL;
}

/* Postfix Expressions: a(params), a[i], a.mem, a->mem, a++, a-- */
ASTRef parse_postfix_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    ASTRef expr = parse_primary_ast(c, arena);
    if (expr == AST_NULL) return AST_NULL;

    while (c->lex.token_pos < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;

        /* Function Call: expr(arg1, arg2, ...) */
        if (t == TK_LPAREN) {
            /* Record the call position (the '(' token) so call-site
             * diagnostics (e.g. argument-count errors) carry file:line:col. */
            uint32_t call_line = (uint32_t)c->lex.tokens[c->lex.token_pos].line;
            uint32_t call_col = (uint32_t)c->lex.tokens[c->lex.token_pos].col;
            c->lex.token_pos++;
            ASTRef call_ref = zero_cc_ast_alloc_node(arena, NODE_CALL);
            ZeroCCASTNode *call_node = zero_cc_ast_get(arena, call_ref);
            call_node->line = call_line;
            call_node->col = call_col;
            call_node->left = expr;

            ASTRef last_arg = AST_NULL;
            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
                size_t arg_start = c->lex.token_pos;
                ASTRef arg = parse_assignment_ast(c, arena);
                if (arg == AST_NULL && c->lex.token_pos == arg_start) {
                    /* No progress: the argument list is malformed (e.g. a
                     * dangling postfix operator).  Report and synchronize
                     * to the matching ')' instead of spinning forever. */
                    diag_report_error_at_token(c, "expected expression in argument list");
                    c->diag.had_error = 1;
                    int paren_depth = 0;
                    while (c->lex.token_pos < c->lex.token_count) {
                        ZeroCCTokType st = c->lex.tokens[c->lex.token_pos].type;
                        if (st == TK_LPAREN) paren_depth++;
                        else if (st == TK_RPAREN) {
                            if (paren_depth == 0) { c->lex.token_pos++; break; }
                            paren_depth--;
                        }
                        c->lex.token_pos++;
                    }
                    break;
                }
                if (arg != AST_NULL) {
                    if (call_node->right == AST_NULL) {
                        call_node->right = arg;
                    } else if (last_arg != AST_NULL) {
                        ZeroCCASTNode *last_node = zero_cc_ast_get(arena, last_arg);
                        last_node->next = arg;
                    }
                    last_arg = arg;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            expr = call_ref;
            continue;
        }

        /* Array Indexing: expr[index] */
        if (t == TK_LBRACKET) {
            c->lex.token_pos++;
            ASTRef idx = parse_expr_ast_internal(c, arena);
            if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
            ASTRef idx_ref = zero_cc_ast_alloc_node(arena, NODE_INDEX);
            ZeroCCASTNode *in = zero_cc_ast_get(arena, idx_ref);
            in->left = expr;
            in->right = idx;
            expr = idx_ref;
            continue;
        }

        /* Member Access: expr.mem or expr->mem */
        if (t == TK_DOT || t == TK_ARROW) {
            bool is_arrow = (t == TK_ARROW);
            c->lex.token_pos++;
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                ASTRef mem_ref = zero_cc_ast_alloc_node(arena, NODE_MEMBER);
                ZeroCCASTNode *mn = zero_cc_ast_get(arena, mem_ref);
                mn->line = (uint32_t)c->lex.tokens[c->lex.token_pos].line;
                mn->col = (uint32_t)c->lex.tokens[c->lex.token_pos].col;
                mn->left = expr;
                mn->flags = is_arrow ? 1 : 0;
                mn->s.str = zero_cc_intern_string(c, c->lex.tokens[c->lex.token_pos].str_val);
                mn->s_len = strlen(mn->s.str);
                c->lex.token_pos++;
                expr = mem_ref;
                continue;
            }
        }

        /* Postfix Increment / Decrement: expr++, expr-- */
        if (t == TK_INC || t == TK_DEC) {
            c->lex.token_pos++;
            ASTRef un_ref = zero_cc_ast_alloc_node(arena, NODE_UNOP);
            ZeroCCASTNode *un = zero_cc_ast_get(arena, un_ref);
            un->left = expr;
            un->aux.op = (uint32_t)t;
            un->flags = 1; /* postfix flag */
            expr = un_ref;
            continue;
        }

        break;
    }
    return expr;
}

static TypeInfo *zc_sizeof_typeinfo(ZeroCCCompiler *c) {
    if (!c->sem_ctx || !c->sem_ctx->perm_arena) return NULL;
    return zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, zc_target_size_type(c));
}

static ASTRef zc_sizeof_as_size_t(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef expr, TypeInfo *type) {
    if (!type) return expr;
    ASTRef cast = zero_cc_ast_alloc_node(arena, NODE_CAST);
    ZeroCCASTNode *node = zero_cc_ast_get(arena, cast);
    ast_node_set_typeinfo(c, node, type);
    node->left = expr;
    return cast;
}

/* Reparse only the outer array bounds that determine the size. Bounds
 * inside a pointer's pointee type do not change the pointer's size. */
static ASTRef zc_sizeof_type_array_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      const ZCTypeNameArray *array) {
    size_t end = array->after_bounds;
    size_t saved_pos = c->lex.token_pos;
    c->lex.token_pos = array->first_bound;
    ASTRef bytes = zero_cc_ast_alloc_node(arena, NODE_INT);
    zero_cc_ast_get(arena, bytes)->int_val = (int64_t)array->element_size;
    TypeInfo *size_type = zc_sizeof_typeinfo(c);
    bytes = zc_sizeof_as_size_t(c, arena, bytes, size_type);
    while (c->lex.token_pos < end && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
        c->lex.token_pos++;
        if (c->lex.token_pos == end || c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
            bytes = AST_NULL;
            break;
        }
        ASTRef bound = parse_assignment_ast(c, arena);
        if (bound == AST_NULL || c->lex.token_pos >= end ||
            c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
            bytes = AST_NULL;
            break;
        }
        c->lex.token_pos++;
        bound = zc_sizeof_as_size_t(c, arena, bound, size_type);
        ASTRef product = zero_cc_ast_alloc_node(arena, NODE_BINOP);
        ZeroCCASTNode *mul = zero_cc_ast_get(arena, product);
        mul->left = bytes;
        mul->right = bound;
        mul->aux.op = (uint32_t)TK_STAR;
        bytes = product;
    }
    if (c->lex.token_pos != end) bytes = AST_NULL;
    c->lex.token_pos = saved_pos;
    return bytes;
}

/* True when tokens [from, to) name a local with a runtime row dimension. */
static bool zc_sizeof_mentions_vm(ZeroCCCompiler *c, size_t from, size_t to) {
    for (size_t i = from; i < to && i < c->lex.token_count; i++) {
        if (c->lex.tokens[i].type != TK_IDENT) continue;
        const ZeroCCSym *s = zero_cc_find_local(c, c->lex.tokens[i].str_val);
        if (s && s->type.base && zc_type_chain_has_vla(*s->type.base)) return true;
    }
    return false;
}

/* Unary Expressions: +a, -a, !a, ~a, *a, &a, ++a, --a */
ASTRef parse_unary_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    if (c->lex.token_pos >= c->lex.token_count) return AST_NULL;
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;

    /* GNU complex part extractors without parentheses: `__real__ a[i]`,
     * `__imag x`.  The identifier is immediately followed by a primary
     * expression start; desugar to `__real(expr)` so the rest of the
     * pipeline (semantics + lowering) sees a plain call. */
    if (t == TK_IDENT && c->lex.token_pos + 1 < c->lex.token_count) {
        const char *pn = c->lex.tokens[c->lex.token_pos].str_val;
        if ((strcmp(pn, "__real__") == 0 || strcmp(pn, "__real") == 0 ||
             strcmp(pn, "__imag__") == 0 || strcmp(pn, "__imag") == 0)) {
            ZeroCCTokType nt = c->lex.tokens[c->lex.token_pos + 1].type;
            bool starts_operand = (nt == TK_IDENT || nt == TK_LPAREN ||
                                   nt == TK_LBRACKET || nt == TK_INT ||
                                   nt == TK_FLOAT || nt == TK_CHAR ||
                                   nt == TK_AMP || nt == TK_STAR ||
                                   nt == TK_BANG || nt == TK_TILDE ||
                                   nt == TK_MINUS || nt == TK_PLUS ||
                                   nt == TK_SIZEOF);
            if (starts_operand) {
                size_t call_line = c->lex.tokens[c->lex.token_pos].line;
                size_t call_col = c->lex.tokens[c->lex.token_pos].col;
                c->lex.token_pos++;
                /* Operand is a UNARY-level expression: `__real__ b != 2.0`
                 * must desugar to `(__real__ b) != 2.0`, not
                 * `__real__(b != 2.0)`.  parse_unary_ast also picks up
                 * postfix ops (b[i], b.m, f()). */
                ASTRef arg = parse_unary_ast(c, arena);
                if (arg != AST_NULL) {
                    ASTRef call_ref = zero_cc_ast_alloc_node(arena, NODE_CALL);
                    ZeroCCASTNode *call_node = zero_cc_ast_get(arena, call_ref);
                    call_node->line = (uint32_t)call_line;
                    call_node->col = (uint32_t)call_col;
                    /* Build the callee ident */
                    ASTRef callee_ref = zero_cc_ast_alloc_node(arena, NODE_IDENT);
                    ZeroCCASTNode *callee = zero_cc_ast_get(arena, callee_ref);
                    callee->line = (uint32_t)call_line;
                    callee->col = (uint32_t)call_col;
                    callee->s.str = zero_cc_intern_string(c, pn);
                    callee->s_len = strlen(callee->s.str);
                    call_node->left = callee_ref;
                    call_node->right = arg;
                    return call_ref;
                }
                return arg; /* malformed operand: hand back what we got */
            }
        }
    }

    /* Switch for unary operators */
    switch (t) {
        case TK_SIZEOF: {
            TypeInfo *size_type = zc_sizeof_typeinfo(c);
            size_t pos = c->lex.token_pos;
            pos++; /* consume TK_SIZEOF */
            size_t operand_pos = pos;
            bool has_paren = false;
            /* `sizeof ({...})`: that `(` belongs to the statement expression. */
            if (pos < c->lex.token_count && c->lex.tokens[pos].type == TK_LPAREN &&
                c->lex.tokens[pos + 1].type != TK_LBRACE) {
                has_paren = true;
                pos++;
            }
            ZeroCCType ty;
            bool is_type_operand = zero_cc_tok_is_type_start(c, pos);
            ZCTypeNameArray array = {0};
            /* Type operand (incl. `*` suffix) needs the type parser; the
             * expression grammar treats `*` as multiplication. */
            if (is_type_operand) {
                ty = zc_parse_type_name_with_array(c, &pos, has_paren ? &array : NULL);
            } else {
                int vla_local = -1;
                unsigned vla_strip = 1;
                size_t id_sz = zero_cc_sizeof_ident_size(c, &pos, has_paren, &vla_local, &vla_strip);
                if (id_sz == SIZE_MAX) {
                    /* Runtime VLA size (C99 6.5.3.4): the object's size is
                     * in a per-declaration frame slot (VLA param: dim value
                     * evaluated at entry; VLA local: allocation size written
                     * at the declaration). Emit slot / stripped-const-dims
                     * as a runtime expression. */
                    if (has_paren && pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RPAREN) pos++;
                    c->lex.token_pos = pos;
                    ASTRef slot_ref = zero_cc_ast_alloc_node(arena, NODE_VLA_SLOT);
                    ZeroCCASTNode *slotn = zero_cc_ast_get(arena, slot_ref);
                    slotn->int_val = (int64_t)vla_local;
                    if (vla_strip > 1) {
                        ASTRef d_ref = zero_cc_ast_alloc_node(arena, NODE_INT);
                        ZeroCCASTNode *dn = zero_cc_ast_get(arena, d_ref);
                        dn->int_val = (int64_t)vla_strip;
                        ASTRef div_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
                        ZeroCCASTNode *divn = zero_cc_ast_get(arena, div_ref);
                        divn->left = slot_ref;
                        divn->right = d_ref;
                        divn->aux.op = (uint32_t)TK_SLASH;
                        return zc_sizeof_as_size_t(c, arena, div_ref, size_type);
                    }
                    return zc_sizeof_as_size_t(c, arena, slot_ref, size_type);
                }
                if (id_sz > 0) {
                    if (has_paren && pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RPAREN) pos++;
                    c->lex.token_pos = pos;
                    ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
                    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
                    n->int_val = (int64_t)id_sz;
                    return zc_sizeof_as_size_t(c, arena, ref, size_type);
                }
                ty = has_paren ? zero_cc_type_of_equality(c, &pos) : zero_cc_type_of_unary(c, &pos);
            }
            /* `sizeof (a, b)` - comma operator inside the parens: the
             * operand's type is that of the LAST expression (C99 6.5.17). */
            if (has_paren) {
                while (pos < c->lex.token_count && c->lex.tokens[pos].type == TK_COMMA) {
                    pos++;
                    ty = zero_cc_type_of_equality(c, &pos);
                }
            }
            /* Sprint 981: C11 6.5.3.4p1 - sizeof shall not be applied
             * to a bit-field (was silently accepted). */
            if (ty.is_bitfield)
                diag_report_error_at_token(c, "'sizeof' applied to a bit-field");
            /* Compound literal operand: `sizeof (struct s){ 1, 2 }` - the
             * closing paren (if any) precedes the brace group; the value is
             * the type size. */
            bool sz_paren_done = false;
            {
                size_t probe = pos;
                if (has_paren && probe < c->lex.token_count &&
                    c->lex.tokens[probe].type == TK_RPAREN) {
                    probe++;
                }
                while (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_STAR) probe++;
                if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LBRACE) {
                    zc_complete_array_from_init(c, &ty, probe); /* `sizeof (T[]){...}` */
                    pos = probe;
                    int bd = 0;
                    while (pos < c->lex.token_count) {
                        if (c->lex.tokens[pos].type == TK_LBRACE) bd++;
                        else if (c->lex.tokens[pos].type == TK_RBRACE) {
                            bd--;
                            if (bd == 0) { pos++; break; }
                        }
                        pos++;
                    }
                    sz_paren_done = has_paren;
                }
            }
            if (has_paren && !sz_paren_done && pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RPAREN) pos++;
            if (!is_type_operand || sz_paren_done) {
                ty = zc_type_symbol_postfix(c, &pos, ty);
            }
            c->lex.token_pos = pos;
            size_t sz = ty.size;
            /* `sizeof (*p)[i]`, `sizeof *(p + 1)`: an expression over a
             * variably modified object may name a row, whose size is only
             * known from the lowered expression.  Keep the static size as the
             * answer for everything else. */
            if (!is_type_operand && !sz_paren_done && zc_sizeof_mentions_vm(c, operand_pos, pos)) {
                c->lex.token_pos = operand_pos;
                ASTRef operand = parse_unary_ast(c, arena);
                c->lex.token_pos = pos;
                ASTRef row_ref = zero_cc_ast_alloc_node(arena, NODE_VLA_SLOT);
                ZeroCCASTNode *rown = zero_cc_ast_get(arena, row_ref);
                rown->left = operand;
                rown->int_val = (int64_t)sz;
                return zc_sizeof_as_size_t(c, arena, row_ref, size_type);
            }
            /* A variably modified typedef element needs a size captured
             * at its declaration, rather than replaying its old bound here. */
            if (array.first_bound && !array.element_has_vla && ty.tag == TYPE_ARRAY &&
                !sz && !sz_paren_done) {
                ASTRef runtime_size = zc_sizeof_type_array_ast(c, arena, &array);
                if (runtime_size != AST_NULL) return runtime_size;
            }

            /* VLA typedef operand (`sizeof T` with `typedef double T[n][4];`):
             * the leaf size times every level's bound, runtime or constant. */
            if (ty.tag == TYPE_ARRAY && zc_typedef_vm_bounds_known(&ty)) {
                ASTRef total = AST_NULL, factor;
                const ZeroCCType *level = &ty;
                for (; level->tag == TYPE_ARRAY && level->base; level = level->base) {
                    if (level->is_vla) {
                        factor = (ASTRef)level->vla_dim;
                    } else {
                        factor = zero_cc_ast_alloc_node(arena, NODE_INT);
                        zero_cc_ast_get(arena, factor)->int_val = (int64_t)level->array_len;
                    }
                    if (total == AST_NULL) {
                        total = zero_cc_ast_alloc_node(arena, NODE_INT);
                        zero_cc_ast_get(arena, total)->int_val = 1;
                    }
                    total = zc_offsetof_binop(arena, total, factor, (uint32_t)TK_STAR);
                }
                factor = zero_cc_ast_alloc_node(arena, NODE_INT);
                zero_cc_ast_get(arena, factor)->int_val = (int64_t)(level->size > 0 ? level->size : 1);
                total = zc_offsetof_binop(arena, total, factor, (uint32_t)TK_STAR);
                return zc_sizeof_as_size_t(c, arena, total, size_type);
            }

            /* GNU variably-modified struct operand (`sizeof struct s`): the
             * static size is a placeholder layout - emit the runtime
             * re-layout with the real dimension(s). */
            if (ty.is_vla_struct) {
                const ZeroCCType *svs = &ty;
                const char *svs_tag = ty.struct_name;
                ZeroCCType *reg = ty.struct_name[0] ? zero_cc_find_struct(c, ty.struct_name) : NULL;
                if (reg) { svs = reg; svs_tag = reg->struct_name; }
                ASTRef sr = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, svs, svs_tag);
                if (sr != AST_NULL) return zc_sizeof_as_size_t(c, arena, sr, size_type);
            }

            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->int_val = (int64_t)sz;
            return zc_sizeof_as_size_t(c, arena, ref, size_type);
        }
        case TK_ALIGNOF: {
            size_t pos = c->lex.token_pos;
            pos++; /* consume TK_ALIGNOF */
            bool has_paren = false;
            if (pos < c->lex.token_count && c->lex.tokens[pos].type == TK_LPAREN) {
                has_paren = true;
                pos++;
            }
            ZeroCCType ty;
            if (zero_cc_tok_is_type_start(c, pos)) {
                ty = zero_cc_parse_type_name_at_pos(c, &pos);
            } else {
                size_t id_al = zero_cc_sizeof_ident_align(c, &pos, has_paren);
                if (id_al > 0) {
                    if (has_paren && pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RPAREN) pos++;
                    c->lex.token_pos = pos;
                    ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
                    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
                    n->int_val = (int64_t)id_al;
                    return ref;
                }
                ty = has_paren ? zero_cc_type_of_equality(c, &pos) : zero_cc_type_of_unary(c, &pos);
            }
            if (ty.is_bitfield)
                diag_report_error_at_token(c, "'_Alignof' applied to a bit-field");
            if (has_paren && pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RPAREN) pos++;
            c->lex.token_pos = pos;
            size_t align = ty.align ? ty.align : 1;

            ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_INT);
            ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
            n->int_val = (int64_t)align;
            return ref;
        }
        case TK_LOGAND: {
            /* GNU address of label extension: &&label */
            if (c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT) {
                uint32_t line = (uint32_t)c->lex.tokens[c->lex.token_pos].line;
                uint32_t col = (uint32_t)c->lex.tokens[c->lex.token_pos].col;
                const char *lbl_str = c->lex.tokens[c->lex.token_pos + 1].str_val;
                c->lex.token_pos += 2; /* consume '&&' and ident */
                ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_LABEL_ADDR);
                ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
                node->line = line;
                node->col = col;
                node->s.str = zc_label_name(c, lbl_str);
                node->s_len = strlen(node->s.str);
                return ref;
            }
            break;
        }
        case TK_PLUS:
        case TK_MINUS:
        case TK_BANG:
        case TK_TILDE:
        case TK_STAR:
        case TK_AMP:
        case TK_INC:
        case TK_DEC: {
            c->lex.token_pos++;
            ASTRef operand = parse_unary_ast(c, arena);
            ASTRef un_ref = zero_cc_ast_alloc_node(arena, NODE_UNOP);
            ZeroCCASTNode *un = zero_cc_ast_get(arena, un_ref);
            un->left = operand;
            un->aux.op = (uint32_t)t;
            un->flags = 0; /* prefix */
            return un_ref;
        }
        default:
            break;
    }

    return parse_postfix_ast(c, arena);
}

/* Public entry point for Expression AST parsing.
 * Defined in parser.c (single-definition TU; see ast_arena.h note). */
ASTRef zero_cc_parse_expr_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);

/* =========================================================================
 *  Statement AST Builder
 * ========================================================================= */

void skip_c23_attributes_at(ZeroCCCompiler *c, size_t *pos) {
    if (!c || !pos) return;
    /* C23 [[attr]] is lexed as two single '[' / two single ']' tokens (the
     * lexer no longer maximally-munches '[['/']]', which would corrupt nested
     * array subscripts like a[b[i]]). A statement/declaration that begins with
     * two consecutive '[' tokens is a C23 attribute; skip it to the matching
     * ']]' (two consecutive ']'). */
    while (*pos + 1 < c->lex.token_count &&
           c->lex.tokens[*pos].type == TK_LBRACKET &&
           c->lex.tokens[*pos + 1].type == TK_LBRACKET) {
        *pos += 2;
        int depth = 1;
        while (*pos + 1 < c->lex.token_count && depth > 0) {
            if (c->lex.tokens[*pos].type == TK_LBRACKET &&
                c->lex.tokens[*pos + 1].type == TK_LBRACKET) { depth++; *pos += 2; }
            else if (c->lex.tokens[*pos].type == TK_RBRACKET &&
                     c->lex.tokens[*pos + 1].type == TK_RBRACKET) { depth--; *pos += 2; }
            else { (*pos)++; }
        }
    }
}

void skip_c23_attributes(ZeroCCCompiler *c) {
    if (!c) return;
    skip_c23_attributes_at(c, &c->lex.token_pos);
}

bool is_type_specifier_at(ZeroCCCompiler *c, size_t pos, ZeroCCTokType t) {
    if (t == TK_INT || t == TK_CHAR || t == TK_VOID || t == TK_STRUCT || t == TK_UNION || t == TK_ENUM ||
        t == TK_FLOAT_KW || t == TK_DOUBLE_KW || t == TK_BOOL_KW ||
        t == TK_SIGNED || t == TK_UNSIGNED || t == TK_SHORT || t == TK_LONG ||
        t == TK_AUTO || t == TK_ATOMIC ||
        t == TK_CONST || t == TK_VOLATILE || t == TK_RESTRICT ||
        t == TK_STATIC || t == TK_CONSTEXPR || t == TK_THREAD_LOCAL ||
        t == TK_TYPEOF || t == TK_TYPEOF_UNQUAL) {
        return true;
    }
    if (t == TK_IDENT && pos < c->lex.token_count) {
        const char *tname = c->lex.tokens[pos].allocated_str ?
                            c->lex.tokens[pos].allocated_str : c->lex.tokens[pos].str_val;
        if (zero_cc_find_typedef(c, tname) != NULL) {
            return true;
        }
        /* C99 6.7.2.3: the _Complex type specifier (GNU also accepts
         * __complex__ as a prefix or suffix on a base specifier). */
        if (zero_cc_tok_is_complex_spec(tname)) {
            return true;
        }
        /* GNU __int128 / __uint128_t (Sprint 109): 128-bit scalar base names. */
        if (strcmp(tname, "__int128") == 0 || strcmp(tname, "__int128_t") == 0 ||
            strcmp(tname, "__uint128_t") == 0) {
            return true;
        }
        /* GNU __float128 (Sprint 112): quad-precision FP base name. */
        if (strcmp(tname, "__float128") == 0) {
            return true;
        }
        /* C23 _FloatN (Sprint 160): extended-precision FP base names. */
        if (strcmp(tname, "_Float16") == 0 || strcmp(tname, "_Float32") == 0 ||
            strcmp(tname, "_Float64") == 0 || strcmp(tname, "_Float128") == 0 ||
            strcmp(tname, "_Float32x") == 0 || strcmp(tname, "_Float64x") == 0 ||
            strcmp(tname, "_Float128x") == 0 || strcmp(tname, "__bf16") == 0) {
            return true;
        }
    }
    return false;
}

bool is_type_specifier(ZeroCCCompiler *c, ZeroCCTokType t) {
    return is_type_specifier_at(c, c->lex.token_pos, t);
}
