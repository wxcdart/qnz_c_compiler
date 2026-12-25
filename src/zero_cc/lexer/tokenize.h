/* Tokenization and Utility Functions */
#ifndef ZERO_CC_LEXER_TOKENIZE_H
#define ZERO_CC_LEXER_TOKENIZE_H

#include "zero_cc/types/symbols.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/lexer/next.h"
#include "zero_cc/core/preprocessor.h"

/* Main tokenization function */
/* Arithmetic type specifier words that can take part in a `_Complex` type. */
static inline bool zc_tok_is_arith_spec(const ZeroCCToken *tok) {
    static const char *const names[] = {"__int128", "__float128", "_Float128",
                                        "_Float64", "_Float32", "_Float16",
                                        "__signed__"};
    switch (tok->type) {
    case TK_INT: case TK_CHAR: case TK_SHORT: case TK_LONG: case TK_SIGNED:
    case TK_UNSIGNED: case TK_FLOAT_KW: case TK_DOUBLE_KW:
        return true;
    case TK_IDENT: break;
    default: return false;
    }
    const char *s = tok->allocated_str ? tok->allocated_str : tok->str_val;
    if (zero_cc_tok_is_complex_spec(s)) return true;
    for (size_t i = 0; s && i < sizeof(names) / sizeof(names[0]); i++)
        if (strcmp(s, names[i]) == 0) return true;
    return false;
}

static inline bool zc_tok_is_complex_word(const ZeroCCToken *tok) {
    return tok->type == TK_IDENT &&
        zero_cc_tok_is_complex_spec(tok->allocated_str ? tok->allocated_str : tok->str_val);
}

/* Specifiers and qualifiers may be written in any order (C99 6.7p1), but the
 * declaration parsers handle only the `qualifiers _Complex type` order well:
 * `double const _Complex` misparsed, and a `long double _Complex` member got
 * half its size. Rewrite each specifier run that names `_Complex` into that
 * order. */
static inline void zc_order_complex_specifiers(ZeroCCToken *tokens, size_t count) {
    size_t i = 0;
    while (i < count) {
        size_t j = i;
        bool complex = false;
        for (; j < count; j++) {
            if (tokens[j].type == TK_CONST || tokens[j].type == TK_VOLATILE) continue;
            if (!zc_tok_is_arith_spec(&tokens[j])) break;
            complex |= zc_tok_is_complex_word(&tokens[j]);
        }
        if (complex) {
            size_t front = i;
            /* Pass 0 moves the qualifiers to the front, pass 1 `_Complex`. */
            for (int pass = 0; pass < 2; pass++) {
                for (size_t k = front; k < j; k++) {
                    bool take = pass == 0 ?
                        tokens[k].type == TK_CONST || tokens[k].type == TK_VOLATILE :
                        zc_tok_is_complex_word(&tokens[k]);
                    if (!take) continue;
                    ZeroCCToken moved = tokens[k];
                    memmove(&tokens[front + 1], &tokens[front], (k - front) * sizeof(moved));
                    tokens[front++] = moved;
                }
            }
        }
        i = j > i ? j : i + 1;
    }
}

