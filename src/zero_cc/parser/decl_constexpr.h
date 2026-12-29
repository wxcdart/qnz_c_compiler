/* C23 `constexpr` object initializers must be constant (6.7.1). */
#ifndef ZERO_CC_PARSER_DECL_CONSTEXPR_H
#define ZERO_CC_PARSER_DECL_CONSTEXPR_H

#include "zero_cc/parser/definitions.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/types/symbol_mgmt.h"

/* Operators whose parenthesized operand is not evaluated here. */
static inline bool zc_constexpr_skips_group(const ZeroCCToken *tok) {
    if (tok->type == TK_SIZEOF || tok->type == TK_ALIGNOF || tok->type == TK_TYPEOF ||
        tok->type == TK_TYPEOF_UNQUAL || tok->type == TK_GENERIC)
        return true;
    const char *s = tok->type == TK_IDENT ? tok->str_val : NULL;
    return s && (strcmp(s, "__builtin_offsetof") == 0 ||
                 strcmp(s, "__builtin_constant_p") == 0 ||
                 strcmp(s, "__builtin_types_compatible_p") == 0 ||
                 strcmp(s, "__builtin_classify_type") == 0);
}

/* Reject the clearly non-constant parts of the initializer that starts at the
 * current token: a variable that is not `constexpr` (a const file-scope object
 * is let through, its `constexpr` is not recorded), a call to an ordinary
 * function, or `++`/`--`. Anything else is left to later stages. */
static inline void zc_check_constexpr_init(ZeroCCCompiler *c) {
    size_t saved = c->lex.token_pos;
    const ZeroCCToken *toks = c->lex.tokens;
    int depth = 0;
    for (size_t i = saved; i < c->lex.token_count; i++) {
        ZeroCCTokType t = toks[i].type;
        if (depth == 0 && (t == TK_SEMI || t == TK_COMMA)) break;
        if (t == TK_LPAREN || t == TK_LBRACE || t == TK_LBRACKET) depth++;
        if (t == TK_RPAREN || t == TK_RBRACE || t == TK_RBRACKET) depth--;
        if (zc_constexpr_skips_group(&toks[i])) {
            if (i + 1 < c->lex.token_count && toks[i + 1].type == TK_LPAREN) {
                int group = 0;
                for (i++; i < c->lex.token_count; i++) {
                    if (toks[i].type == TK_LPAREN) group++;
                    if (toks[i].type == TK_RPAREN && --group == 0) break;
                }
            } else {
                i++; /* `sizeof x` */
            }
            continue;
        }
        const char *name = NULL;
        bool bad = t == TK_INC || t == TK_DEC;
        if (t == TK_IDENT && toks[i - 1].type != TK_DOT && toks[i - 1].type != TK_ARROW) {
            name = toks[i].str_val;
            const ZeroCCSym *sym = zero_cc_find_local(c, name);
            const ZeroCCGlobalVar *gv = sym ? NULL : find_global_var(c, name);
            if (sym) {
                bad = !sym->is_constexpr_obj;
            } else if (gv) {
                bad = !gv->type.is_const;
            } else if (i + 1 < c->lex.token_count && toks[i + 1].type == TK_LPAREN) {
                const ZeroCCFunction *fn = zero_cc_find_function(c, name);
                bad = fn && !fn->is_constexpr && !fn->is_object &&
                      strncmp(name, "__builtin_", 10) != 0;
            }
        }
        if (bad) {
            c->lex.token_pos = i;
            diag_report_error_at_token(c, "'constexpr' initializer is not a constant expression");
            break;
        }
    }
    c->lex.token_pos = saved;
}

/* Step past a declarator's `=`, checking a `constexpr` initializer. */
static inline void zc_enter_local_init(ZeroCCCompiler *c, ZeroCCSym *sym, bool is_constexpr) {
    c->lex.token_pos++;
    if (is_constexpr) zc_check_constexpr_init(c);
    sym->is_constexpr_obj = is_constexpr;
}

#endif
