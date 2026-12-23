/* AST Lowering - static-local address-taken prescan (Sprint 974
 * split from core.c for SIZ001) */

#include <string.h>

#include "zero_cc/ir/lowering/internal.h"

/* If `operand` is the operand of an address-of, mark the static local it
 * names (walking through member chains to the base identifier).  Marks ALL
 * static locals with the name (shadowing is rare; over-marking is safe). */
static void zc_prescan_mark_addr_of(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef operand) {
    if (operand == AST_NULL) return;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, operand);
    if (!n) return;
    if (n->tag == NODE_MEMBER || n->tag == NODE_INDEX) {
        zc_prescan_mark_addr_of(c, arena, n->left);
        return;
    }
    if (n->tag == NODE_IDENT && n->s.str) {
        for (size_t i = 0; i < c->loc.count; i++) {
            ZeroCCSym *s = &c->loc.syms[i];
            if (s->name[0] && strcmp(s->name, n->s.str) == 0) {
                if (s->is_static_local) {
                    s->static_addr_taken = true;
                } else {
                    s->addr_taken = true;
                }
            }
        }
    }
}

/* Recursively visit every expression/statement sub-node of `ref`, marking
 * statics whose address is taken via `&`. */
static void zc_prescan_visit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return;
    switch (n->tag) {
        case NODE_UNOP:
            if (n->aux.op == '&' || n->aux.op == TK_AMP) zc_prescan_mark_addr_of(c, arena, n->left);
            zc_prescan_visit(c, arena, n->left);
            break;
        case NODE_BINOP:
        case NODE_COMMA:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_ASSIGN:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_TERNARY:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            zc_prescan_visit(c, arena, n->aux.alt);
            break;
        case NODE_CAST:
            zc_prescan_visit(c, arena, n->left);
            break;
        case NODE_MEMBER:
            /* Member access: follow the base without marking base ident as bare use */
            {
                ASTRef curr = n->left;
                while (curr != AST_NULL) {
                    ZeroCCASTNode *mn = zero_cc_ast_get(arena, curr);
                    if (!mn) break;
                    if (mn->tag == NODE_MEMBER) {
                        curr = mn->left;
                    } else if (mn->tag == NODE_IDENT) {
                        break;
                    } else {
                        zc_prescan_visit(c, arena, curr);
                        break;
                    }
                }
            }
            break;
        case NODE_IDENT:
            if (n->s.str) {
                for (size_t i = 0; i < c->loc.count; i++) {
                    ZeroCCSym *s = &c->loc.syms[i];
                    if (s->name[0] && strcmp(s->name, n->s.str) == 0) { s->has_bare_use = true; }
                }
            }
            break;
        case NODE_INDEX:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_CALL: {
            zc_prescan_visit(c, arena, n->left);
            ASTRef a = n->right;
            while (a != AST_NULL) {
                ZeroCCASTNode *an = zero_cc_ast_get(arena, a);
                zc_prescan_visit(c, arena, a);
                a = an ? an->next : AST_NULL;
            }
            break;
        }
        case NODE_COMPOUND_LIT:
            if (n->aux.step > 0 && (size_t)(n->aux.step - 1) < c->loc.count) {
                c->loc.syms[n->aux.step - 1].has_bare_use = true;
            }
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_VA_ARG:
        case NODE_VA_START:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_STMT_EXPR:
            zc_prescan_visit(c, arena, n->left);
            break;
        case NODE_BLOCK: {
            ASTRef s = n->left;
            while (s != AST_NULL) {
                ZeroCCASTNode *sn = zero_cc_ast_get(arena, s);
                zc_prescan_visit(c, arena, s);
                s = sn ? sn->next : AST_NULL;
            }
            break;
        }
        case NODE_EXPR_STMT:
        case NODE_RETURN:
        case NODE_LABEL:
            zc_prescan_visit(c, arena, n->left);
            break;
        case NODE_ASM: {
            /* Sprint 135: operand expressions live in the asm payload */
            if (n->int_val >= 0 && (size_t)n->int_val < c->asm_st.stmt_count) {
                ZeroCCAsmStmt *as = &c->asm_st.stmts[n->int_val];
                for (int i = 0; i < as->out_count; i++) {
                    zc_prescan_visit(c, arena, as->out_exprs[i]);
                }
                for (int i = 0; i < as->in_count; i++) {
                    zc_prescan_visit(c, arena, as->in_exprs[i]);
                }
            }
            break;
        }
        case NODE_IF:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            zc_prescan_visit(c, arena, n->aux.alt);
            break;
        case NODE_WHILE:
        case NODE_DO_WHILE:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_FOR:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            zc_prescan_visit(c, arena, n->aux.alt);   /* body */
            zc_prescan_visit(c, arena, n->aux.step);  /* step */
            break;
        case NODE_SWITCH:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_CASE:
            zc_prescan_visit(c, arena, n->left);
            zc_prescan_visit(c, arena, n->right);
            break;
        case NODE_DEFAULT:
        case NODE_DECL:
            if (n->left != AST_NULL && n->aux.step > 0 && (size_t)(n->aux.step - 1) < c->loc.count) {
                ZeroCCSym *s = &c->loc.syms[n->aux.step - 1];
                if (s->type.tag == TYPE_STRUCT) s->has_bare_use = true;
            }
            zc_prescan_visit(c, arena, n->left);
            break;
        case NODE_STATIC_ASSERT:
            zc_prescan_visit(c, arena, n->left);
            break;
        default:
            break;
    }
}

/* Mark every static local in the current function whose address can be
 * materialized: any static array (decays to a pointer) and any static that
 * appears as the operand of `&` (directly or as the base of a member chain).
 * Baked initializer captures are already marked from committed edges.
 * Must run before lowering so the flag is visible to every access site. */
void zero_cc_prescan_static_addr_taken(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef body) {
    for (size_t i = 0; i < c->loc.count; i++) {
        ZeroCCSym *s = &c->loc.syms[i];
        if (s->is_static_local && s->type.tag == TYPE_ARRAY) s->static_addr_taken = true;
    }
    zc_prescan_visit(c, arena, body);
}

