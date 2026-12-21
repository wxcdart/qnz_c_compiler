/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

int zc_lower_expr_stmt_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        ZeroCCASTNode *block = zero_cc_ast_get(arena, node->left);
        if (!block) return TEMP_NONE;

        c->lowering.vla.block_depth++;

        /* Statement-expression scope (C11 6.9.1.6): the block's
         * declarations are invisible to later sibling statement
         * expressions redeclaring the same name. The parser recorded
         * the block's local-count range in aux.alt/aux.step (same
         * metadata as NODE_BLOCK); cap the lookup here because this
         * path lowers the block's statements directly instead of going
         * through lower_node(NODE_BLOCK). */
        int32_t saved_se_bound = c->loc.lookup_bound;
        if (block->aux.step != 0) c->loc.lookup_bound = (int32_t)(block->aux.step - 1);

        const ZeroCCASTNode *wide_value = zc_wide_struct_stmt_expr_value(c, arena, node);
        int res_temp = TEMP_NONE;
        ASTRef stmt = block->left;
        while (stmt != AST_NULL) {
            ZeroCCASTNode *snode = zero_cc_ast_get(arena, stmt);
            if (!snode) break;
            if (snode->next == AST_NULL && snode->tag == NODE_EXPR_STMT && snode->left != AST_NULL) {
                if (wide_value) {
                    res_temp = zero_cc_lower_lvalue_addr(c, arena, snode->left);
                    c->expr.is_float = 0;
                } else {
                    res_temp = lower_expr(c, arena, snode->left);
                }
            } else {
                lower_node(c, arena, stmt);
            }
            stmt = snode->next;
        }

        c->loc.lookup_bound = saved_se_bound;
        c->lowering.vla.block_depth--;
        return res_temp;
}
