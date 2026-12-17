#ifndef ZERO_CC_X86_MUL33_H
#define ZERO_CC_X86_MUL33_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

/* (x << 5) + x in the register ring has the same low 64 bits as x*33
 * for every value, including the defined negative signed cases. This is
 * machine arithmetic, not a new signed C shift. Sanitized multiplication
 * still uses the original MUL's overflow flags. Each operand is already
 * evaluated into its temporary; no expression is evaluated twice. */
static bool x86_lower_mul33(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                            int dst, int left, int right) {
    if (c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 || c->opts.sanitize_overflow) return false;
    const TypeInfo *ti = ast_node_get_typeinfo(c, node);
    if (!ti || !type_is_integer(ti) || type_size(ti) != 8) return false;
    const ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
    const ZeroCCASTNode *rn = zero_cc_ast_get(arena, node->right);
    int val;
    if (rn && rn->tag == NODE_INT && rn->int_val == 33) val = left;
    else if (ln && ln->tag == NODE_INT && ln->int_val == 33) val = right;
    else return false;
    /* Lowering IR requires an explicit shift source. The later x86
     * immediate fold can omit it after allocation and strict verification. */
    int scaled = zc_alloc_temp(c), count = zc_alloc_temp(c);
    ir_emit_mov_imm(c, count, 5);
    ir_emit_shl(c, scaled, val, count);
    ir_emit_add(c, dst, scaled, val);
    return true;
}

#endif
