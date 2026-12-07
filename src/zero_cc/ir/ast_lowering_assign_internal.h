#ifndef ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H
#define ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H

#include <stdbool.h>
#include "zero_cc/ir/ast_lowering_internal.h"

bool zc_assign_guard_g0(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_guard_g1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_guard_g2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);

int lower_half_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);
int lower_bf16_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);
bool zc_assign_path_g0(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
bool zc_assign_path_g1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
bool zc_assign_path_g2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
bool zc_assign_path_g3(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res);
void zc_emit_vector_compound_inplace(ZeroCCCompiler *c, int base_t, size_t vsize,
                                     const ZeroCCType *vel, int op,
                                     int rhs_t, bool rhs_is_vec, bool rhs_is_flt);
void member_apply_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                           ZeroCCASTNode *node, int op_tok, int addr,
                           int *right_temp, size_t m_size, bool is_flt,
                           const TypeInfo *member_ti);

#endif
