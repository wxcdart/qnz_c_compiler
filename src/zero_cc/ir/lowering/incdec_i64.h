/* ILP32 `long long` ++/--, included by unop.c. */
#ifndef ZEROCC_IR_LOWERING_INCDEC_I64_H
#define ZEROCC_IR_LOWERING_INCDEC_I64_H

#include "zero_cc/ir/lowering/internal.h"

/* The shape-specific ++/-- paths add the step to the low word only and lose
 * the carry. Do a pair load / add64 / store instead, as the ILP32 atomic-local
 * fallback does (64-bit is not lock-free here). Returns TEMP_NONE when the
 * operand is not a 64-bit integer lvalue on a 32-bit target. */
static int lower_ilp32_i64_incdec(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                  ZeroCCASTNode *node, ZeroCCASTNode *operand,
                                  TypeInfo *hti) {
    if (!zc_target_is_32bit(c) || !hti || !type_is_integer(hti) ||
        type_size(hti) != 8 || (hti->modifiers & TYPE_MOD_CONST))
        return TEMP_NONE;
    if (operand->tag == NODE_IDENT && operand->s.str) {
        ZeroCCSym *ksym = zero_cc_find_local(c, operand->s.str);
        ZeroCCGlobalVar *kgv = ksym ? NULL : find_global_var(c, operand->s.str);
        if (ksym && (ksym->is_atomic || ksym->is_const || ksym->type.is_atomic ||
                     ksym->type.is_const))
            return TEMP_NONE;
        if (kgv && kgv->type.is_const)
            return TEMP_NONE;
    }
    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (target == TEMP_NONE)
        return TEMP_NONE;
    int old_v = zc_alloc_temp(c);
    ir_emit_load64(c, old_v, target, 0);
    int delta = zc_alloc_temp(c);
    ir_emit_mov64_imm(c, delta, node->aux.op == TK_INC ? 1 : -1);
    int nv = zc_alloc_temp(c);
    ir_emit_add64(c, nv, old_v, delta);
    ir_emit_store64(c, nv, target, 0);
    c->expr.is_float = 0;
    c->expr.is_64 = 1;
    return (node->flags & 1) ? old_v : nv;
}

#endif
