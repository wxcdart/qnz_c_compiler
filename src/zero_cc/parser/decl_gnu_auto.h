#ifndef ZERO_CC_PARSER_DECL_GNU_AUTO_H
#define ZERO_CC_PARSER_DECL_GNU_AUTO_H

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

static inline bool zc_parse_gnu_auto_decl(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                         SemContext *ctx, uint32_t line, uint32_t col,
                                         ASTRef *out_ref) {
    bool is_const = false, is_volatile = false;
    size_t pos = c->lex.token_pos;
    while (pos < c->lex.token_count &&
           zc_auto_cv(c->lex.tokens[pos].type, &is_const, &is_volatile)) pos++;
    if (pos >= c->lex.token_count) return false;
    bool c23_auto = c->lex.tokens[pos].type == TK_AUTO;
    if (!c23_auto && c->lex.tokens[pos].type != TK_GNU_AUTO_TYPE) return false;
    pos++;
    while (pos < c->lex.token_count &&
           zc_auto_cv(c->lex.tokens[pos].type, &is_const, &is_volatile)) pos++;
    /* C23 `auto x = expr;` needs the same early type. Other `auto` forms
     * (storage class, `auto *p`, braces) stay on the ordinary path. */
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
    ty.is_const = is_const;
    ty.is_volatile = is_volatile;
    ty.is_restrict = ty.is_atomic = false;
    ZeroCCSym *sym = zero_cc_add_local(c, name, ty);
    if (!sym) {
        diag_report_error_at_token(c, "out of memory allocating __auto_type variable '%s'", name);
        return true;
    }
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
