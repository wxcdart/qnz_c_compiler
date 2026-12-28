/* Sprint 1000: consume the rest of a type specifier sequence after
 * `_Atomic` in a local declaration. The main specifier-sequence
 * handling in decl_local.c runs before _Atomic is seen, so without
 * this `_Atomic long long` never set the long-long flag and the
 * local got the 32-bit ILP32 `long` type. Included by decl_local.c
 * after the type headers; not a standalone header. */
#ifndef ZERO_CC_PARSER_ATOMIC_SPEC_H
#define ZERO_CC_PARSER_ATOMIC_SPEC_H

static inline void zc_atomic_consume_spec_seq(ZeroCCCompiler *c, ZeroCCTokType *type_tok,
                                              size_t *type_start_pos, bool *is_unsigned,
                                              bool *is_signed, bool *is_long_long,
                                              bool *is_long_double) {
    ZeroCCTokType *tk = &c->lex.tokens[c->lex.token_pos].type;
    if (*type_tok == TK_UNSIGNED || *type_tok == TK_SIGNED) {
        *is_unsigned = (*type_tok == TK_UNSIGNED);
        *is_signed = (*type_tok == TK_SIGNED);
        if (c->lex.token_pos < c->lex.token_count &&
            (*tk == TK_INT || *tk == TK_CHAR || *tk == TK_SHORT || *tk == TK_LONG)) {
            *type_tok = *tk;
            *type_start_pos = c->lex.token_pos++;
        } else {
            *type_tok = TK_INT;
        }
    }
    if (*type_tok == TK_LONG && c->lex.token_pos < c->lex.token_count && *tk == TK_LONG) {
        c->lex.token_pos++;
        *is_long_long = true;
    }
    if (*type_tok == TK_LONG && c->lex.token_pos < c->lex.token_count && *tk == TK_DOUBLE_KW) {
        *type_start_pos = c->lex.token_pos;
        *type_tok = TK_DOUBLE_KW;
        *is_long_double = !zc_long_double_is_double(c);
        c->lex.token_pos++;
    }
    if (c->lex.token_pos < c->lex.token_count && (*tk == TK_UNSIGNED || *tk == TK_SIGNED)) {
        *is_unsigned = (*tk == TK_UNSIGNED);
        c->lex.token_pos++;
    }
    if (c->lex.token_pos < c->lex.token_count && *tk == TK_INT) c->lex.token_pos++;
}

/* An `_Atomic` aggregate of 1, 2, 4, 8 or 16 bytes is aligned to its size
 * (the gcc ABI); other sizes keep their own alignment. */
static inline void zc_atomic_aggregate_type(ZeroCCType *type) {
    type->is_atomic = true;
    if (type->size <= 16 && (type->size & (type->size - 1)) == 0 && type->size > type->align)
        type->align = type->size;
}

/* Consume the qualifiers that follow a struct/union/enum specifier.  Returns
 * whether `_Atomic` was one of them, after adjusting the aggregate's layout. */
static inline bool zc_aggregate_post_quals(ZeroCCCompiler *c, ZeroCCType *type,
                                           bool *is_const, bool *is_volatile) {
    bool atomic = false;
    for (;;) {
        ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
        if (t == TK_CONST) *is_const = true;
        else if (t == TK_VOLATILE) *is_volatile = true;
        else if (t == TK_ATOMIC && c->lex.tokens[c->lex.token_pos + 1].type != TK_LPAREN) atomic = true;
        else break;
        c->lex.token_pos++;
    }
    if (atomic) zc_atomic_aggregate_type(type);
    return atomic;
}

/* C11 6.7p1: specifiers and qualifiers come in any order.  The aggregate
 * paths read `struct S _Atomic`, so move a leading `_Atomic` qualifier after
 * the whole `struct`/`union`/`enum` specifier (tag, attributes and body).
 * With `paren`, `_Atomic(struct S)` is rewritten to the same order; the two
 * parenthesis slots become repeats of the qualifier, which C allows. */
static inline void zc_atomic_after_aggregate(ZeroCCCompiler *c, bool paren) {
    ZeroCCToken *toks = c->lex.tokens;
    const size_t count = c->lex.token_count;
    size_t at = SIZE_MAX, p = c->lex.token_pos;
    for (; p < count; p++) {
        ZeroCCTokType t = toks[p].type;
        if (t == TK_ATOMIC) at = p;
        else if (t != TK_CONST && t != TK_VOLATILE && t != TK_RESTRICT &&
                 t != TK_STATIC && t != TK_EXTERN && t != TK_REGISTER &&
                 t != TK_THREAD_LOCAL) break;
    }
    if (at == SIZE_MAX) return;
    bool wrapped = paren && p == at + 1 && p < count && toks[p].type == TK_LPAREN;
    if (wrapped) p++;
    if (p >= count ||
        (toks[p].type != TK_STRUCT && toks[p].type != TK_UNION && toks[p].type != TK_ENUM))
        return;
    /* End of the specifier: attributes, an optional tag, an optional body. */
    size_t end = p + 1;
    int parens = 0;
    while (end < count && (parens || toks[end].type == TK_LPAREN ||
           (toks[end].type == TK_IDENT && end + 1 < count && toks[end + 1].type == TK_LPAREN &&
            strncmp(toks[end].str_val, "__attribute", 11) == 0))) {
        if (toks[end].type == TK_LPAREN) parens++;
        else if (toks[end].type == TK_RPAREN) parens--;
        end++;
    }
    if (end < count && toks[end].type == TK_IDENT) end++;
    if (end < count && toks[end].type == TK_LBRACE) {
        int braces = 0;
        do {
            if (toks[end].type == TK_LBRACE) braces++;
            else if (toks[end].type == TK_RBRACE) braces--;
            end++;
        } while (end < count && braces);
    }
    ZeroCCToken atomic = toks[at];
    if (!wrapped) {
        memmove(&toks[at], &toks[at + 1], (end - at - 1) * sizeof(*toks));
        toks[end - 1] = atomic;
        return;
    }
    /* `_Atomic(struct S *)` is a pointer type: leave it alone. */
    if (end >= count || toks[end].type != TK_RPAREN) return;
    memmove(&toks[at], &toks[at + 2], (end - at - 2) * sizeof(*toks));
    toks[end - 2] = toks[end - 1] = toks[end] = atomic;
}

#endif /* ZERO_CC_PARSER_ATOMIC_SPEC_H */
