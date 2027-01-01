/* Tokenization and Utility Functions */
#ifndef ZERO_CC_LEXER_TOKENIZE_H
#define ZERO_CC_LEXER_TOKENIZE_H

#include "zero_cc/types/symbols.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/lexer/next.h"
#include "zero_cc/core/preprocessor.h"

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

/* C99 6.7p1 lets qualifiers sit anywhere among the specifiers, but
 * `double const _Complex` and `_Complex const double` misparse. In a specifier
 * run that names `_Complex`, move `const`/`volatile` to the front. `_Complex`
 * itself stays prefix or suffix: the two spellings take different paths in the
 * declaration parsers, and rewriting one into the other loses support. */
static inline void zc_hoist_complex_qualifiers(ZeroCCToken *tokens, size_t count) {
    size_t i = 0;
    while (i < count) {
        size_t j = i;
        bool complex = false;
        for (; j < count; j++) {
            if (tokens[j].type == TK_CONST || tokens[j].type == TK_VOLATILE) continue;
            if (!zc_tok_is_arith_spec(&tokens[j])) break;
            complex |= zc_tok_is_complex_word(&tokens[j]);
        }
        for (size_t k = i, front = i; complex && k < j; k++) {
            if (tokens[k].type != TK_CONST && tokens[k].type != TK_VOLATILE) continue;
            ZeroCCToken moved = tokens[k];
            memmove(&tokens[front + 1], &tokens[front], (k - front) * sizeof(moved));
            tokens[front++] = moved;
        }
        i = j > i ? j : i + 1;
    }
}

/* Free token memory */
static inline void zero_cc_token_free(ZeroCCToken *tok) {
    if (tok && tok->allocated_str) {
        free(tok->allocated_str);
        tok->allocated_str = NULL;
    }
}

/* C23 `_BitInt(N)` is not supported.  Say so once per use and read it as
 * `int`, instead of parsing it as a call to an undeclared function.  A file
 * that declares its own `_BitInt` identifier or function is left alone. */
static inline void zc_reject_bitint(ZeroCCCompiler *c) {
    ZeroCCToken *t = c->lex.tokens;
    for (size_t i = 0; i < c->lex.token_count; i++) {
        if (t[i].type != TK_IDENT || strcmp(t[i].str_val, "_BitInt") != 0) continue;
        if (i + 3 >= c->lex.token_count || t[i + 1].type != TK_LPAREN ||
            t[i + 2].type == TK_RPAREN || t[i + 2].type == TK_VOID ||
            t[i + 2].type == TK_CONST || zc_tok_is_arith_spec(&t[i + 2]) ||
            (t[i + 2].type == TK_IDENT &&
             (t[i + 3].type == TK_IDENT || t[i + 3].type == TK_STAR)))
            return; /* the user's own name */
    }
    for (size_t i = 0; i < c->lex.token_count; i++) {
        if (t[i].type != TK_IDENT || strcmp(t[i].str_val, "_BitInt") != 0) continue;
        size_t end = i + 1;
        for (int depth = 0; end < c->lex.token_count; end++) {
            if (t[end].type == TK_LPAREN) depth++;
            else if (t[end].type == TK_RPAREN && --depth == 0) break;
        }
        if (end == c->lex.token_count) return;
        c->lex.token_pos = i;
        diag_report_error_at_token(c, "'_BitInt' is not supported");
        t[i].type = TK_INT;
        for (size_t k = i + 1; k <= end; k++) zero_cc_token_free(&t[k]);
        memmove(&t[i + 1], &t[end + 1], (c->lex.token_count - end - 1) * sizeof(*t));
        c->lex.token_count -= end - i;
    }
    c->lex.token_pos = 0;
}

/* Decimal floating point is implemented for x86-64 only.  Reject the type
 * names and `df`/`dd`/`dl` literals elsewhere rather than computing them in
 * binary floating point.  One diagnostic per translation unit. */
