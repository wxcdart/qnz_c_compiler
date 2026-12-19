#ifndef ZERO_CC_LOWERING_EXPR_INTERNAL_H
#define ZERO_CC_LOWERING_EXPR_INTERNAL_H

#include "zero_cc/ir/lowering/internal.h"

/* Expression cases split out of lower_expr_body (the lowering/expr folder). */
int zc_lower_expr_int(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_vla_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_vla_dim_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_bool(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_nullptr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_float(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_string(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_label_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_ident(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_ternary(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_compound_lit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_stmt_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_index(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_member(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);

/* Helpers shared between expr.c and the expr folder. */
int ast_expr_is_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
bool zc_type_offset_is_float(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_float128(const ZeroCCCompiler *c, const ZeroCCType *t, size_t off);
int zc_type_offset_decimal_width(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_decimal128(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_int128(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_half(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_bf16(const ZeroCCType *t, size_t off);
int zc_half_init_bits(ZeroCCCompiler *c, int val_temp);
int zc_bf16_init_bits(ZeroCCCompiler *c, int val_temp);
int zc_f128_new_obj(ZeroCCCompiler *c);

#endif
