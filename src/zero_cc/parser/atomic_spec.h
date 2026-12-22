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

#endif /* ZERO_CC_PARSER_ATOMIC_SPEC_H */
