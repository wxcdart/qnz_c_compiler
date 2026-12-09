#ifndef ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H
#define ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H

#include <stdbool.h>
#include "zero_cc/ir/lowering/internal.h"

bool zc_assign_wide_scalar(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_i64_vm_complex(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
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
                           int *right_temp, size_t m_size, bool is_flt,
                           const TypeInfo *member_ti);

#endif
