#include "zero_cc/ir/lowering/assign/internal.h"

/* Perform the operation in the RHS floating type, then convert the result
 * back to the integer lvalue type. A narrow raw memory load is zero-filled,
 * so restore the signed value before converting it to FP. */
int zc_emit_int_fp_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            const ZeroCCASTNode *node, int op, int lhs, int rhs,
                            const TypeInfo *ti) {
    bool narrow = type_size(ti) < 4;
    /* Restore the signed/unsigned value at every width <= 4: a raw
     * 32-bit load zero-fills, so int -1 would convert as 4294967295. */
    lower_extend_narrow(c, lhs, ti);
    const ZeroCCASTNode *rn = node ? zero_cc_ast_get(arena, node->right) : NULL;
    bool f32 = narrow && zc_node_is_f32(c, rn);
    int lf;
    if (zc_target_is_32bit(c) &&
        (type_size(ti) == 8 || (type_size(ti) == 4 && type_is_unsigned(ti)))) {
        lf = zc_emit_int_to_fp(c, lhs, ti, false);
    } else {
        lf = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, lf, lhs);
    }
    int fp = zc_alloc_temp(c);
    switch (op) {
        case TK_ADD_ASSIGN: ir_emit_fadd(c, fp, lf, rhs); break;
        case TK_SUB_ASSIGN: ir_emit_fsub(c, fp, lf, rhs); break;
        case TK_MUL_ASSIGN: ir_emit_fmul(c, fp, lf, rhs); break;
        default:            ir_emit_fdiv(c, fp, lf, rhs); break;
    }
    if (f32) {
        int rounded = zc_alloc_temp(c);
        ir_emit_cvtsd2ss(c, rounded, fp);
        fp = zc_alloc_temp(c);
        ir_emit_cvtss2sd(c, fp, rounded);
    }
    int result;
    if (ti->kind == TYPE_KIND_BOOL) {
        result = lower_bool_from_double(c, fp);
    } else {
        result = zc_emit_fp_to_int(c, fp, type_size(ti), type_is_unsigned(ti));
        if (type_size(ti) <= 4) lower_extend_narrow(c, result, ti);
    }
    c->expr.is_float = 0;
    return result;
}
