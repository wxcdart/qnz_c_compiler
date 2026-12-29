/* Local GNU label declarations and their per-frame label-value slots. */

#include <stdio.h>
#include <string.h>

#include "zero_cc/types/types.h"
#include "zero_cc/parser/decl_local.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/types/type_info.h"

/* User labels resolve by name across a whole function, so each `__label__`
 * declaration gets a name no identifier can spell. */
static const char *zc_declare_local_label(ZeroCCCompiler *c, const char *name) {
    int n = c->loc.local_label_count;
    if (n >= (int)(sizeof(c->loc.local_labels) / sizeof(c->loc.local_labels[0]))) {
        diag_report_error_at_token(c, "too many nested '__label__' declarations");
        return name;
    }
    char buf[96];
    snprintf(buf, sizeof(buf), "%.63s.%u", name, ++c->loc.local_label_serial);
    c->loc.local_labels[n].name = zero_cc_intern_string(c, name);
    c->loc.local_labels[n].unique = zero_cc_intern_string(c, buf);
    c->loc.local_label_count = n + 1;
    return c->loc.local_labels[n].unique;
}

const char *zc_label_name(ZeroCCCompiler *c, const char *name) {
    for (int i = c->loc.local_label_count - 1; i >= 0; i--) {
        if (strcmp(c->loc.local_labels[i].name, name) == 0) return c->loc.local_labels[i].unique;
    }
    return zero_cc_intern_string(c, name);
}

void zc_save_local_labels(ZeroCCCompiler *c, ZeroCCFunction *nf) {
    int n = c->loc.local_label_count;
    if (n == 0) return;
    size_t bytes = (size_t)n * sizeof(c->loc.local_labels[0]);
    nf->enclosing_labels = arena_alloc(zero_cc_get_fn_arena(c), bytes);
    if (!nf->enclosing_labels) return;
    memcpy(nf->enclosing_labels, c->loc.local_labels, bytes);
    nf->enclosing_label_count = n;
}

void zc_restore_local_labels(ZeroCCCompiler *c, const ZeroCCFunction *nf) {
    c->loc.local_label_count = nf->enclosing_label_count;
    if (nf->enclosing_label_count > 0)
        memcpy(c->loc.local_labels, nf->enclosing_labels,
               (size_t)nf->enclosing_label_count * sizeof(c->loc.local_labels[0]));
}

bool zero_cc_parse_local_labels(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                SemContext *ctx, uint32_t line, uint32_t col, ASTRef *out_ref) {
    c->lex.token_pos++; /* __label__ */
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
        diag_report_error_at_token(c, "expected identifier after '__label__'");
        return true;
    }
    /* C23 6.7.11 / GNU: `__label__ a, b;` is a declarator LIST - each
     * name gets its own label-value local + NODE_DECL, chained via
     * ->next like the ordinary multi-declarator path (the statement
     * lowering walks the chain). */
    ZeroCCType lt = zero_cc_type_int64();
    ASTRef head_ref = AST_NULL;
    ASTRef prev_ref = AST_NULL;
    for (;;) {
        const char *lname = zc_declare_local_label(c, c->lex.tokens[c->lex.token_pos].str_val);
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
            c->lex.token_pos++;
            if (c->lex.token_pos >= c->lex.token_count ||
                c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                diag_report_error_at_token(c,
                    "expected identifier after ',' in '__label__' declaration");
                while (c->lex.token_pos < c->lex.token_count &&
                       c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
                *out_ref = AST_NULL;
                return true;
            }
            continue;
        }
        if (c->lex.token_pos >= c->lex.token_count ||
            c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
            diag_report_error_at_token(c, "expected ';' after '__label__' declaration");
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
            *out_ref = AST_NULL;
            return true;
        }
        c->lex.token_pos++; /* ; */
        ZeroCCSym *sym = zero_cc_add_local(c, lname, lt);
        if (!sym) {
            diag_report_error_at_token(c, "out of memory allocating local variable '%s'", lname);
            *out_ref = AST_NULL;
            return true;
        }
        sym->is_label_value = true;
        ASTRef decl_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
        ZeroCCASTNode *dn = zero_cc_ast_get(arena, decl_ref);
        dn->line = line;
        dn->col = col;
        dn->s.str = zero_cc_intern_string(c, lname);
        dn->s_len = strlen(dn->s.str);
        dn->aux.step = (uint32_t)((size_t)(sym - c->loc.syms)) + 1;
        decl_node_set_type(ctx, dn, zero_cc_type_to_typeinfo(ctx->perm_arena, lt));
        if (head_ref == AST_NULL) {
            head_ref = decl_ref;
        } else {
            zero_cc_ast_get(arena, prev_ref)->next = decl_ref;
        }
        prev_ref = decl_ref;
        break; /* the list is complete (';' consumed) */
    }
    *out_ref = head_ref;
    return true;
}
