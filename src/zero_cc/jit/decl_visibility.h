#ifndef ZERO_CC_JIT_DECL_VISIBILITY_H
#define ZERO_CC_JIT_DECL_VISIBILITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "zero_cc/types/types.h"

/* Consume a preprocessor-emitted __zc_visibility__(...) marker at token index
 * *p within [dstart, *dend) (Joint 6.1, Sprint 1505). Returns true if consumed. */
static inline bool zc_consume_visibility_marker(ZeroCCCompiler *c,
                                                size_t p, size_t *dend) {
    if (p + 1 >= *dend || c->lex.tokens[p + 1].type != TK_LPAREN) return false;
    if (p + 3 < *dend &&
        c->lex.tokens[p + 2].type == TK_STRING &&
        c->lex.tokens[p + 3].type == TK_RPAREN) {
        const char *sv = c->lex.tokens[p + 2].allocated_str
                         ? c->lex.tokens[p + 2].allocated_str
                         : c->lex.tokens[p + 2].str_val;
        if (sv && strcmp(sv, "default") == 0) {
            c->pend.visibility = ZC_SYM_VIS_DEFAULT;
            c->pend.visibility_set = true;
        } else if (sv && strcmp(sv, "hidden") == 0) {
            c->pend.visibility = ZC_SYM_VIS_HIDDEN;
            c->pend.visibility_set = true;
        } else if (sv && strcmp(sv, "protected") == 0) {
            c->pend.visibility = ZC_SYM_VIS_PROTECTED;
            c->pend.visibility_set = true;
        } else if (sv && strcmp(sv, "internal") == 0) {
            c->pend.visibility = ZC_SYM_VIS_INTERNAL;
            c->pend.visibility_set = true;
        } else {
            c->diag.had_error = 1;
            snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                     "unknown visibility '%s' (expected default, hidden, protected, or internal)",
                     sv ? sv : "");
        }
        memmove(&c->lex.tokens[p], &c->lex.tokens[p + 4],
                (c->lex.token_count - p - 4) * sizeof(c->lex.tokens[0]));
        c->lex.token_count -= 4;
        *dend -= 4;
        return true;
    }
    size_t q = p + 2;
    int nest = 1;
    while (q < *dend && nest > 0) {
        if (c->lex.tokens[q].type == TK_LPAREN) nest++;
        else if (c->lex.tokens[q].type == TK_RPAREN) nest--;
        q++;
    }
    c->diag.had_error = 1;
    snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
             "visibility attribute requires a string literal argument");
    size_t span = q - p;
    memmove(&c->lex.tokens[p], &c->lex.tokens[q],
            (c->lex.token_count - q) * sizeof(c->lex.tokens[0]));
    c->lex.token_count -= span;
    *dend -= span;
    return true;
}

/* Apply weak/visibility/dllimport/dllexport linkage attributes to a function
 * record, inheriting weak/visibility from a prior prototype when unspecified. */
static inline void zc_fn_apply_link_attrs(ZeroCCFunction *fn,
                                          const ZeroCCCompiler *c,
                                          const ZeroCCFunction *prev) {
    bool is_tu_def = (!fn->is_prototype && !fn->is_external) || fn->alias_target[0] != '\0';
    fn->is_weak = c->pend.weak || (prev && prev->is_weak);
    if (c->pend.visibility_set) {
        fn->visibility = c->pend.visibility;
        fn->visibility_explicit = true;
    } else if (prev && prev->visibility_explicit) {
        fn->visibility = prev->visibility;
        fn->visibility_explicit = true;
    } else if (is_tu_def && !fn->is_static) {
        fn->visibility = c->opts.default_visibility;
        fn->visibility_explicit = false;
    } else {
        fn->visibility = prev ? prev->visibility : (uint8_t)ZC_SYM_VIS_DEFAULT;
        fn->visibility_explicit = false;
    }
    fn->is_dllimport = (c->pend.dllimport != 0);
    fn->is_dllexport = (c->pend.dllexport != 0);
}

#endif /* ZERO_CC_JIT_DECL_VISIBILITY_H */
