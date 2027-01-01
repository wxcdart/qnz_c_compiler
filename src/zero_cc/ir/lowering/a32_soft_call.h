#ifndef ZERO_CC_LOWERING_A32_SOFT_CALL_H
#define ZERO_CC_LOWERING_A32_SOFT_CALL_H

#include "zero_cc/ir/lowering/soft_float_check.h"

/* Joint 15e-1: AArch32 soft float keeps floating values inside a function.
 * The backend still places call arguments by the VFP rule, so a floating
 * argument or result is an error until the base AAPCS lands (15e-2). */
static void zc_a32_softfp_check_call(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                     ZeroCCASTNode *node, const ZeroCCType *ret,
                                     int fp_args) {
    if (!zc_a32_softfp(c)) return;
    bool fp = fp_args > 0 || zc_a32_value_needs_fpu(ret, 0);
    for (ASTRef a = node->right; !fp && a != AST_NULL;) {
        ZeroCCASTNode *n = zero_cc_ast_get(arena, a);
        if (!n) break;
        TypeInfo *ti = ast_node_get_typeinfo(c, n);
        /* Arrays and functions decay to pointers: only values matter. */
        if (ti && ti->kind != TYPE_KIND_POINTER && ti->kind != TYPE_KIND_ARRAY &&
            ti->kind != TYPE_KIND_FUNCTION) {
            ZeroCCType t = typeinfo_to_zero_cc_type(ti);
            const ZeroCCType *rec = type_is_struct_or_union(ti) && ti->details.record.tag
                                  ? zero_cc_find_struct(c, ti->details.record.tag) : NULL;
            fp = type_is_floating(ti) || ti->is_half || ti->is_bf16 ||
                 zc_a32_value_needs_fpu(rec ? rec : &t, 0);
        }
        a = n->next;
    }
    if (fp)
        diag_report_error_at_token(c, "soft float cannot pass or return floating values "
                                      "across a call yet ('%s')", c->tgt.no_fpu);
}

#endif
