#ifndef ZERO_CC_PARSER_OFFSETOF_AST_H
#define ZERO_CC_PARSER_OFFSETOF_AST_H

/* __builtin_offsetof parsing (split from ast_expr.c, Sprint 1440
 * SIZ001): member offsets are static except after a VLA member, where
 * the dynamic re-layout (parser/vla_struct.h) supplies the runtime
 * offset; array subscripts scale by the element stride, with a
 * variably-modified row stride read from the captured bound. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "zero_cc/types/types.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/parser/type_parser.h"

ASTRef parse_assignment_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena);

static inline ASTRef zc_offsetof_binop(ZeroCCASTArena *arena, ASTRef left, ASTRef right, uint32_t op) {
    ZeroCCASTNode *ln = zero_cc_ast_get(arena, left);
    ZeroCCASTNode *rn = zero_cc_ast_get(arena, right);
    if (ln && rn && ln->tag == NODE_INT && rn->tag == NODE_INT) {
        if (op == (uint32_t)TK_PLUS) {
            ln->int_val += rn->int_val;
            return left;
        } else if (op == (uint32_t)TK_STAR) {
            ln->int_val *= rn->int_val;
            return left;
        }
    }
    ASTRef bin_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
    ZeroCCASTNode *bn = zero_cc_ast_get(arena, bin_ref);
    bn->left = left;
    bn->right = right;
    bn->aux.op = op;
    return bin_ref;
}

static inline ASTRef parse_builtin_offsetof_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        c->lex.token_pos++;
    }
    ZeroCCType ty = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
        c->lex.token_pos++;
    }

    ASTRef offset_expr = zero_cc_ast_alloc_node(arena, NODE_INT);
    zero_cc_ast_get(arena, offset_expr)->int_val = 0;

    ZeroCCType cur_ty = ty;

    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_DOT) {
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            const char *mname = c->lex.tokens[c->lex.token_pos].str_val;
            c->lex.token_pos++;
            bool found = false;
            if (cur_ty.tag == TYPE_STRUCT || cur_ty.tag == TYPE_UNION) {
                for (size_t m = 0; m < cur_ty.member_count; m++) {
                    if (strcmp(cur_ty.members[m].name, mname) == 0) {
                        /* Sprint 1440: a member after a VLA member sits
                         * at a runtime offset; the static offset is the
                         * 2-element placeholder layout. Use the dynamic
                         * re-layout (same walk as runtime sizeof). */
                        ASTRef dyn_off = cur_ty.is_vla_struct
                            ? zc_vla_struct_member_offset_ast(
                                  arena, (ZeroCCASTArena *)c->tu_ast_arena,
                                  &cur_ty, cur_ty.struct_name, mname)
                            : AST_NULL;
                        int64_t m_off = (int64_t)cur_ty.members[m].offset;
                        if (dyn_off != AST_NULL) {
                            offset_expr = zc_offsetof_binop(arena, offset_expr, dyn_off, (uint32_t)TK_PLUS);
                        } else if (m_off != 0) {
                            ASTRef off_node = zero_cc_ast_alloc_node(arena, NODE_INT);
                            zero_cc_ast_get(arena, off_node)->int_val = m_off;
                            offset_expr = zc_offsetof_binop(arena, offset_expr, off_node, (uint32_t)TK_PLUS);
                        }
                        if (cur_ty.members[m].base && (cur_ty.members[m].tag == TYPE_STRUCT || cur_ty.members[m].tag == TYPE_UNION)) {
                            cur_ty = *cur_ty.members[m].base;
                        } else if (cur_ty.members[m].base && cur_ty.members[m].tag == TYPE_ARRAY) {
                            cur_ty.base = cur_ty.members[m].base;
                            cur_ty.tag = TYPE_ARRAY;
                            cur_ty.size = cur_ty.members[m].size;
                            cur_ty.is_vla = cur_ty.members[m].is_vla;
                            cur_ty.vla_dim = cur_ty.members[m].vla_dim;
                        } else {
                            cur_ty.tag = cur_ty.members[m].tag;
                            cur_ty.size = cur_ty.members[m].size;
                            cur_ty.base = cur_ty.members[m].base;
                            cur_ty.is_vla = cur_ty.members[m].is_vla;
                            cur_ty.vla_dim = cur_ty.members[m].vla_dim;
                            cur_ty.member_count = 0;
                        }
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
            c->lex.token_pos++; /* consume '[' */
            ASTRef idx_ast = parse_assignment_ast(c, arena);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                c->lex.token_pos++; /* consume ']' */
            }
            ASTRef stride_ast = AST_NULL;
            if (cur_ty.base && cur_ty.base->is_vla && cur_ty.base->vla_dim != 0) {
                size_t sub_elem_sz = (cur_ty.base->size > 0) ? cur_ty.base->size : 4;
                ASTRef sub_sz_node = zero_cc_ast_alloc_node(arena, NODE_INT);
                zero_cc_ast_get(arena, sub_sz_node)->int_val = (int64_t)sub_elem_sz;
                stride_ast = zc_offsetof_binop(arena, (ASTRef)cur_ty.base->vla_dim, sub_sz_node, (uint32_t)TK_STAR);
            } else {
                size_t elem_sz = (cur_ty.base && cur_ty.base->size > 0) ? cur_ty.base->size : (cur_ty.size > 0 ? cur_ty.size : 4);
                stride_ast = zero_cc_ast_alloc_node(arena, NODE_INT);
                zero_cc_ast_get(arena, stride_ast)->int_val = (int64_t)elem_sz;
            }
            ASTRef term = zc_offsetof_binop(arena, idx_ast, stride_ast, (uint32_t)TK_STAR);
            offset_expr = zc_offsetof_binop(arena, offset_expr, term, (uint32_t)TK_PLUS);
            if (cur_ty.base) {
                cur_ty = *cur_ty.base;
            }
        } else {
            break;
        }
    }

    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
        c->lex.token_pos++;
    }
    return offset_expr;
}

#endif /* ZERO_CC_PARSER_OFFSETOF_AST_H */
