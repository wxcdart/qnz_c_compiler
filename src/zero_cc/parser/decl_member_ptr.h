#ifndef ZERO_CC_DECL_MEMBER_PTR_H
#define ZERO_CC_DECL_MEMBER_PTR_H

#include "zero_cc/types/types.h"

/* Pointer-qualifier helpers for struct and union member declarators. */
enum { ZC_MEMBER_CONST = 1, ZC_MEMBER_VOLATILE = 2,
       ZC_MEMBER_RESTRICT = 4, ZC_MEMBER_ATOMIC = 8 };

static inline unsigned zc_member_one_ptr_quals(ZeroCCCompiler *c, size_t *pos) {
    unsigned flags = 0;
    for ((*pos)++; *pos < c->lex.token_count; (*pos)++) {
        switch (c->lex.tokens[*pos].type) {
        case TK_CONST: flags |= ZC_MEMBER_CONST; break;
        case TK_VOLATILE: flags |= ZC_MEMBER_VOLATILE; break;
        case TK_RESTRICT: flags |= ZC_MEMBER_RESTRICT; break;
        case TK_ATOMIC: flags |= ZC_MEMBER_ATOMIC; break;
        default: return flags;
        }
    }
    return flags;
}

/* The final, name-adjacent star supplies the member's own qualifiers. */
static inline unsigned zc_member_parse_ptr_run(ZeroCCCompiler *c, int *depth) {
    unsigned flags = 0;
    while (c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
        flags = zc_member_one_ptr_quals(c, &c->lex.token_pos);
        (*depth)++;
    }
    return flags;
}

static inline ZeroCCType zc_member_qualified_ptr(ZeroCCCompiler *c, size_t *pos,
                                          ZeroCCType *base) {
    unsigned flags = zc_member_one_ptr_quals(c, pos);
    ZeroCCType ptr = zero_cc_type_ptr(base);
    ptr.is_const = (flags & ZC_MEMBER_CONST) != 0;
    ptr.is_volatile = (flags & ZC_MEMBER_VOLATILE) != 0;
    ptr.is_restrict = (flags & ZC_MEMBER_RESTRICT) != 0;
    ptr.is_atomic = (flags & ZC_MEMBER_ATOMIC) != 0;
    return ptr;
}

/* Wrap the member's pointee from left to right, retaining inner qualifiers. */
static inline void zc_member_wrap_decl_ptrs(ZeroCCCompiler *c, ZeroCCStructMember *m,
                                     size_t start, int count) {
    for (int i = 0; i < count && m->base; i++) {
        ZeroCCType ptr = zc_member_qualified_ptr(c, &start, m->base);
        m->base = zero_cc_type_alloc_base(&ptr);
    }
}

/* A pointer member `T **p` records only one TYPE_PTR level (tag=PTR, base=T).
 * Wrap the pointee `extra` more times so the member's type is T with the
 * full star count, matching how locals/params are typed. */
static inline void zero_cc_member_wrap_ptr_levels(ZeroCCStructMember *m, int extra) {
    for (int i = 0; i < extra && m->base; i++) {
        ZeroCCType pt = zero_cc_type_ptr(m->base);
        m->base = zero_cc_type_alloc_base(&pt);
    }
}

/* Store a parsed pointee prototype on the member's (finalized) return-type
 * base so zero_cc_type_to_typeinfo can rebuild the fnptr field's function
 * signature (see zc_parse_member_fn_params). No-op for non-fnptr members. */
static inline void zero_cc_member_attach_fn_params(ZeroCCStructMember *m, const ZeroCCType *params,
                                            size_t count, bool variadic)
{
    if (!m->is_func_ptr || !m->base || !params) return;
    m->base->fn_params = params;
    m->base->fn_param_count = count;
    m->base->fn_is_variadic = variadic;
}

/* In a flat (* ... *name) group the rightmost star applies to the
 * member itself; earlier stars apply to the successive pointees. */
static inline unsigned zc_member_fnptr_outer_quals(ZeroCCCompiler *c, size_t pos, int count) {
    unsigned quals = 0;
    for (int k = 0; k < count; k++) quals = zc_member_one_ptr_quals(c, &pos);
    return quals;
}

#endif
