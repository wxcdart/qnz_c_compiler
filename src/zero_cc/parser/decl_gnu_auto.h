#ifndef ZERO_CC_PARSER_DECL_GNU_AUTO_H
#define ZERO_CC_PARSER_DECL_GNU_AUTO_H

#include "zero_cc/parser/scope_hide.h"
#include "zero_cc/parser/decl_constexpr.h"

/* Block-scope GNU __auto_type and C23 `auto` have one initialized identifier. Record an
 * early type for subsequent unevaluated uses, and let semantic analysis
 * check it against the actual initializer type. The declarator is not yet
 * visible while either reading or lowering its initializer. */
static inline bool zc_auto_cv(ZeroCCTokType t, bool *is_const, bool *is_volatile) {
    if (t == TK_CONST) *is_const = true;
    else if (t == TK_VOLATILE) *is_volatile = true;
    else return false;
    return true;
}

#define ZC_AUTO_MAX_STARS 4

/* Leading qualifiers: cv, plus C23 `constexpr`, which implies const. */
static inline bool zc_auto_lead(ZeroCCTokType t, bool *is_const, bool *is_volatile,
                                bool *is_constexpr) {
    if (t != TK_CONSTEXPR) return zc_auto_cv(t, is_const, is_volatile);
    *is_const = *is_constexpr = true;
    return true;
}

/* `auto *p = e;`: the deduced pointer keeps its levels; written qualifiers add
 * to the level they are written on. quals[0] qualifies the innermost pointee. */
static inline bool zc_auto_apply_stars(ZeroCCType *ty, int stars,
                                       const bool *is_const, const bool *is_volatile) {
    if (stars == 0) {
        ty->is_const = is_const[0];
        ty->is_volatile = is_volatile[0];
        return true;
    }
    if (ty->tag != TYPE_PTR || !ty->base) return false;
    ZeroCCType elem = *ty->base;
    if (!zc_auto_apply_stars(&elem, stars - 1, is_const, is_volatile)) return false;
    if (stars == 1) {
        /* The pointee keeps the initializer's own qualifiers. */
        elem.is_const = ty->base->is_const || is_const[0];
        elem.is_volatile = ty->base->is_volatile || is_volatile[0];
    }
    *ty = zero_cc_type_ptr(&elem);
    ty->is_const = is_const[stars];
    ty->is_volatile = is_volatile[stars];
    return true;
}

/* C23 `auto` with `static`, or at file scope: deduce the type now and turn the
 * `auto` token into a hidden typedef of it, so the ordinary declaration paths
 * handle storage, constant initializers and `constexpr`. */
void zc_rewrite_storage_auto(ZeroCCCompiler *c, bool file_scope) {
    size_t pos = c->lex.token_pos, auto_pos = SIZE_MAX;
    bool c_ignored = false, v_ignored = false, cx_ignored = false, has_static = false;
    for (; pos < c->lex.token_count; pos++) {
        ZeroCCTokType t = c->lex.tokens[pos].type;
        if (t == TK_STATIC) has_static = true;
        else if (t == TK_AUTO && auto_pos == SIZE_MAX) auto_pos = pos;
        else if (!zc_auto_lead(t, &c_ignored, &v_ignored, &cx_ignored)) break;
    }
    if (auto_pos == SIZE_MAX || (!file_scope && !has_static) || pos + 2 >= c->lex.token_count ||
        c->lex.tokens[pos].type != TK_IDENT || c->lex.tokens[pos + 1].type != TK_ASSIGN ||
        c->lex.tokens[pos + 2].type == TK_LBRACE)
        return;
    size_t saved = c->lex.token_pos, end = pos + 2;
    c->lex.token_pos = end;
    ZeroCCType ty = zero_cc_type_of_equality(c, &end);
    c->lex.token_pos = saved;
    if (end < c->lex.token_count && c->lex.tokens[end].type == TK_COMMA) {
        diag_report_error_at_token(c, "auto requires one initialized identifier");
        return;
    }
    if (end >= c->lex.token_count || c->lex.tokens[end].type != TK_SEMI ||
        ty.tag == TYPE_VOID || ty.size == 0)
        return;
    if (ty.tag == TYPE_ARRAY && ty.base) ty = zero_cc_type_ptr(ty.base);
    else ty = zero_cc_type_adjust_function_param(ty);
    ty.is_const = ty.is_volatile = ty.is_restrict = ty.is_atomic = false;
    char alias[128];
    snprintf(alias, sizeof(alias), "__zc_auto_%zu", auto_pos);
    zero_cc_register_typedef(c, alias, ty);
    c->lex.tokens[auto_pos].type = TK_IDENT;
    memcpy(c->lex.tokens[auto_pos].str_val, alias, sizeof(alias));
}

