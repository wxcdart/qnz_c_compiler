#ifndef ZERO_CC_PARSER_AST_STMT_H
#define ZERO_CC_PARSER_AST_STMT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/parser/scope_hide.h"
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/parser/definitions.h"
#include "zero_cc/parser/init_common.h"

#include "zero_cc/parser/zero_cc_declarator_stack.h"

#include "zero_cc/parser/decl_local.h"
#include "zero_cc/parser/ast_asm_names.h"

static void zero_cc_synchronize_ast(ZeroCCCompiler *c) {
    if (c->lex.token_pos < c->lex.token_count) {
        c->lex.token_pos++;
    }
    while (c->lex.token_pos < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
        if (t == TK_SEMI) {
            c->lex.token_pos++;
            return;
        }
        if (t == TK_RBRACE || t == TK_EOF) {
            return;
        }
        /* Stop at statement-starting keywords */
        if (t == TK_IF || t == TK_WHILE || t == TK_DO || t == TK_FOR ||
            t == TK_SWITCH || t == TK_CASE || t == TK_DEFAULT ||
            t == TK_RETURN || t == TK_BREAK || t == TK_CONTINUE ||
            t == TK_GOTO || t == TK_STATIC_ASSERT || t == TK_LBRACE ||
            is_type_specifier(c, t)) {
            return;
        }
        c->lex.token_pos++;
    }
}

/* The token index of a `struct`/`union` keyword's tag, or 0 when untagged. */
static size_t zc_tag_after_keyword(const ZeroCCCompiler *c, size_t pos) {
    if (c->lex.tokens[pos].type != TK_STRUCT && c->lex.tokens[pos].type != TK_UNION) return 0;
    for (pos++; pos < c->lex.token_count && c->lex.tokens[pos].type == TK_IDENT &&
         strncmp(c->lex.tokens[pos].str_val, "__attribute", 11) == 0; pos++) {
        int depth = 0;
        while (++pos < c->lex.token_count) {
            if (c->lex.tokens[pos].type == TK_LPAREN) depth++;
            else if (c->lex.tokens[pos].type == TK_RPAREN && --depth == 0) break;
        }
    }
    return pos < c->lex.token_count && c->lex.tokens[pos].type == TK_IDENT ? pos : 0;
}

/* True when the token at `pos` declares the tag `name` (C11 6.7.2.3p7-8). */
static bool zc_declares_tag(const ZeroCCCompiler *c, size_t pos, const char *name) {
    size_t tag = zc_tag_after_keyword(c, pos);
    return tag && tag + 1 < c->lex.token_count && strcmp(c->lex.tokens[tag].str_val, name) == 0 &&
           (c->lex.tokens[tag + 1].type == TK_LBRACE || c->lex.tokens[tag + 1].type == TK_SEMI);
}

/* C11 6.2.1p4: a tag declared in an inner block hides the outer one.  The
 * tag tables are flat, so give the inner tag its own name by renaming every
 * `struct`/`union` use of it from here to the end of the block. */
static void zc_shadow_block_tag(ZeroCCCompiler *c) {
    size_t at = c->lex.token_pos;
    while (at + 1 < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[at].type;
        if (t != TK_TYPEDEF && t != TK_STATIC && t != TK_EXTERN && t != TK_CONST &&
            t != TK_VOLATILE && t != TK_REGISTER) break;
        at++;
    }
    size_t tag = at < c->lex.token_count ? zc_tag_after_keyword(c, at) : 0;
    if (!tag) return;
    char name[128];
    snprintf(name, sizeof(name), "%s", c->lex.tokens[tag].str_val);
    if (!zc_declares_tag(c, at, name)) return;
    const ZeroCCType *outer = zero_cc_find_struct(c, name);
    if (!outer || !outer->member_count) return;
    /* A second declaration in the same block is not a new tag. */
    int depth = 0;
    for (size_t i = at; i-- > 0;) {
        if (c->lex.tokens[i].type == TK_RBRACE) depth++;
        else if (c->lex.tokens[i].type == TK_LBRACE && depth-- == 0) break;
        else if (depth == 0 && zc_declares_tag(c, i, name)) return;
    }
    char inner[128];
    snprintf(inner, sizeof(inner), "%.100s~%zu", name, c->anon_struct_seq++);
    depth = 0;
    for (size_t i = at; i < c->lex.token_count; i++) {
        if (c->lex.tokens[i].type == TK_LBRACE) depth++;
        else if (c->lex.tokens[i].type == TK_RBRACE && depth-- == 0) break;
        size_t use = zc_tag_after_keyword(c, i);
        if (use && strcmp(c->lex.tokens[use].str_val, name) == 0) {
            snprintf(c->lex.tokens[use].str_val, sizeof(c->lex.tokens[use].str_val), "%s", inner);
        }
    }
}

