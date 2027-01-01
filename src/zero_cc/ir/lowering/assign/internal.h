#ifndef ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H
#define ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H

#include <stdbool.h>
#include "zero_cc/ir/lowering/internal.h"

bool zc_assign_atomic_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, ZeroCCASTNode *left_node, int *res);
bool zc_incdec_atomic(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, ZeroCCASTNode *operand, int *res);
bool zc_assign_atomic_plain(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, ZeroCCASTNode *left_node, int *res);
bool zc_assign_wide_scalar(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_quad_cxld_part(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_i64_vm_complex(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_incdec_complex_part(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, ZeroCCASTNode *operand, int *res);
bool zc_assign_deref_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);

int lower_half_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);
int lower_bf16_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);
bool zc_assign_ptr_compound_scale(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
bool zc_assign_member_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int right_is_64, int right_unsigned, int *res);
bool zc_assign_index_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
bool zc_assign_ident_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
void zc_emit_vector_compound_inplace(ZeroCCCompiler *c, int base_t, size_t vsize,
                                     const ZeroCCType *vel, int op,
                                     int rhs_t, bool rhs_is_vec, bool rhs_is_flt);
void member_apply_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                           ZeroCCASTNode *node, int op_tok, int addr,
                           int *right_temp, size_t m_size, bool is_flt, bool rhs_is_flt,
                           const TypeInfo *member_ti);

/* `f = d` with a float lvalue and a wider floating RHS: the stored value and
 * the value of the expression are both rounded to float (C99 6.5.16). */
static inline int zc_assign_round_plain(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                        const ZeroCCASTNode *node, const ZeroCCASTNode *left,
                                        int temp, bool rhs_is_float) {
    if (!rhs_is_float || temp == TEMP_NONE || !left) return temp;
    const ZeroCCASTNode *rn = zero_cc_ast_get(arena, node->right);
    const TypeInfo *rti = rn ? ast_node_get_typeinfo(c, (ZeroCCASTNode *)rn) : NULL;
    if (!rti || !type_is_floating(rti) || type_size(rti) != 8) return temp;
    return lower_round_float_result(c, temp, ast_node_get_typeinfo(c, (ZeroCCASTNode *)left));
}

/* True for real floating RHS arithmetic on a narrow integer object. */
static inline bool zc_is_int_fp_compound(int op, const TypeInfo *ti) {
    return ti && type_is_integer(ti) && type_size(ti) <= 8 &&
           (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
            op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN);
}

int zc_emit_int_fp_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            const ZeroCCASTNode *node, int op, int lhs, int rhs,
                            const TypeInfo *ti);

/* True when an aggregate or vector assignment must copy object bytes rather
 * than storing a single register word. */
static inline bool zc_assign_needs_object_copy(ZeroCCCompiler *c,
                                               ZeroCCASTArena *arena,
                                               const TypeInfo *dst_ti,
                                               size_t dst_sz,
                                               ASTRef rhs_ref) {
    if (zc_record_assign_needs_copy(c, arena, dst_ti, dst_sz, rhs_ref))
        return true;
    if (dst_sz > 8) return true;
    return dst_ti && type_is_vector(dst_ti) &&
           ast_expr_is_vector_addr(c, arena, rhs_ref);
}

/* The value of a record (or vector) assignment whose destination is at `dst`:
 * the destination address when it does not fit a register, else the value. A
 * record source in address form (a global, `*p`) leaves an address in
 * `rhs`, so reload the value from the destination. */
static inline int zc_assign_record_result(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                          const ZeroCCASTNode *node, int dst,
                                          size_t size, int rhs) {
    TypeInfo *ti = ast_node_get_typeinfo(c, (ZeroCCASTNode *)node);
    if (!ti || (ti->kind != TYPE_KIND_STRUCT && ti->kind != TYPE_KIND_UNION))
        return size > 8 ? dst : rhs;
    if (size > zc_record_word_max(c)) return dst;
    if (!zc_record_expr_is_addr(c, arena, node->right)) return rhs;
    int value = zc_alloc_temp(c);
    if (size == 1) ir_emit_load_byte(c, value, dst);
    else if (size == 2) ir_emit_load_16(c, value, dst);
    else if (size <= 4) ir_emit_load_32(c, value, dst);
    else ir_emit_deref(c, value, dst);
    return value;
}

#endif
