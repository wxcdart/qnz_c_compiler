#ifndef ZERO_CC_JIT_DECL_VISIBILITY_H
#define ZERO_CC_JIT_DECL_VISIBILITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "zero_cc/semantic/diagnostics.h"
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
 * record, inheriting weak/visibility from a prior prototype when unspecified.
 * Sprint 1526 merging: an explicit visibility on any declaration (before or
 * after the definition) applies to every entry for the name, including a
 * defined global of the same name for extern objects; conflicting explicit
 * values keep the first and warn, matching GCC. */
/* Consume a pending __attribute__((interrupt)) mode; 0 is machine / IRQ. */
static inline void zc_fn_take_interrupt_mode(ZeroCCFunction *fn, ZeroCCCompiler *c) {
    if (!c->pend.interrupt) return;
    const char *mode = c->pend.interrupt_mode;
    if (strcasecmp(mode, "FIQ") == 0) fn->interrupt_mode = 1;
    else if (strcasecmp(mode, "user") == 0 || strcasecmp(mode, "u") == 0) fn->interrupt_mode = 2;
    else if (strcasecmp(mode, "supervisor") == 0 || strcasecmp(mode, "s") == 0) fn->interrupt_mode = 3;
    else fn->interrupt_mode = 0;
    c->pend.interrupt = 0;
    c->pend.interrupt_mode[0] = '\0';
}