static inline void zero_cc_tokenize_c99(const char *src, ZeroCCCompiler *c) {
    if (!src || !c) return;

    /* Initialize pack value from preprocessor */
    c->default_pack = zero_cc_get_pack_value();
    c->pack_ev_n = 0;
    int pack_stack[32]; int pack_depth = 0; int cur_pack = 0;

    /* Initialize diagnostic pragma state from preprocessor */
    c->diag.pragma.warning_as_error = zero_cc_global_diag_state.warning_as_error;
    c->diag.pragma.disabled_warning_count = zero_cc_global_diag_state.disabled_warning_count;
    for (int i = 0; i < zero_cc_global_diag_state.disabled_warning_count && i < 64; i++) {
        c->diag.pragma.disabled_warnings[i] = zero_cc_global_diag_state.disabled_warnings[i];
        zero_cc_global_diag_state.disabled_warnings[i] = NULL; /* Transfer ownership */
    }

    ZeroCCLexer lx;
    zero_cc_lexer_init(&lx, src);

    size_t cap = 1024;
    c->lex.tokens = (ZeroCCToken *)malloc(cap * sizeof(ZeroCCToken));
    if (!c->lex.tokens) {
        const char *file = c->diag.buf.default_file ? c->diag.buf.default_file : "<stdin>";
        diag_report_error_file(&c->diag.buf, file, 0, 0, NULL, "Failed to allocate token buffer");
        return;
    }
    c->lex.token_count = 0;
    c->lex.token_pos = 0;

    while (1) {
        if (c->lex.token_count + 1 >= cap) {
            cap *= 2;
            ZeroCCToken *new_tokens = (ZeroCCToken *)realloc(c->lex.tokens, cap * sizeof(ZeroCCToken));
            if (!new_tokens) {
                const char *file = c->diag.buf.default_file ? c->diag.buf.default_file : "<stdin>";
                diag_report_error_file(&c->diag.buf, file, 0, 0, NULL, "Failed to grow token buffer");
                break;
            }
            c->lex.tokens = new_tokens;
        }

        ZeroCCToken *tok = &c->lex.tokens[c->lex.token_count];
        int ret = zero_cc_lexer_next(&lx, tok);
        if (ret == 1) {
            c->lex.token_count++;
            break;  /* EOF */
        }
        if (ret == -1) {      /* Error */
            c->diag.had_error = 1;
            if (lx.err_msg[0]) {
                snprintf(c->diag.error_msg, sizeof(c->diag.error_msg), "%s", lx.err_msg);
            } else {
                snprintf(c->diag.error_msg, sizeof(c->diag.error_msg), "Lexer error at line %zu, col %zu", lx.line, lx.col);
            }
            const char *file = c->diag.buf.default_file ? c->diag.buf.default_file : "<stdin>";
            if (c->diag.buf.tmp_arena) {
                diag_report_error_file(&c->diag.buf, file, (uint32_t)lx.line, (uint32_t)lx.col, NULL, "%s", c->diag.error_msg);
            } else {
                fprintf(stderr, "%s:%zu:%zu: error: %s\n", file, lx.line, lx.col, c->diag.error_msg);
            }
            break;
        }

        /* #pragma pack: record position-based event, drop from token stream */
        if (tok->type == TK_HASH && tok->src) {
            const char *q = tok->src + 1;
            while (*q == ' ' || *q == '\t') q++;
            if (strncmp(q, "pragma", 6) == 0) {
                q += 6;
                while (*q == ' ' || *q == '\t') q++;
                if (strncmp(q, "pack", 4) == 0 && !isalnum((unsigned char)q[4]) && q[4] != '_') {
                    q += 4;
                    const char *eol = q;
                    while (*eol && *eol != '\n') eol++;
                    while (q < eol && (*q == ' ' || *q == '\t' || *q == '(')) q++;
                    bool changed = true;
                    if (strncmp(q, "push", 4) == 0) {
                        q += 4;
                        if (pack_depth < 32) pack_stack[pack_depth++] = cur_pack;
                        while (q < eol && (*q == ' ' || *q == ',' || *q == '\t')) q++;
                        if (*q >= '0' && *q <= '9') cur_pack = (int)strtol(q, NULL, 10);
                    } else if (strncmp(q, "pop", 3) == 0) {
                        if (pack_depth > 0) cur_pack = pack_stack[--pack_depth];
                    } else if (*q >= '0' && *q <= '9') {
                        cur_pack = (int)strtol(q, NULL, 10);
                    } else {
                        cur_pack = 0; /* plain pack() / pack: reset */
                    }
                    if (changed && c->pack_ev_n < 256) {
                        c->pack_ev_tok[c->pack_ev_n] = c->lex.token_count;
                        c->pack_ev_val[c->pack_ev_n++] = cur_pack;
                    }
                    lx.cur = eol; /* newline handled by the lexer */
                    lx.offset += (size_t)(eol - tok->src);
                    continue;
                } else {
                    /* Any other pragma forwarded from preprocessor is dropped */
                    const char *eol = q;
                    while (*eol && *eol != '\n') eol++;
                    lx.cur = eol;
                    lx.offset += (size_t)(eol - tok->src);
                    continue;
                }
            }
        }
        c->lex.token_count++;
        if (tok->type == TK_EOF) break;
    }
    zc_order_complex_specifiers(c->lex.tokens, c->lex.token_count);

    /* C23 6.4.4.1: true/false are keywords only in c23/gnu23 mode.
     * In other dialects, revert TK_TRUE/TK_FALSE to TK_IDENT so they
     * behave as ordinary identifiers (e.g. `int false()` under -std=gnu17
     * in c-torture execute/loop-9.c). */
    if (c->opts.std_dialect != ZC_STD_C23 && c->opts.std_dialect != ZC_STD_GNU23) {
        for (size_t ti = 0; ti < c->lex.token_count; ti++) {
            if (c->lex.tokens[ti].type == TK_TRUE || c->lex.tokens[ti].type == TK_FALSE) {
                c->lex.tokens[ti].type = TK_IDENT;
            }
        }
    }
}

/* Free token memory */
static inline void zero_cc_token_free(ZeroCCToken *tok) {
    if (tok && tok->allocated_str) {
        free(tok->allocated_str);
        tok->allocated_str = NULL;
    }
}

/* Free all compiler tokens */
static inline void zero_cc_compiler_free_tokens(ZeroCCCompiler *c) {
    if (!c) return;
    if (c->lex.tokens) {
        for (size_t i = 0; i < c->lex.token_count; i++) {
            zero_cc_token_free(&c->lex.tokens[i]);
        }
        free(c->lex.tokens);
        c->lex.tokens = NULL;
    }
    c->lex.token_count = 0;
    c->lex.token_pos = 0;
}

#endif /* ZERO_CC_LEXER_TOKENIZE_H */
