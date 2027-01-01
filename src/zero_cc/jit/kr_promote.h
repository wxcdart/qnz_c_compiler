#ifndef ZERO_CC_KR_PROMOTE_H
#define ZERO_CC_KR_PROMOTE_H

/* Old-style `float` parameters (C11 6.9.1p10). A caller without a prototype
 * passes a double, so the definition takes a hidden double parameter and the
 * body starts with `float x = <hidden>;`. A prior prototype that declared the
 * parameter float keeps the float convention (GNU extension, as GCC does). */

#include "zero_cc/core/core.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/semantic/decl.h"

typedef struct {
    size_t count;
    struct {
        const char *name, *hidden;
        ZeroCCType type;
        size_t sym; /* 1-based local index */
    } p[ZERO_CC_MAX_PARAMS];
} ZcKrFloats;

static void zc_kr_promote_floats(ZeroCCCompiler *c, const char *fn_name, ZeroCCType *types,
                                 const char **names, size_t count, ZcKrFloats *out) {
    const ZeroCCFunction *prior = zero_cc_find_function(c, fn_name);
    if (prior && !prior->has_prototype) prior = NULL;
    for (size_t i = 0; i < count && i < ZERO_CC_MAX_PARAMS; i++) {
        if (types[i].tag != TYPE_FLOAT || types[i].is_float32) continue;
        if (prior && i < prior->param_count && prior->param_types[i].tag == TYPE_FLOAT) continue;
        char hidden[300];
        snprintf(hidden, sizeof(hidden), "%s.kr", names[i]);
        out->p[out->count].name = names[i];
        out->p[out->count].hidden = zero_cc_intern_string(c, hidden);
        out->p[out->count].type = types[i];
        names[i] = out->p[out->count++].hidden;
        types[i] = zero_cc_type_double();
    }
}

/* Declare the source-level float locals, after every parameter. */
static void zc_kr_add_locals(ZeroCCCompiler *c, ZcKrFloats *kr) {
    for (size_t i = 0; i < kr->count; i++) {
        ZeroCCSym *sym = zero_cc_add_local(c, kr->p[i].name, kr->p[i].type);
        kr->p[i].sym = (size_t)(sym - c->loc.syms) + 1;
    }
}

/* Prepend the narrowing declarations to the function body block. */
static void zc_kr_narrow_body(ZeroCCCompiler *c, SemContext *ctx, ZeroCCASTArena *arena,
                              ASTRef body, const ZcKrFloats *kr) {
    for (size_t i = kr->count; i-- > 0;) {
        ASTRef init = zero_cc_ast_alloc_node(arena, NODE_IDENT);
        ASTRef decl = zero_cc_ast_alloc_node(arena, NODE_DECL);
        ZeroCCASTNode *block = zero_cc_ast_get(arena, body);
        ZeroCCASTNode *in = zero_cc_ast_get(arena, init);
        ZeroCCASTNode *dn = zero_cc_ast_get(arena, decl);
        if (!block || block->tag != NODE_BLOCK || !in || !dn) return;
        in->s.str = kr->p[i].hidden;
        in->s_len = strlen(kr->p[i].hidden);
        in->line = dn->line = block->line;
        in->col = dn->col = block->col;
        dn->s.str = zero_cc_intern_string(c, kr->p[i].name);
        dn->s_len = strlen(dn->s.str);
        dn->aux.step = (uint32_t)kr->p[i].sym;
        dn->left = init;
        decl_node_set_type(ctx, dn, zero_cc_type_to_typeinfo(ctx->perm_arena, kr->p[i].type));
        dn->next = block->left;
        block->left = decl;
    }
}

#endif