static inline void zc_fn_apply_link_attrs(ZeroCCFunction *fn,
                                          ZeroCCCompiler *c,
                                          const ZeroCCFunction *prev) {
    bool is_tu_def = (!fn->is_prototype && !fn->is_external) || fn->alias_target[0] != '\0';
    fn->is_weak = c->pend.weak || (prev && prev->is_weak);
    int prior = fn->is_static ? -1 : zc_vis_fn_explicit(c, fn->name);
    ZeroCCGlobalVar *gv = fn->is_object ? find_global_var(c, fn->name) : NULL;
    if (gv && gv->alias_target[0]) gv = NULL;
    if (prior < 0 && gv && gv->visibility_explicit && !gv->is_static)
        prior = gv->visibility;
    if (c->pend.visibility_set && !fn->is_static) {
        if (prior >= 0 && prior != c->pend.visibility) {
            zc_vis_conflict_warn(fn->name);
            fn->visibility = (uint8_t)prior;
        } else {
            fn->visibility = c->pend.visibility;
            zc_vis_fn_apply_all(c, fn->name, c->pend.visibility);
            if (gv && !gv->is_static) {
                gv->visibility = c->pend.visibility;
                gv->visibility_explicit = true;
            }
        }
        fn->visibility_explicit = true;
    } else if (prior >= 0) {
        fn->visibility = (uint8_t)prior;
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

/* Sprint 1526: extract [[gnu::visibility("...")]] from a declaration
 * header (leading or trailing), recording it like the __attribute__ form.
 * Other C23 attributes stay for skip_c23_attributes. */
static inline void zc_extract_gnu_visibility(ZeroCCCompiler *c, size_t start,
                                      size_t *end) {
    size_t p = start;
    while (p + 10 <= *end) {
        const ZeroCCToken *t = &c->lex.tokens[p];
        const char *ns = t[2].allocated_str ? t[2].allocated_str : t[2].str_val;
        const char *at = t[4].allocated_str ? t[4].allocated_str : t[4].str_val;
        /* GCC honors it leading the declaration or after the declarator
         * name; after a type or parameter list it is ignored. */
        bool position_ok = p == start ||
            c->lex.tokens[p - 1].type == TK_IDENT;
        bool match = position_ok &&
                     t[0].type == TK_LBRACKET && t[1].type == TK_LBRACKET &&
                     t[2].type == TK_IDENT && ns &&
                     (strcmp(ns, "gnu") == 0 || strcmp(ns, "__gnu__") == 0) &&
                     t[3].type == TK_COLONCOLON &&
                     t[4].type == TK_IDENT && at &&
                     strcmp(at, "visibility") == 0 &&
                     t[5].type == TK_LPAREN && t[6].type == TK_STRING &&
                     t[7].type == TK_RPAREN &&
                     t[8].type == TK_RBRACKET && t[9].type == TK_RBRACKET;
        if (!match) { p++; continue; }
        const char *sv = t[6].allocated_str ? t[6].allocated_str : t[6].str_val;
        if (sv && strcmp(sv, "default") == 0) c->pend.visibility = ZC_SYM_VIS_DEFAULT;
        else if (sv && strcmp(sv, "hidden") == 0) c->pend.visibility = ZC_SYM_VIS_HIDDEN;
        else if (sv && strcmp(sv, "protected") == 0) c->pend.visibility = ZC_SYM_VIS_PROTECTED;
        else if (sv && strcmp(sv, "internal") == 0) c->pend.visibility = ZC_SYM_VIS_INTERNAL;
        else {
            c->diag.had_error = 1;
            snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                     "unknown visibility '%s' (expected default, hidden, protected, or internal)",
                     sv ? sv : "");
        }
        if (sv) c->pend.visibility_set = true;
        memmove(&c->lex.tokens[p], &c->lex.tokens[p + 10],
                (c->lex.token_count - p - 10) * sizeof(c->lex.tokens[0]));
        c->lex.token_count -= 10;
        *end -= 10;
    }
}


/* Sprint 1526: consume visibility pragma markers at file scope, adjusting
 * the default visibility. Returns true when the next token is EOF. */
typedef struct {
    uint8_t stack[32];
    int depth;
    uint8_t initial_default;
} ZcVisPragma;

static inline ZcVisPragma zc_vis_pragma_init(const ZeroCCCompiler *c) {
    ZcVisPragma v = {{0}, 0, c->opts.default_visibility};
    return v;
}

static inline void zc_vis_pragma_restore(ZeroCCCompiler *c,
                                         const ZcVisPragma *v) {
    c->opts.default_visibility = v->initial_default;
}

/* Reset per-declaration pending linkage attributes (file-scope loop). */
/* Sprint 1635: pcs marker recognition/stamping shared by file-scope scans. */
static inline bool zc_is_pcs_marker(const char *id) {
    return id && (strcmp(id, "__zc_pcs_aapcs__") == 0 || strcmp(id, "__zc_pcs_vfp__") == 0 ||
                  strcmp(id, "__zc_pcs_bad__") == 0);
}
static inline void zc_fn_stamp_typedef(ZeroCCFunction *fn, const ZeroCCType *t) {
    fn->a32_pcs = t->fn_a32_pcs; fn->is_ms_abi = t->fn_is_ms_abi;
    fn->is_variadic = t->fn_is_variadic; fn->param_types = (ZeroCCType *)t->fn_params;
    fn->param_count = t->fn_param_count;
}
static inline void zc_fn_ti_stamp_pcs(TypeInfo *fn_ti, const ZeroCCType *t) {
    if (fn_ti) { fn_ti->details.function.a32_pcs = t->fn_a32_pcs;
                 fn_ti->details.function.is_ms_abi = t->fn_is_ms_abi; }
}
static inline void zc_reset_pend_attrs(ZeroCCCompiler *c) {
    c->pend.section[0] = '\0';
    c->pend.weak = 0;
    c->pend.visibility = ZC_SYM_VIS_DEFAULT;
    c->pend.visibility_set = false;
    c->pend.alias_target[0] = '\0';
    c->pend.constructor = false;
    c->pend.constructor_priority = -1;
    c->pend.destructor = false;
    c->pend.destructor_priority = -1;
    c->pend.startup_bad = false;
    c->pend.constexpr_fn = 0;
    c->pend.interrupt = 0;
    c->pend.interrupt_mode[0] = '\0';
    c->pend.ms_abi = 0;
    c->pend.a32_pcs = 0;
    c->pend.dllimport = 0;
    c->pend.dllexport = 0;
}

static inline bool zc_consume_vis_pragma_markers(ZeroCCCompiler *c,
                                                 ZcVisPragma *v) {
    uint8_t *stack = v->stack;
    int *depth = &v->depth;
    while (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        const ZeroCCToken *mt = &c->lex.tokens[c->lex.token_pos];
        const char *mid = mt->allocated_str ? mt->allocated_str : mt->str_val;
        if (mid && strcmp(mid, "__zc_vis_pop__") == 0) {
            if (*depth > 0) c->opts.default_visibility = stack[--(*depth)];
            else diag_report_warning_at_token(c,
                "#pragma GCC visibility pop without a matching push");
            c->lex.token_pos++;
            continue;
        }
        if (mid && strcmp(mid, "__zc_vis_push__") == 0 &&
            c->lex.token_pos + 3 < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN &&
            c->lex.tokens[c->lex.token_pos + 2].type == TK_STRING &&
            c->lex.tokens[c->lex.token_pos + 3].type == TK_RPAREN) {
            const ZeroCCToken *st = &c->lex.tokens[c->lex.token_pos + 2];
            const char *sv = st->allocated_str ? st->allocated_str : st->str_val;
            int vis = -1;
            if (sv && strcmp(sv, "default") == 0) vis = ZC_SYM_VIS_DEFAULT;
            else if (sv && strcmp(sv, "hidden") == 0) vis = ZC_SYM_VIS_HIDDEN;
            else if (sv && strcmp(sv, "protected") == 0) vis = ZC_SYM_VIS_PROTECTED;
            else if (sv && strcmp(sv, "internal") == 0) vis = ZC_SYM_VIS_INTERNAL;
            if (vis < 0) {
                c->diag.had_error = 1;
                snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                         "unknown visibility '%s' (expected default, hidden, protected, or internal)",
                         sv ? sv : "");
            } else {
                if (*depth < 32) stack[(*depth)++] = c->opts.default_visibility;
                c->opts.default_visibility = (uint8_t)vis;
            }
            c->lex.token_pos += 4;
            continue;
        }
        break;
    }
    return c->lex.tokens[c->lex.token_pos].type == TK_EOF;
}

#endif /* ZERO_CC_JIT_DECL_VISIBILITY_H */
