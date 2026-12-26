#ifndef ZERO_CC_IR_LOWERING_CALLEE_RESOLVE_H
#define ZERO_CC_IR_LOWERING_CALLEE_RESOLVE_H

/* Which function, if any, a source name denotes at the current lowering
 * point. Included by call.c only (Sprint 1311). */

/* A nested function of the current function or of one that encloses it. */
static ZeroCCFunction *zc_nested_in_scope(ZeroCCCompiler *c, const char *name) {
    size_t lvl = c->lowering.current_func_idx;
    while (lvl < c->syms.function_count) {
        const ZeroCCFunction *lf = &c->syms.functions[lvl];
        for (size_t f = 0; f < c->syms.function_count; f++) {
            const ZeroCCFunction *nf = &c->syms.functions[f];
            if (!nf->is_nested || nf->nested_enclosing_fn_idx != lvl) continue;
            if (strcmp(nf->name, name) == 0) return (ZeroCCFunction *)nf;
        }
        if (!lf->is_nested || lf->nested_enclosing_fn_idx == (size_t)-1) break;
        lvl = lf->nested_enclosing_fn_idx;
    }
    return NULL;
}

/* The function `name` names, ignoring objects that may shadow it. A nested
 * function is block-scoped: another function's nested function is never a
 * match, even when its source name is the only one in the table. */
static ZeroCCFunction *zc_named_function(ZeroCCCompiler *c, const char *name) {
    ZeroCCFunction *nested = zc_nested_in_scope(c, name);
    if (nested) return nested;
    ZeroCCFunction *fn = zero_cc_find_function(c, name);
    if (fn && fn->is_nested) {
        fn = NULL;
        for (size_t i = 0; i < c->syms.function_count; i++) {
            ZeroCCFunction *o = &c->syms.functions[i];
            if (o->is_nested || o->lto_eliminated || strcmp(o->name, name) != 0) continue;
            fn = o;
            if (!o->is_prototype) break;
        }
    }
    if ((!fn || fn->is_prototype || fn->is_external || fn->is_weak) &&
        c->lto_mode && c->lto_ctx && (!fn || !fn->is_static)) {
        ZeroCCFunction *cross = zero_cc_lto_find_function(c->lto_ctx, name);
        if (cross && (!fn || fn->is_prototype || fn->is_external || !cross->is_weak)) {
            return cross;
        }
    }
    return fn;
}

/* The function a call or function designator spelled `name` refers to, or
 * NULL when a local object or a parameter of the body being inlined hides
 * it (the call then goes through that object's value). */
ZeroCCFunction *zero_cc_resolve_callee(ZeroCCCompiler *c, const char *name) {
    const ZeroCCSym *sym = zero_cc_find_local(c, name);
    /* A block-scope `extern` names the file-scope entity, it hides nothing. */
    if (sym && !sym->is_extern && (sym->type.is_func_ptr || sym->type.tag == TYPE_PTR ||
                !zc_nested_in_scope(c, name)))
        return NULL;
    if (c->lowering.inlining.active_depth > 0) {
        for (int p = 0; p < c->lowering.inlining.param_count && p < 8; p++) {
            if (c->lowering.inlining.param_names[p] &&
                strcmp(name, c->lowering.inlining.param_names[p]) == 0)
                return NULL;
        }
    }
    return zc_named_function(c, name);
}

#endif
