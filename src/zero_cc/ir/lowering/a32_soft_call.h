#ifndef ZERO_CC_LOWERING_A32_SOFT_CALL_H
#define ZERO_CC_LOWERING_A32_SOFT_CALL_H

#include "zero_cc/ir/lowering/soft_float_check.h"

/* Joint 15e-2: soft float passes FP values by the base AAPCS. Complex values,
 * floating vectors and nested functions (internal convention) stay refused. */
static void zc_a32_softfp_check_call(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                     ZeroCCASTNode *node, const ZeroCCType *ret,
                                     const ZeroCCFunction *callee) {
    if (!zc_a32_softfp(c)) return;
    bool nested = callee && callee->is_nested;
    bool bad = zc_a32_value_refused(ret, nested);
    for (ASTRef a = node->right; !bad && a != AST_NULL;) {
        ZeroCCASTNode *n = zero_cc_ast_get(arena, a);
        if (!n) break;
        TypeInfo *ti = ast_node_get_typeinfo(c, n);
        /* Arrays and functions decay to pointers: only values matter. */
        if (ti && ti->kind != TYPE_KIND_POINTER && ti->kind != TYPE_KIND_ARRAY &&
            ti->kind != TYPE_KIND_FUNCTION) {
            ZeroCCType t = typeinfo_to_zero_cc_type(ti);
            const ZeroCCType *rec = type_is_struct_or_union(ti) && ti->details.record.tag
                                  ? zero_cc_find_struct(c, ti->details.record.tag) : NULL;
            bad = zc_a32_value_refused(rec ? rec : &t, nested) ||
                  (nested && type_is_floating(ti));
        }
        a = n->next;
    }
    if (bad)
        diag_report_error_at_token(c, "soft float cannot pass complex or vector floating "
            "values, or floating values to a nested function, yet ('%s')", c->tgt.no_fpu);
}

#endif
