#ifndef ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H
#define ZERO_CC_AST_LOWERING_ASSIGN_INTERNAL_H

#include <stdbool.h>
#include "zero_cc/ir/ast_lowering_internal.h"

bool zc_assign_guard_g0(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_guard_g1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);
bool zc_assign_guard_g2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res);

int lower_half_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);
int lower_bf16_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound);

#endif