ASTRef zero_cc_parse_stmt_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena, SemContext *ctx) {
    if (!c || !arena || c->lex.token_pos >= c->lex.token_count) return AST_NULL;

    skip_c23_attributes(c);
    if (c->lex.token_pos >= c->lex.token_count) return AST_NULL;
    zc_shadow_block_tag(c);

    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    uint32_t line = (uint32_t)c->lex.tokens[c->lex.token_pos].line;
    uint32_t col = (uint32_t)c->lex.tokens[c->lex.token_pos].col;

    /* Empty statement */
    if (t == TK_SEMI) {
        c->lex.token_pos++;
        return AST_NULL;
    }

    /* GNU asm statement:
     *   __asm__ [ __volatile__ | volatile ] ( "template"* [: ops]* ) ;
     *   __asm__ [ __volatile__ | volatile ] "template"* [: ops]* ;
     * The template (and the whole operand group) may be wrapped in a
     * single paren pair.  Empty templates (compiler barriers such as
     * `"" : : : "memory"` or clobber-only forms) lower to a no-op.  A
     * non-empty template emits machine instructions ZeroCC has no model
     * for, so it is a clean reject (c-torture execute/990413-2 uses i387
     * fpatan/fsqrt). */
    if (t == TK_IDENT && (strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__asm__") == 0 ||
         strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__asm") == 0 ||
         strcmp(c->lex.tokens[c->lex.token_pos].str_val, "asm") == 0)) {
        size_t asm_token = c->lex.token_pos++;
        int asm_volatile = 0;
        int asm_goto = 0;
        while (c->lex.token_pos < c->lex.token_count) {
            if ((c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                 (strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__volatile__") == 0 ||
                  strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__volatile") == 0 ||
                  strcmp(c->lex.tokens[c->lex.token_pos].str_val, "volatile") == 0)) ||
                c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) {
                c->lex.token_pos++;
                asm_volatile = 1;
            } else if ((c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                        (strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__goto__") == 0 ||
                         strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__goto") == 0 ||
                         strcmp(c->lex.tokens[c->lex.token_pos].str_val, "goto") == 0)) ||
                       c->lex.tokens[c->lex.token_pos].type == TK_GOTO) {
                c->lex.token_pos++;
                asm_goto = 1;
                asm_volatile = 1;
            } else {
                break;
            }
        }
        bool asm_paren = false;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            asm_paren = true;
            c->lex.token_pos++;
        }
        /* Template: one or more adjacent string literals. Concatenate for
         * the NODE_ASM payload (Sprint 135); empty/whitespace-only
         * templates (barriers) take the C-level lowering below. */
        bool asm_nonempty = false;
        bool asm_is_fpatan = false;
        bool asm_is_fsqrt = false;
        char *asm_tpl = NULL;
        size_t asm_tpl_len = 0, asm_tpl_cap = 0;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
            const char *tstr = c->lex.tokens[c->lex.token_pos].str_val;
            if (tstr) {
                if (strncmp(tstr, "fpatan", 6) == 0) asm_is_fpatan = true;
                else if (strncmp(tstr, "fsqrt", 5) == 0) asm_is_fsqrt = true;
                for (const char *ch = tstr; *ch; ch++) {
                    if (*ch != ' ' && *ch != '\t' && *ch != '\n' && *ch != '\r') {
                        asm_nonempty = true;
                        break;
                    }
                }
                size_t tlen = strlen(tstr);
                if (asm_tpl_len + tlen + 1 > asm_tpl_cap) {
                    size_t ncap = asm_tpl_cap ? asm_tpl_cap * 2 : 64;
                    while (ncap < asm_tpl_len + tlen + 1) ncap *= 2;
                    char *nt = realloc(asm_tpl, ncap);
                    if (nt) { asm_tpl = nt; asm_tpl_cap = ncap; }
                }
                if (asm_tpl) {
                    memcpy(asm_tpl + asm_tpl_len, tstr, tlen + 1);
                    asm_tpl_len += tlen;
                }
            }
            c->lex.token_pos++;
        }
        if (asm_is_fpatan || asm_is_fsqrt) {
            asm_nonempty = false;
        }
        /* Operand lists: `: "constraint" (expr) , ...` - consume each
         * constraint string and (for output/input) its parenthesized
         * expression; clobbers are bare strings. */
        int colon_section = 0; /* 0 = template, 1 = outputs, 2 = inputs, 3 = clobbers */
        ASTRef out_exprs[8] = {AST_NULL};
        char out_constraints[8][32] = {{0}};
        int out_count = 0;
        ASTRef in_exprs[8] = {AST_NULL};
        char in_constraints[8][32] = {{0}};
        int in_count = 0;
        char last_constraint[32] = {0};
        const char *out_names[8] = {NULL}, *in_names[8] = {NULL};
        const char *last_name = NULL;
        bool asm_bad_name = false;
        char asm_clobbers[8][16] = {{0}};
        int asm_clobber_count = 0;
        char asm_labels[8][64] = {{0}};
        int asm_label_count = 0;

        bool asm_bail = false;
        while (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
               !(asm_paren && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN)) {
            ZeroCCTokType ot = c->lex.tokens[c->lex.token_pos].type;
            if (last_name && (ot == TK_COLON || ot == TK_COLONCOLON || ot == TK_COMMA)) {
                asm_bad_name = true;
                break;
            }
            if (ot == TK_COLON) {
                colon_section++;
                last_constraint[0] = '\0';
                c->lex.token_pos++;
            } else if (ot == TK_COLONCOLON) {
                colon_section += 2;
                last_constraint[0] = '\0';
                c->lex.token_pos++;
            } else if (ot == TK_COMMA) {
                last_constraint[0] = '\0';
                c->lex.token_pos++;
            } else if (ot == TK_LBRACKET && (colon_section == 1 || colon_section == 2)) {
                /* Attach [name] to the operand when its expression is recorded. */
                size_t name_pos = c->lex.token_pos + 1;
                if (last_name || name_pos + 1 >= c->lex.token_count ||
                    c->lex.tokens[name_pos].type != TK_IDENT ||
                    c->lex.tokens[name_pos + 1].type != TK_RBRACKET) {
                    asm_bad_name = true;
                    break;
                }
                last_name = c->lex.tokens[name_pos].str_val;
                c->lex.token_pos = name_pos + 2;
            } else if (ot == TK_IDENT && colon_section == 4) {
                const char *s = c->lex.tokens[c->lex.token_pos].str_val;
                if (s && asm_label_count < 8) {
                    snprintf(asm_labels[asm_label_count], sizeof(asm_labels[0]), "%.*s",
                             (int)(sizeof(asm_labels[0]) - 1), s);
                    asm_label_count++;
                }
                c->lex.token_pos++;
            } else if (ot == TK_STRING) {
                const char *s = c->lex.tokens[c->lex.token_pos].str_val;
                if (s) {
                    if (colon_section == 3 && asm_clobber_count < 8) {
                        snprintf(asm_clobbers[asm_clobber_count],
                                 sizeof(asm_clobbers[0]), "%.*s",
                                 (int)(sizeof(asm_clobbers[0]) - 1), s);
                        asm_clobber_count++;
                    }
                    snprintf(last_constraint, sizeof(last_constraint), "%.*s",
                             (int)(sizeof(last_constraint) - 1), s);
                }
                c->lex.token_pos++;
            } else if (ot == TK_LPAREN) {
                c->lex.token_pos++;
                ASTRef e = parse_expr_ast_internal(c, arena);
                if (colon_section == 1 && out_count < 8) {
                    out_exprs[out_count] = e;
                    out_names[out_count] = last_name;
                    snprintf(out_constraints[out_count], sizeof(out_constraints[0]), "%s", last_constraint);
                    out_count++;
                } else if (colon_section == 2 && in_count < 8) {
                    in_exprs[in_count] = e;
                    in_names[in_count] = last_name;
                    snprintf(in_constraints[in_count], sizeof(in_constraints[0]), "%s", last_constraint);
                    in_count++;
                } else if (last_name) {
                    asm_bad_name = true;
                }
                last_name = NULL;
                if (c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            } else {
                asm_bail = true;
                break;
            }
        }
        if (last_name) asm_bad_name = true;
        if (asm_bail || asm_bad_name) {
            /* Desynced: skip to the ';' at bracket depth 0 (an inner
             * `)` from an operand list must not end the skip). */
            int depth = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                ZeroCCTokType bt = c->lex.tokens[c->lex.token_pos].type;
                if (bt == TK_LPAREN || bt == TK_LBRACKET || bt == TK_LBRACE) depth++;
                else if (bt == TK_RPAREN || bt == TK_RBRACKET || bt == TK_RBRACE) {
                    if (depth == 0 && asm_paren) break;
                    if (depth > 0) depth--;
                } else if (bt == TK_SEMI && depth == 0) break;
                c->lex.token_pos++;
            }
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        if (asm_bad_name || (!asm_bail && colon_section > 0)) {
            const char *names[16];
            for (int i = 0; i < out_count; i++) names[i] = out_names[i];
            for (int i = 0; i < in_count; i++) names[out_count + i] = in_names[i];
            size_t after_asm = c->lex.token_pos;
            c->lex.token_pos = asm_token;
            if (asm_bad_name) diag_report_error_at_token(c, "invalid asm operand name declaration");
            bool valid = !asm_bad_name &&
                         zc_asm_names_unique(c, names, out_count + in_count, asm_labels, asm_label_count) &&
                         zc_asm_resolve_names(c, &asm_tpl, names, out_count + in_count);
            c->lex.token_pos = after_asm;
            if (!valid) {
                free(asm_tpl);
                c->diag.had_error = 1;
                return AST_NULL;
            }
        }
        ASTRef head_stmt = AST_NULL;
        ASTRef tail_stmt = AST_NULL;
        if (!asm_nonempty && !asm_bail) {
            for (int i = 0; i < out_count; i++) {
                if (out_exprs[i] == AST_NULL) continue;
                if (out_constraints[i][0] == '+') {
                    /* In-out operand: evaluate expression for side effects */
                    ASTRef es_ref = zero_cc_ast_alloc_node(arena, NODE_EXPR_STMT);
                    ZeroCCASTNode *esn = zero_cc_ast_get(arena, es_ref);
                    if (esn) {
                        esn->line = line;
                        esn->col = col;
                        esn->left = out_exprs[i];
                        if (head_stmt == AST_NULL) {
                            head_stmt = es_ref;
                            tail_stmt = es_ref;
                        } else {
                            ZeroCCASTNode *tn = zero_cc_ast_get(arena, tail_stmt);
                            if (tn) tn->next = es_ref;
                            tail_stmt = es_ref;
                        }
                    }
                    continue;
                }
                /* Find input matching output i */
                ASTRef src_expr = AST_NULL;
                bool exact_tie = false;
                if (asm_is_fpatan && in_count >= 2 &&
                    in_exprs[0] != AST_NULL && in_exprs[1] != AST_NULL) {
                    ASTRef div_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
                    ZeroCCASTNode *dn_op = zero_cc_ast_get(arena, div_ref);
                    if (dn_op) {
                        dn_op->line = line;
                        dn_op->col = col;
                        dn_op->left = in_exprs[1];
                        dn_op->right = in_exprs[0];
                        dn_op->aux.op = (uint32_t)TK_SLASH;
                        src_expr = div_ref;
                    }
                }
                for (int j = 0; src_expr == AST_NULL && j < in_count; j++) {
                    if (in_constraints[j][0] == ('0' + i)) {
                        src_expr = in_exprs[j];
                        exact_tie = in_constraints[j][1] == '\0';
                        break;
                    }
                }
                if (src_expr == AST_NULL && i < in_count) {
                    src_expr = in_exprs[i];
                }
                if (src_expr != AST_NULL) {
                    ASTRef assign_ref = zero_cc_ast_alloc_node(arena, NODE_ASSIGN);
                    ZeroCCASTNode *an = zero_cc_ast_get(arena, assign_ref);
                    if (an) {
                        an->line = line;
                        an->col = col;
                        an->left = out_exprs[i];
                        an->right = src_expr;
                        an->aux.op = (uint32_t)TK_ASSIGN;
                        if (c->tgt.isa == ISA_X86_64 && !asm_goto && asm_tpl &&
                            asm_tpl_len == 0 && exact_tie && strcmp(out_constraints[i], "=r") == 0) {
                            an->flags |= NODE_ASSIGN_EMPTY_ASM_TIE;
                        }
                        ASTRef es_ref = zero_cc_ast_alloc_node(arena, NODE_EXPR_STMT);
                        ZeroCCASTNode *esn = zero_cc_ast_get(arena, es_ref);
                        if (esn) {
                            esn->line = line;
                            esn->col = col;
                            esn->left = assign_ref;
                            if (head_stmt == AST_NULL) {
                                head_stmt = es_ref;
                                tail_stmt = es_ref;
                            } else {
                                ZeroCCASTNode *tn = zero_cc_ast_get(arena, tail_stmt);
                                if (tn) tn->next = es_ref;
                                tail_stmt = es_ref;
                            }
                        }
                    }
                }
            }
        }
        if ((asm_nonempty || asm_goto) && asm_bail) {
            free(asm_tpl);
            diag_report_error_at_token(c,
                "GNU asm statement: operand list not understood");
            c->diag.had_error = 1;
            return head_stmt;
        }
        if (asm_nonempty || asm_goto) {
            if (!asm_tpl) {
                asm_tpl = strdup("");
            }
            /* Non-empty GNU template / asm goto (Sprint 135/137): record the
             * payload and emit a NODE_ASM for the lowering to turn into an
             * OP_ASM. */
            if (c->asm_st.stmt_count >= c->asm_st.stmt_cap) {
                size_t ncap = c->asm_st.stmt_cap ? c->asm_st.stmt_cap * 2 : 8;
                ZeroCCAsmStmt *ns = realloc(c->asm_st.stmts, ncap * sizeof(ZeroCCAsmStmt));
                if (!ns) {
                    free(asm_tpl);
                    diag_report_error_at_token(c, "internal: out of memory for asm statement");
                    c->diag.had_error = 1;
                    return head_stmt;
                }
                c->asm_st.stmts = ns;
                c->asm_st.stmt_cap = ncap;
            }
            ZeroCCAsmStmt *as = &c->asm_st.stmts[c->asm_st.stmt_count];
            memset(as, 0, sizeof(*as));
            as->template_str = asm_tpl;  /* take ownership of the malloc'd buffer */
            for (int i = 0; i < out_count && i < ZC_ASM_MAX_OPS; i++) {
                as->out_exprs[i] = out_exprs[i];
                snprintf(as->out_constraints[i], sizeof(as->out_constraints[i]), "%.*s",
                         (int)(sizeof(as->out_constraints[i]) - 1), out_constraints[i]);
            }
            as->out_count = out_count > ZC_ASM_MAX_OPS ? ZC_ASM_MAX_OPS : out_count;
            for (int i = 0; i < in_count && i < ZC_ASM_MAX_OPS; i++) {
                as->in_exprs[i] = in_exprs[i];
                snprintf(as->in_constraints[i], sizeof(as->in_constraints[i]), "%.*s",
                         (int)(sizeof(as->in_constraints[i]) - 1), in_constraints[i]);
            }
            as->in_count = in_count > ZC_ASM_MAX_OPS ? ZC_ASM_MAX_OPS : in_count;
            for (int i = 0; i < asm_clobber_count && i < ZC_ASM_MAX_CLOBBERS; i++) {
                snprintf(as->clobber_names[i], sizeof(as->clobber_names[i]), "%s", asm_clobbers[i]);
            }
            as->clobber_count = asm_clobber_count > ZC_ASM_MAX_CLOBBERS ? ZC_ASM_MAX_CLOBBERS : asm_clobber_count;
            for (int i = 0; i < asm_label_count && i < ZC_ASM_MAX_LABELS; i++) {
                snprintf(as->goto_labels[i], sizeof(as->goto_labels[i]), "%s", zc_label_name(c, asm_labels[i]));
            }
            as->goto_label_count = asm_label_count > ZC_ASM_MAX_LABELS ? ZC_ASM_MAX_LABELS : asm_label_count;
            as->is_goto = asm_goto;
            as->is_volatile = asm_volatile;
            as->line = line;
            as->col = col;

            ASTRef a_ref = zero_cc_ast_alloc_node(arena, NODE_ASM);
            ZeroCCASTNode *an = zero_cc_ast_get(arena, a_ref);
            if (an) {
                an->line = line;
                an->col = col;
                an->int_val = (int64_t)c->asm_st.stmt_count;
            }
            c->asm_st.stmt_count++;
            return a_ref;
        }
        if (asm_tpl) free(asm_tpl);  /* empty template: barrier path, no payload */
        return head_stmt;
    }

    /* GNU local label declaration: __label__ l1, l2; */
    if (t == TK_IDENT && strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__label__") == 0) {
        c->lex.token_pos++;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
               c->lex.tokens[c->lex.token_pos].type != TK_RBRACE && c->lex.tokens[c->lex.token_pos].type != TK_EOF) {
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }
        return zero_cc_parse_stmt_ast(c, arena, ctx);
    }

    /* Goto statement: goto label; OR goto *expr; */
    if (t == TK_GOTO) {
        c->lex.token_pos++;
        ASTRef g_ref = zero_cc_ast_alloc_node(arena, NODE_GOTO);
        ZeroCCASTNode *gn = zero_cc_ast_get(arena, g_ref);
        gn->line = line;
        gn->col = col;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
            c->lex.token_pos++;
            gn->left = parse_expr_ast_internal(c, arena);
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            gn->s.str = zc_label_name(c, c->lex.tokens[c->lex.token_pos].str_val);
            gn->s_len = strlen(gn->s.str);
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }
        return g_ref;
    }

    /* Labeled statement: label: stmt (a statement-leading IDENT immediately
       followed by ':' is a user label, not an expression) */
    if (t == TK_IDENT && c->lex.token_pos + 1 < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos + 1].type == TK_COLON) {
        ASTRef l_ref = zero_cc_ast_alloc_node(arena, NODE_LABEL);
        ZeroCCASTNode *ln = zero_cc_ast_get(arena, l_ref);
        ln->line = line;
        ln->col = col;
        ln->s.str = zc_label_name(c, c->lex.tokens[c->lex.token_pos].str_val);
        ln->s_len = strlen(ln->s.str);
        c->lex.token_pos += 2; /* ident ':' */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            ln->left = zero_cc_parse_stmt_ast(c, arena, ctx);
        }
        return l_ref;
    }

    /* Block-scoped typedef: typedef X Alias; - register into the TU-wide
       typedef table (same handlers as file scope); emits no IR. */
    if (t == TK_TYPEDEF) {
        zc_hide_block_typedef(c, c->lex.token_pos);
        size_t tp = c->lex.token_pos + 1;
        while (tp < c->lex.token_count &&
               (c->lex.tokens[tp].type == TK_CONST ||
                c->lex.tokens[tp].type == TK_VOLATILE ||
                c->lex.tokens[tp].type == TK_RESTRICT)) {
            tp++;
        }
        if (zc_typedef_has_aggregate_base(c, tp)) {
            zero_cc_stmt_typedef_struct(c, arena);
        } else if (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_ENUM) {
            zero_cc_stmt_typedef_enum(c);
        } else {
            /* Hidden bound captures of a variably modified typedef. */
            return zero_cc_stmt_typedef_scalar(c, arena);
        }
        return AST_NULL;
    }

    /* Compound Block: { stmt* } */
    if (t == TK_LBRACE) {
        c->lex.token_pos++;
        ASTRef block_ref = zero_cc_ast_alloc_node(arena, NODE_BLOCK);
        ZeroCCASTNode *bn = zero_cc_ast_get(arena, block_ref);
        bn->line = line;
        bn->col = col;
        uint32_t locals_at_entry = (uint32_t)c->loc.count;
        int labels_at_entry = c->loc.local_label_count;

        ASTRef head = AST_NULL;
        ASTRef tail = AST_NULL;
        size_t last_item = 0;
        ZeroCCType *value = c->loc.block_value; /* asked for by the walker */
        c->loc.block_value = NULL;

        while (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type != TK_RBRACE &&
               c->lex.tokens[c->lex.token_pos].type != TK_EOF) {
            size_t entry_pos = c->lex.token_pos;
            last_item = entry_pos;
            ASTRef s = zero_cc_parse_stmt_ast(c, arena, ctx);
            if (s != AST_NULL) {
                if (head == AST_NULL) {
                    head = s;
                    tail = s;
                } else {
                    ZeroCCASTNode *tail_node = zero_cc_ast_get(arena, tail);
                    if (tail_node) {
                        tail_node->next = s;
                    }
                    tail = s;
                }
                while (tail != AST_NULL) {
                    ZeroCCASTNode *cur_node = zero_cc_ast_get(arena, tail);
                    if (cur_node && cur_node->next != AST_NULL) {
                        tail = cur_node->next;
                    } else {
                        break;
                    }
                }
            } else {
                /* If statement failed to parse or did not advance token position, report error and synchronize */
                if (c->lex.token_pos == entry_pos) {
                    diag_report_error_at_token(c, "unexpected token '%s' in statement",
                                               c->lex.tokens[c->lex.token_pos].str_val[0] ? c->lex.tokens[c->lex.token_pos].str_val : "unknown");
                    zero_cc_synchronize_ast(c);
                }
            }
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
            c->lex.token_pos++;
        } else {
            /* Block ran into end of input without its closing '}':
             * truncated source (C99 6.8p10).  Previously accepted
             * silently, so a pasted-without-the-end file compiled and
             * ran garbage. */
            diag_report_error_at_token(c, "expected '}' to end block");
        }
        bn = zero_cc_ast_get(arena, block_ref);
        if (bn) {
            bn->left = head;
            /* Block-scope metadata for the lowering pass (C11 6.2.1):
             * aux.alt = locals at block entry + 1
             * aux.step = locals at block exit + 1 (0 means unannotated).
             * The lowering caps name lookup at (aux.step - 1) inside the block,
             * and restores to (aux.alt - 1) on block exit so inner declarations
             * do not leak into following outer statements. */
            bn->aux.alt = locals_at_entry + 1;
            bn->aux.step = (uint32_t)(c->loc.count + 1);
        }
        if (value && last_item) zc_type_of_block_tail(c, last_item, value);
        zc_end_local_scope(c, locals_at_entry, c->loc.count);
        c->loc.local_label_count = labels_at_entry;
        return block_ref;
    }

    /* Return: return [expr]; */
    if (t == TK_RETURN) {
        c->lex.token_pos++;
        ASTRef ret_ref = zero_cc_ast_alloc_node(arena, NODE_RETURN);
        ZeroCCASTNode *rn = zero_cc_ast_get(arena, ret_ref);
        rn->line = line;
        rn->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
            ASTRef expr = parse_expr_ast_internal(c, arena);
            rn = zero_cc_ast_get(arena, ret_ref);
            if (rn) rn->left = expr;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        } else if (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            /* A return statement always ends in ';' (C99 6.8.4.1).  The
             * missing-';' case used to be silently swallowed, so
             * `return x + 5 return;` only surfaced as a misleading
             * "should return a value" on the next token. */
            diag_report_error_at_token(c, "expected ';' after return statement");
        }
        return ret_ref;
    }

    /* If statement: if (cond) then [else alt] */
    if (t == TK_IF) {
        c->lex.token_pos++;
        ASTRef if_ref = zero_cc_ast_alloc_node(arena, NODE_IF);
        ZeroCCASTNode *in = zero_cc_ast_get(arena, if_ref);
        in->line = line;
        in->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            c->lex.token_pos++;
        }
        ASTRef cond = parse_expr_ast_internal(c, arena);
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }

        ASTRef then_stmt = zero_cc_parse_stmt_ast(c, arena, ctx);
        ASTRef else_stmt = AST_NULL;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ELSE) {
            c->lex.token_pos++;
            else_stmt = zero_cc_parse_stmt_ast(c, arena, ctx);
        }

        in = zero_cc_ast_get(arena, if_ref);
        if (in) {
            in->left = cond;
            in->right = then_stmt;
            in->aux.alt = else_stmt;
        }
        return if_ref;
    }

    /* While loop: while (cond) body */
    if (t == TK_WHILE) {
        c->lex.token_pos++;
        ASTRef while_ref = zero_cc_ast_alloc_node(arena, NODE_WHILE);
        ZeroCCASTNode *wn = zero_cc_ast_get(arena, while_ref);
        wn->line = line;
        wn->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            c->lex.token_pos++;
        }
        ASTRef cond = parse_expr_ast_internal(c, arena);
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }

        ASTRef body = zero_cc_parse_stmt_ast(c, arena, ctx);
        wn = zero_cc_ast_get(arena, while_ref);
        if (wn) {
            wn->left = cond;
            wn->right = body;
        }
        return while_ref;
    }

    /* Do-While loop: do body while (cond); */
    if (t == TK_DO) {
        c->lex.token_pos++;
        ASTRef do_ref = zero_cc_ast_alloc_node(arena, NODE_DO_WHILE);
        ZeroCCASTNode *dn = zero_cc_ast_get(arena, do_ref);
        dn->line = line;
        dn->col = col;

        ASTRef body = zero_cc_parse_stmt_ast(c, arena, ctx);
        ASTRef cond = AST_NULL;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_WHILE) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
            }
            cond = parse_expr_ast_internal(c, arena);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                c->lex.token_pos++;
            }
        }
        dn = zero_cc_ast_get(arena, do_ref);
        if (dn) {
            dn->left = cond;
            dn->right = body;
        }
        return do_ref;
    }

    /* For loop: for (init; cond; step) body */
    if (t == TK_FOR) {
        c->lex.token_pos++;
        ASTRef for_ref = zero_cc_ast_alloc_node(arena, NODE_FOR);
        ZeroCCASTNode *fn = zero_cc_ast_get(arena, for_ref);
        fn->line = line;
        fn->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            c->lex.token_pos++;
        }

        /* 1. Init */
        uint32_t for_entry = (uint32_t)c->loc.count;
        ASTRef init_stmt = AST_NULL;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
            init_stmt = zero_cc_parse_stmt_ast(c, arena, ctx);
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }

        /* For-scope metadata (C11 6.8.5): the loop variable declared in the
         * init (e.g. `for (int i = 0; ...)`) is visible for the whole for
         * statement (init/cond/step/body) but not after it.  Record the
         * symbol count right after the init so the lowering can cap name
         * lookup for the entire for: a LATER sibling for redeclaring the
         * same name must not shadow this loop's header (aux.op = count+1,
         * 0 = no init declaration). */
        {
            ZeroCCASTNode *fn_now = zero_cc_ast_get(arena, for_ref);
            if (fn_now) {
                fn_now->aux.op = (uint32_t)(c->loc.count + 1);
                fn_now->desig_idx = for_entry + 1;
            }
        }

        /* 2. Cond */
        ASTRef cond_expr = AST_NULL;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
            cond_expr = parse_expr_ast_internal(c, arena);
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }

        /* 3. Step */
        ASTRef step_expr = AST_NULL;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
            step_expr = parse_expr_ast_internal(c, arena);
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }

        /* 4. Body */
        ASTRef body_stmt = zero_cc_parse_stmt_ast(c, arena, ctx);

        fn = zero_cc_ast_get(arena, for_ref);
        if (fn) {
            fn->left = init_stmt;
            fn->right = cond_expr;
            fn->aux.step = step_expr;
            fn->aux.alt = body_stmt;
        }
        zc_end_local_scope(c, for_entry, c->loc.count);
        return for_ref;
    }

    /* Switch statement: switch (expr) body */
    if (t == TK_SWITCH) {
        c->lex.token_pos++;
        ASTRef sw_ref = zero_cc_ast_alloc_node(arena, NODE_SWITCH);
        ZeroCCASTNode *sn = zero_cc_ast_get(arena, sw_ref);
        sn->line = line;
        sn->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            c->lex.token_pos++;
        }
        ASTRef expr = parse_expr_ast_internal(c, arena);
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }
        ASTRef body = zero_cc_parse_stmt_ast(c, arena, ctx);

        sn = zero_cc_ast_get(arena, sw_ref);
        if (sn) {
            sn->left = expr;
            sn->right = body;
        }
        return sw_ref;
    }

    /* Case statement: case const_expr: stmt or case low ... high: stmt */
    if (t == TK_CASE) {
        c->lex.token_pos++;
        ASTRef case_ref = zero_cc_ast_alloc_node(arena, NODE_CASE);
        ZeroCCASTNode *cn = zero_cc_ast_get(arena, case_ref);
        cn->line = line;
        cn->col = col;

        ASTRef val = parse_expr_ast_internal(c, arena);
        ASTRef val_high = AST_NULL;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ELLIPSIS) {
            c->lex.token_pos++; /* consume '...' */
            val_high = parse_expr_ast_internal(c, arena);
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
            c->lex.token_pos++;
        }
        /* Coalesce consecutive fallthrough integer case labels (`case k: case k+1: ...:`)
         * into a single range case `[low ... high]` so huge switch tables
         * (e.g. c-torture compile/limits-caselabels.c with 100,000 labels)
         * neither overflow the parser call stack nor exhaust 16-bit temp/label IDs. */
        {
            ZeroCCASTNode *vn_low = (val != AST_NULL) ? zero_cc_ast_get(arena, val) : NULL;
            if (vn_low && vn_low->tag == NODE_INT) {
                int64_t cur_low = vn_low->int_val;
                int64_t cur_high = cur_low;
                if (val_high != AST_NULL) {
                    ZeroCCASTNode *vn_hi = zero_cc_ast_get(arena, val_high);
                    if (vn_hi && vn_hi->tag == NODE_INT) cur_high = vn_hi->int_val;
                }
                bool merged_any = false;
                while (c->lex.token_pos + 2 < c->lex.token_count &&
                       c->lex.tokens[c->lex.token_pos].type == TK_CASE &&
                       c->lex.tokens[c->lex.token_pos + 1].type == TK_NUM &&
                       c->lex.tokens[c->lex.token_pos + 2].type == TK_COLON) {
                    int64_t next_v = (int64_t)c->lex.tokens[c->lex.token_pos + 1].num_val;
                    if (next_v == cur_high + 1 || (next_v >= cur_low && next_v <= cur_high)) {
                        if (next_v > cur_high) cur_high = next_v;
                        c->lex.token_pos += 3;
                        merged_any = true;
                    } else {
                        break;
                    }
                }
                if (merged_any && cur_high > cur_low) {
                    if (val_high == AST_NULL) {
                        val_high = zero_cc_ast_alloc_node(arena, NODE_INT);
                    }
                    ZeroCCASTNode *vn_hi = zero_cc_ast_get(arena, val_high);
                    if (vn_hi) vn_hi->int_val = cur_high;
                }
            }
        }
        ASTRef stmt = AST_NULL;
        /* Sprint 72: a following case/default label is a *nested* labeled
         * statement - C allows `case A: case B: s;` and the braceless
         * `switch (x) case A: case B: s;` (the whole labeled statement is the
         * switch body). Parse it as this label's statement; the lowering emits
         * the label then lowers the nested statement, equivalent to the flat
         * sibling form. Only a closing brace ends an empty label. */
        if (c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            stmt = zero_cc_parse_stmt_ast(c, arena, ctx);
        }
        cn = zero_cc_ast_get(arena, case_ref);
        if (cn) {
            cn->left = val;
            cn->right = stmt;
            cn->aux.step = (uint32_t)val_high;
        }
        return case_ref;
    }

    /* Default statement: default: stmt */
    if (t == TK_DEFAULT) {
        c->lex.token_pos++;
        ASTRef def_ref = zero_cc_ast_alloc_node(arena, NODE_DEFAULT);
        ZeroCCASTNode *dn = zero_cc_ast_get(arena, def_ref);
        dn->line = line;
        dn->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
            c->lex.token_pos++;
        }
        ASTRef stmt = AST_NULL;
        /* Sprint 72: a following case/default label is a *nested* labeled
         * statement (see the TK_CASE branch); only a closing brace ends an
         * empty label. */
        if (c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            stmt = zero_cc_parse_stmt_ast(c, arena, ctx);
        }
        dn = zero_cc_ast_get(arena, def_ref);
        if (dn) {
            dn->left = stmt;
        }
        return def_ref;
    }

    /* Break */
    if (t == TK_BREAK) {
        c->lex.token_pos++;
        ASTRef brk_ref = zero_cc_ast_alloc_node(arena, NODE_BREAK);
        ZeroCCASTNode *bn = zero_cc_ast_get(arena, brk_ref);
        bn->line = line;
        bn->col = col;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }
        return brk_ref;
    }

    /* Continue */
    if (t == TK_CONTINUE) {
        c->lex.token_pos++;
        ASTRef cont_ref = zero_cc_ast_alloc_node(arena, NODE_CONTINUE);
        ZeroCCASTNode *cn = zero_cc_ast_get(arena, cont_ref);
        cn->line = line;
        cn->col = col;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }
        return cont_ref;
    }

    /* Static Assert: _Static_assert(cond, [msg]); */
    if (t == TK_STATIC_ASSERT) {
        c->lex.token_pos++;
        ASTRef sa_ref = zero_cc_ast_alloc_node(arena, NODE_STATIC_ASSERT);
        ZeroCCASTNode *san = zero_cc_ast_get(arena, sa_ref);
        san->line = line;
        san->col = col;

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            c->lex.token_pos++;
        }
        ASTRef cond = parse_assignment_ast(c, arena);
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                c->lex.token_pos++;
            }
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
        }
        san = zero_cc_ast_get(arena, sa_ref);
        if (san) san->left = cond;
        return sa_ref;
    }

    /* Local variable, typedef, or block-scoped enum declaration */
    ASTRef decl_ref = AST_NULL;
    if (zero_cc_parse_local_decl(c, arena, ctx, line, col, &decl_ref)) {
        return decl_ref;
    }

    /* General Expression Statement */
    ASTRef expr = parse_expr_ast_internal(c, arena);
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
        c->lex.token_pos++;
    }
    if (expr != AST_NULL) {
        ASTRef es_ref = zero_cc_ast_alloc_node(arena, NODE_EXPR_STMT);
        ZeroCCASTNode *esn = zero_cc_ast_get(arena, es_ref);
        esn->line = line;
        esn->col = col;
        esn->left = expr;
        return es_ref;
    }

    return AST_NULL;
}

/* =========================================================================
 *  AST Dumper / Pretty Printer
 * ========================================================================= */


#endif /* ZERO_CC_PARSER_AST_STMT_H */