static inline void zc_reject_decimal_for_target(ZeroCCCompiler *c) {
    if (zc_target_traits(c)->has_dfp) return;
    const ZeroCCToken *t = c->lex.tokens;
    for (size_t i = 0; i < c->lex.token_count; i++) {
        bool literal = (t[i].type == TK_NUM || t[i].type == TK_FLOAT) && t[i].dec_width;
        bool name = t[i].type == TK_IDENT &&
                    (strcmp(t[i].str_val, "_Decimal32") == 0 ||
                     strcmp(t[i].str_val, "_Decimal64") == 0 ||
                     strcmp(t[i].str_val, "_Decimal128") == 0);
        if (!literal && !name) continue;
        c->lex.token_pos = i;
        static const char *const arch[] = {[ISA_AARCH64] = "AArch64",
            [ISA_AARCH32] = "ARM", [ISA_RISCV64] = "RISC-V 64",
            [ISA_RISCV32] = "RISC-V 32"};
        const char *where = (size_t)c->tgt.isa < sizeof(arch) / sizeof(arch[0])
                                ? arch[c->tgt.isa] : NULL;
        diag_report_error_at_token(c, "decimal floating point is not supported "
                                      "for this target (%s)",
                                   where ? where : "non-x86-64");
        c->lex.token_pos = 0;
        /* Lowering has no decimal support to fall back on: compile an
         * empty unit so this is the only diagnostic. */
        ZeroCCToken *all = c->lex.tokens;
        size_t last = c->lex.token_count - 1;
        for (size_t k = 0; k < last; k++) zero_cc_token_free(&all[k]);
        all[0] = all[last];
        c->lex.token_count = 1;
        return;
    }
}

/* `char s[] = ("ab");` initializes the array from the literal (a GNU
 * allowance), but the initializer routes recognize a bare string token.
 * Drop parentheses that enclose only string literals where they stand as
 * a whole initializer or list element; the value is the same.  Returns the
 * new token count and moves the `#pragma pack` positions with it. */
static inline size_t zc_unparen_string_inits(ZeroCCCompiler *c) {
    ZeroCCToken *tok = c->lex.tokens;
    size_t count = c->lex.token_count, out = 0, event = 0;
    for (size_t i = 0; i < count;) {
        size_t open = 0, strings = 0, close = 0;
        ZeroCCTokType prev = out ? tok[out - 1].type : TK_EOF;
        if (prev == TK_ASSIGN || prev == TK_LBRACE || prev == TK_COMMA) {
            while (i + open < count && tok[i + open].type == TK_LPAREN) open++;
            while (i + open + strings < count && tok[i + open + strings].type == TK_STRING) strings++;
            while (close < open && i + open + strings + close < count &&
                   tok[i + open + strings + close].type == TK_RPAREN) close++;
        }
        size_t end = i + open + strings + close;
        bool drop = open && strings && close == open && end < count &&
                    (tok[end].type == TK_COMMA || tok[end].type == TK_SEMI ||
                     tok[end].type == TK_RBRACE);
        size_t next = drop ? end : i + 1;
        while (event < c->pack_ev_n && c->pack_ev_tok[event] < next)
            c->pack_ev_tok[event++] = out;
        if (drop) {
            for (size_t k = i; k < end; k++) {
                if (k >= i + open && k < i + open + strings) tok[out++] = tok[k];
                else zero_cc_token_free(&tok[k]);
            }
        } else {
            tok[out++] = tok[i];
        }
        i = next;
    }
    while (event < c->pack_ev_n) c->pack_ev_tok[event++] = out;
    return out;
}

/* Main tokenization function */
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
    lx.wide_is_utf16 = c->tgt.is_windows;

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

        /* C99 6.4.4.4p10: an unprefixed character constant converts from
         * plain char, so '\xff' is -1 where char is signed. */
        if (tok->type == TK_CHAR_LIT && !tok->is_wide && !tok->int_suffix &&
            tok->num_val > INT8_MAX && tok->num_val <= UINT8_MAX &&
            !zc_plain_char_unsigned(c))
            tok->num_val -= UINT8_MAX + 1;
        if (tok->type == TK_STRING && tok->is_wide && zc_target_traits(c)->wchar_unsigned)
            tok->int_suffix = 1;
        if (tok->type == TK_STRING && tok->is_utf16 && c->tgt.is_windows)
            tok->int_suffix = 0; /* wchar_t units; type_walker keys width 2 */
        /* L'x' has wchar_t's type: int, or unsigned int (suffix 1, as U'x'). */
        if (tok->type == TK_CHAR_LIT && tok->is_wide && !tok->int_suffix) {
            if (zc_target_traits(c)->wchar_unsigned) {
                tok->num_val &= INT64_C(0xFFFFFFFF);
                tok->int_suffix = 1;
            } else {
                tok->num_val = (int32_t)tok->num_val;
            }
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
    zc_hoist_complex_qualifiers(c->lex.tokens, c->lex.token_count);
    c->lex.token_count = zc_unparen_string_inits(c);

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