static inline bool zc_parse_gnu_auto_decl(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                         SemContext *ctx, uint32_t line, uint32_t col,
                                         ASTRef *out_ref) {
    bool is_const[ZC_AUTO_MAX_STARS + 1] = {false};
    bool is_volatile[ZC_AUTO_MAX_STARS + 1] = {false};
    bool is_constexpr = false;
    int stars = 0;
    size_t pos = c->lex.token_pos;
    while (pos < c->lex.token_count &&
           zc_auto_lead(c->lex.tokens[pos].type, is_const, is_volatile, &is_constexpr)) pos++;
    if (pos >= c->lex.token_count) return false;
    bool c23_auto = c->lex.tokens[pos].type == TK_AUTO;
    if (!c23_auto && c->lex.tokens[pos].type != TK_GNU_AUTO_TYPE) return false;
    if (!c23_auto && is_constexpr) return false;
    pos++;
    while (pos < c->lex.token_count &&
           zc_auto_lead(c->lex.tokens[pos].type, is_const, is_volatile, &is_constexpr)) pos++;
    while (c23_auto && stars < ZC_AUTO_MAX_STARS && pos < c->lex.token_count &&
           c->lex.tokens[pos].type == TK_STAR) {
        stars++;
        pos++;
        while (pos < c->lex.token_count &&
               zc_auto_cv(c->lex.tokens[pos].type, &is_const[stars], &is_volatile[stars])) pos++;
    }
    /* C23 `auto x = expr;` needs the same early type. Other `auto` forms
     * (storage class, braces) stay on the ordinary path. */
    if (c23_auto && (pos + 2 >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT ||
                     c->lex.tokens[pos + 1].type != TK_ASSIGN ||
                     c->lex.tokens[pos + 2].type == TK_LBRACE))
        return false;
    const char *spelling = c23_auto ? "auto" : "__auto_type";
    *out_ref = AST_NULL;
    c->lex.token_pos = pos;
    if (pos + 1 >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT ||
        c->lex.tokens[pos + 1].type != TK_ASSIGN) {
        diag_report_error_at_token(c, "%s requires one initialized identifier", spelling);
        return true;
    }
    const char *name = zero_cc_intern_string(c, c->lex.tokens[pos].str_val);
    c->lex.token_pos += 2;
    if (is_constexpr) zc_check_constexpr_init(c);
    size_t end = c->lex.token_pos;
    ZeroCCType ty = zero_cc_type_of_equality(c, &end);
    ASTRef init = parse_assignment_ast(c, arena);
    if (init != AST_NULL && c->lex.token_pos < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
        diag_report_error_at_token(c, "%s requires one initialized identifier", spelling);
        return true;
    }
    if (init == AST_NULL || c->lex.token_pos != end || end >= c->lex.token_count ||
        c->lex.tokens[end].type != TK_SEMI || ty.tag == TYPE_VOID || ty.size == 0) {
        diag_report_error_at_token(c, "cannot infer a supported type for this %s initializer", spelling);
        return true;
    }
    if (ty.tag == TYPE_ARRAY && ty.base) ty = zero_cc_type_ptr(ty.base);
    else ty = zero_cc_type_adjust_function_param(ty);
    if (!zc_auto_apply_stars(&ty, stars, is_const, is_volatile)) {
        diag_report_error_at_token(c, "'auto *' requires a pointer initializer of that depth");
        return true;
    }
    ty.is_restrict = ty.is_atomic = false;
    /* The declarator is not visible in its initializer: hide an outer typedef
     * or enumeration constant of this name from the `;` on. */
    const char *inner = zc_hide_decl_name(c, end, name);
    if (inner != name)
        snprintf(c->lex.tokens[pos].str_val, sizeof(c->lex.tokens[pos].str_val), "%s", inner);
    name = inner;
    ZeroCCSym *sym = zero_cc_add_local(c, name, ty);
    if (!sym) {
        diag_report_error_at_token(c, "out of memory allocating __auto_type variable '%s'", name);
        return true;
    }
    sym->is_constexpr_obj = is_constexpr;
    ASTRef result = zero_cc_ast_alloc_node(arena, NODE_DECL);
    ZeroCCASTNode *node = zero_cc_ast_get(arena, result);
    node->line = line;
    node->col = col;
    node->s.str = name;
    node->s_len = strlen(name);
    node->left = init;
    node->aux.step = (uint32_t)(sym - c->loc.syms) + 1;
    node->flags |= NODE_DECL_GNU_AUTO;
    decl_node_set_type(ctx, node, zero_cc_type_to_typeinfo(ctx->perm_arena, ty));
    c->lex.token_pos++;
    *out_ref = result;
    return true;
}

#endif
