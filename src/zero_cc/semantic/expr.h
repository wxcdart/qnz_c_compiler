#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "zero_cc/common/arena.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/semantic/scope.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/semantic/promote.h"
/* SemContext is canonically defined in visitor.h (single definition to
 * guarantee one ABI layout across all TUs — historically this header
 * carried a stale 8-field copy that won the first-include race in some
 * TUs, silently shrinking the struct there). */
#include "zero_cc/semantic/visitor.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "zero_cc/types/token.h"

/* Token values matching ZeroCCTokType */
#define EXPR_TK_ASSIGN       TK_ASSIGN
#define EXPR_TK_PLUS         TK_PLUS
#define EXPR_TK_MINUS        TK_MINUS
#define EXPR_TK_STAR         TK_STAR
#define EXPR_TK_SLASH        TK_SLASH
#define EXPR_TK_PERCENT      TK_PERCENT
#define EXPR_TK_AMP          TK_AMP
#define EXPR_TK_PIPE         TK_PIPE
#define EXPR_TK_CARET        TK_CARET
#define EXPR_TK_TILDE        TK_TILDE
#define EXPR_TK_BANG         TK_BANG
#define EXPR_TK_EQ           TK_EQ
#define EXPR_TK_NE           TK_NE
#define EXPR_TK_LT           TK_LT
#define EXPR_TK_LE           TK_LE
#define EXPR_TK_GT           TK_GT
#define EXPR_TK_GE           TK_GE
#define EXPR_TK_LOGAND       TK_LOGAND
#define EXPR_TK_LOGOR        TK_LOGOR
#define EXPR_TK_SHL          TK_SHL
#define EXPR_TK_SHR          TK_SHR
#define EXPR_TK_INC          TK_INC
#define EXPR_TK_DEC          TK_DEC
#define EXPR_TK_ADD_ASSIGN   TK_ADD_ASSIGN
#define EXPR_TK_SUB_ASSIGN   TK_SUB_ASSIGN
#define EXPR_TK_MUL_ASSIGN   TK_MUL_ASSIGN
#define EXPR_TK_DIV_ASSIGN   TK_DIV_ASSIGN
#define EXPR_TK_MOD_ASSIGN   TK_MOD_ASSIGN
#define EXPR_TK_AND_ASSIGN   TK_AND_ASSIGN
#define EXPR_TK_OR_ASSIGN    TK_OR_ASSIGN
#define EXPR_TK_XOR_ASSIGN   TK_XOR_ASSIGN
#define EXPR_TK_SHL_ASSIGN   TK_SHL_ASSIGN
#define EXPR_TK_SHR_ASSIGN   TK_SHR_ASSIGN

/* Compatibility Aliases for AST Node Tags */
#ifndef AST_INT_LITERAL
#define AST_INT_LITERAL    NODE_INT
#endif
#ifndef AST_FLOAT_LITERAL
#define AST_FLOAT_LITERAL  NODE_FLOAT
#endif
#ifndef AST_STRING_LITERAL
#define AST_STRING_LITERAL NODE_STRING
#endif
#ifndef AST_IDENTIFIER
#define AST_IDENTIFIER     NODE_IDENT
#endif
#ifndef AST_UNARY
#define AST_UNARY          NODE_UNOP
#endif
#ifndef AST_BINARY
#define AST_BINARY         NODE_BINOP
#endif
#ifndef AST_CALL
#define AST_CALL           NODE_CALL
#endif
#ifndef AST_CAST
#define AST_CAST           NODE_CAST
#endif
#ifndef AST_MEMBER_ACCESS
#define AST_MEMBER_ACCESS  NODE_MEMBER
#endif

/* SemContext comes from visitor.h — see the include block above. */

/**
 * Retrieve the TypeInfo pointer associated with an AST node.
 * Uses node->aux.extra as an arena byte offset into ctx->perm_arena.
 * Returns NULL if no type has been set or if node is NULL.
 */
TypeInfo *expr_node_type(SemContext *ctx, const ZeroCCASTNode *node);

/**
 * Associate a TypeInfo pointer with an AST node by storing its arena byte offset
 * in node->aux.extra.
 */
void expr_node_set_type(SemContext *ctx, ZeroCCASTNode *node, TypeInfo *type);

/* Rewrites a GNU part extractor applied to a real operand; see expr.c. */
bool sem_rewrite_real_part(SemContext *ctx, ZeroCCASTNode *node, TypeInfo *arg_t, bool is_imag);

/**
 * Expression handler dispatch: evaluates an expression node, determines its type,
 * verifies semantic correctness (types, operands, symbol resolution), records diagnostics
 * on failure, annotates node->aux.extra, and returns the computed TypeInfo*.
 */
/* GCC generic atomic builtins (__atomic_load/store/exchange/
 * compare_exchange) share names with the libatomic runtime entry
 * points, whose prototypes differ (leading size argument). A TU that
 * defines the libatomic stubs (reference-build fixtures) must not
 * have the builtin forms validated against those prototypes. */
bool sem_is_generic_atomic_builtin(const char *name);

TypeInfo *expr_handle_expression(SemContext *ctx, ZeroCCASTNode *node);

/* Specific Expression Handlers */
TypeInfo *expr_handle_literal(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_identifier(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_unary(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_binary(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_assignment(SemContext *ctx, ZeroCCASTNode *node);
bool expr_empty_asm_pointer_tie(SemContext *ctx, const ZeroCCASTNode *node,
                               const TypeInfo *dst, const TypeInfo *src);
TypeInfo *expr_handle_call(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_cast(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_va_start(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_va_arg(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_member(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_index(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_handle_ternary(SemContext *ctx, ZeroCCASTNode *node);
TypeInfo *expr_conditional_type(SemContext *ctx, const ZeroCCASTNode *then_n,
                                TypeInfo *then_t, const ZeroCCASTNode *else_n,
                                TypeInfo *else_t);
bool expr_complete_record(SemContext *ctx, TypeInfo *record);

#ifdef __cplusplus
}
#endif
