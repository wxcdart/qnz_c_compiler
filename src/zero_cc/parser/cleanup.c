/* GNU cleanup expansion. The scope state is a persistent stack of declaration
 * refs. Labels record a stack head on the first walk; the second inserts calls
 * for the suffix left by each edge. Siblings iterate, not recurse. */
#include <stdlib.h>
#include <string.h>

#include "zero_cc/parser/cleanup.h"
#include "zero_cc/semantic/decl.h"

/* The preprocessor preserves cleanup(F) as an identifier marker. A calling
 * convention marker may lead a block declaration in the same positions, so it
 * is consumed here too and left for the function declarator to read. */
void zero_cc_parse_cleanup_attr(ZeroCCCompiler *c, const char **out) {
    while (c->lex.token_pos + 1 < c->lex.token_count) {
        size_t pos = c->lex.token_pos;
        ZeroCCToken *tok = &c->lex.tokens[pos];
        int abi = tok->type != TK_IDENT ? 0 : strcmp(tok->str_val, "__zc_ms_abi__") == 0 ? 1
                  : strcmp(tok->str_val, "__zc_sysv_abi__") == 0 ? 2 : 0;
        if (abi) {
            c->pend.ms_abi = abi;
            c->lex.token_pos++;
            continue;
        }
        int pcs = tok->type != TK_IDENT ? 0 : strcmp(tok->str_val, "__zc_pcs_aapcs__") == 0 ? 1
                  : strcmp(tok->str_val, "__zc_pcs_vfp__") == 0 ? 2
                  : strcmp(tok->str_val, "__zc_pcs_bad__") == 0 ? 3 : 0;
        if (pcs) {
            if (pcs == 3) diag_report_warning_at_token(c, "'pcs' attribute ignored");
            else c->pend.a32_pcs = pcs;
            c->lex.token_pos++;
            continue;
        }
        if (tok->type != TK_IDENT || strcmp(tok->str_val, "__zc_cleanup__") != 0) return;
        if (pos + 3 >= c->lex.token_count || c->lex.tokens[pos + 1].type != TK_LPAREN ||
            c->lex.tokens[pos + 2].type != TK_IDENT || c->lex.tokens[pos + 3].type != TK_RPAREN) {
            diag_report_error_at_token(c, "cleanup attribute requires one function identifier");
            c->lex.token_pos++;
            return;
        }
        *out = zero_cc_intern_string(c, c->lex.tokens[pos + 2].str_val);
        c->lex.token_pos += 4;
    }
}

#define ZC_CLEANUP_MAX_DEPTH 512

typedef struct {
    ASTRef prev;
    ASTRef next_label;
    bool seen_decl;
} ZeroCCCleanupPoint;

typedef struct {
    ZeroCCCompiler *c;
    SemContext *sem;
    ZeroCCASTArena *arena;
    ZeroCCCleanupPoint *points;
    ZeroCCType return_type;
    ASTRef labels;
    bool rewrite;
    bool failed;
    bool return_slot;
} ZeroCCCleanup;

typedef struct {
    ASTRef active;
    ASTRef break_to;
    ASTRef continue_to;
    ASTRef switch_from;
    bool in_switch;
    bool in_stmt_expr;
    bool in_loop_header;
} ZeroCCCleanupEdge;

static void zc_cleanup_error(ZeroCCCleanup *p, const ZeroCCASTNode *n, const char *msg) {
    if (!p->failed) {
        diag_report_error(p->sem->diags, n ? n->line : 0, n ? n->col : 0, NULL, "%s", msg);
    }
    p->failed = true;
}

static ASTRef zc_cleanup_new(ZeroCCCleanup *p, ZeroCCASTTag tag, const ZeroCCASTNode *source) {
    ASTRef ref = zero_cc_ast_alloc_node(p->arena, tag);
    ZeroCCASTNode *n = zero_cc_ast_get(p->arena, ref);
    if (!n) {
        zc_cleanup_error(p, source, "out of memory expanding cleanup attribute");
    } else {
        n->line = source->line;
        n->col = source->col;
    }
    return ref;
}

static ASTRef zc_cleanup_ident(ZeroCCCleanup *p, const ZeroCCASTNode *source, const char *name) {
    ASTRef ref = zc_cleanup_new(p, NODE_IDENT, source);
    ZeroCCASTNode *n = zero_cc_ast_get(p->arena, ref);
    if (n) {
        n->s.str = name;
        n->s_len = strlen(name);
    }
    return ref;
}

static ASTRef zc_cleanup_call(ZeroCCCleanup *p, ASTRef decl_ref) {
    ZeroCCASTNode *decl = zero_cc_ast_get(p->arena, decl_ref);
    ASTRef fn = zc_cleanup_ident(p, decl, decl->cleanup_fn);
    ASTRef arg = zc_cleanup_new(p, NODE_CLEANUP_ADDR, decl);
    ASTRef call = zc_cleanup_new(p, NODE_CALL, decl);
    ASTRef stmt = zc_cleanup_new(p, NODE_EXPR_STMT, decl);
    if (p->failed) return AST_NULL;
    zero_cc_ast_get(p->arena, fn)->flags |= NODE_IDENT_CLEANUP_FN;
    zero_cc_ast_get(p->arena, arg)->int_val = decl->aux.step - 1u;
    ZeroCCASTNode *cn = zero_cc_ast_get(p->arena, call);
    cn->left = fn;
    cn->right = arg;
    zero_cc_ast_get(p->arena, stmt)->left = call;
    return stmt;
}

static ASTRef *zc_cleanup_append(ZeroCCCleanup *p, ASTRef *tail, ASTRef from, ASTRef to) {
    for (ASTRef d = from; d != to && !p->failed; d = p->points[d].prev) {
        *tail = zc_cleanup_call(p, d);
        if (!p->failed) tail = &zero_cc_ast_get(p->arena, *tail)->next;
    }
    return tail;
}

static ASTRef zc_cleanup_wrap(ZeroCCCleanup *p, ZeroCCASTNode *n) {
    ASTRef original = zc_cleanup_new(p, (ZeroCCASTTag)n->tag, n);
    if (!original) return AST_NULL;
    ZeroCCASTNode *copy = zero_cc_ast_get(p->arena, original);
    *copy = *n;
    *n = (ZeroCCASTNode){.tag = NODE_BLOCK, .line = copy->line, .col = copy->col, .next = copy->next};
    copy->next = AST_NULL;
    return original;
}

static ASTRef *zc_cleanup_save_return(ZeroCCCleanup *p, ASTRef *tail, ZeroCCASTNode *ret) {
    if (ret->left == AST_NULL) return tail;
    if (p->return_type.tag == TYPE_VOID) {
        ASTRef expr = zc_cleanup_new(p, NODE_EXPR_STMT, ret);
        ZeroCCASTNode *st = zero_cc_ast_get(p->arena, expr);
        if (!st) return tail;
        st->left = ret->left;
        ret->left = AST_NULL;
        *tail = expr;
        return &st->next;
    }
    if (!p->return_slot) {
        if (!zero_cc_add_local(p->c, ZC_CLEANUP_RETURN_NAME, p->return_type)) {
            zc_cleanup_error(p, ret, "out of memory saving return value before cleanup");
            return tail;
        }
        p->return_slot = true;
    }
    ASTRef decl = zc_cleanup_new(p, NODE_DECL, ret);
    ASTRef name = zc_cleanup_ident(p, ret, ZC_CLEANUP_RETURN_NAME);
    if (p->failed) return tail;
    ZeroCCASTNode *tmp = zero_cc_ast_get(p->arena, decl);
    tmp->s.str = ZC_CLEANUP_RETURN_NAME;
    tmp->s_len = sizeof(ZC_CLEANUP_RETURN_NAME) - 1;
    tmp->left = ret->left;
    decl_node_set_type(p->sem, tmp, p->sem->current_fn_ret_type);
    ret->left = name;
    *tail = decl;
    return &tmp->next;
}

static void zc_cleanup_exit(ZeroCCCleanup *p, ZeroCCASTNode *n, ASTRef from, ASTRef to) {
    if (!p->rewrite || from == to || p->failed) return;
    ASTRef original = zc_cleanup_wrap(p, n);
    if (!original) return;
    ZeroCCASTNode *copy = zero_cc_ast_get(p->arena, original);
    ASTRef *tail = &n->left;
    if (copy->tag == NODE_RETURN) tail = zc_cleanup_save_return(p, tail, copy);
    tail = zc_cleanup_append(p, tail, from, to);
    *tail = original;
}

static ASTRef zc_cleanup_visit(ZeroCCCleanup *p, ASTRef ref, ZeroCCCleanupEdge edge, unsigned depth);

static ASTRef zc_cleanup_list(ZeroCCCleanup *p, ASTRef *head, ZeroCCCleanupEdge edge,
                              unsigned depth, bool close_scope) {
    ASTRef active = edge.active;
    while (*head && !p->failed) {
        ZeroCCASTNode *n = zero_cc_ast_get(p->arena, *head);
        if (!n) break;
        edge.active = zc_cleanup_visit(p, *head, edge, depth);
        head = &n->next;
    }
    if (close_scope && p->rewrite && !p->failed) zc_cleanup_append(p, head, edge.active, active);
    return edge.active;
}

static void zc_cleanup_goto(ZeroCCCleanup *p, ZeroCCASTNode *n, ZeroCCCleanupEdge edge) {
    if (n->left != AST_NULL) {
        zc_cleanup_error(p, n, "computed goto is not supported in a function with cleanup locals");
        return;
    }
    if (!p->rewrite || !n->s.str) return;
    ASTRef to = AST_NULL;
    ASTRef ref = p->labels;
    while (ref) {
        ZeroCCASTNode *label = zero_cc_ast_get(p->arena, ref);
        if (strcmp(n->s.str, label->s.str) == 0) {
            to = p->points[ref].prev;
            break;
        }
        ref = p->points[ref].next_label;
    }
    if (!ref) {
        /* Semantic analysis diagnoses unknown labels. Nonlocal goto is
         * intentionally not supported in a function with cleanup locals. */
        zc_cleanup_error(p, n, "goto in a function with cleanup locals must target a local label");
        return;
    }
    ASTRef d = edge.active;
    while (d && d != to) d = p->points[d].prev;
    if (d != to) {
        zc_cleanup_error(p, n, "goto enters the lifetime of a cleanup local");
        return;
    }
    zc_cleanup_exit(p, n, edge.active, to);
}

static ASTRef zc_cleanup_visit(ZeroCCCleanup *p, ASTRef ref, ZeroCCCleanupEdge edge, unsigned depth) {
    ZeroCCASTNode *n = zero_cc_ast_get(p->arena, ref);
    if (!n || p->failed) return edge.active;
    if (depth++ >= ZC_CLEANUP_MAX_DEPTH) {
        zc_cleanup_error(p, n, "cleanup scope analysis exceeded its nesting limit");
        return edge.active;
    }
    switch (n->tag) {
    case NODE_BLOCK:
        zc_cleanup_list(p, &n->left, edge, depth, true);
        break;
    case NODE_STMT_EXPR: {
        edge.in_stmt_expr = true;
        zc_cleanup_visit(p, n->left, edge, depth);
        break;
    }
    case NODE_DECL:
        zc_cleanup_list(p, &n->left, edge, depth, false);
        if (n->flags & NODE_DECL_HAS_BOUND) {
            zc_cleanup_visit(p, n->right, edge, depth);
        }
        if (n->cleanup_fn) {
            if (edge.in_stmt_expr) zc_cleanup_error(p, n, "cleanup declarations in statement expressions are not supported");
            if (!n->aux.step || n->aux.step > p->c->loc.count) {
                zc_cleanup_error(p, n, "cleanup attribute must name a local object");
                break;
            }
            p->c->loc.syms[n->aux.step - 1].addr_taken = true;
            p->points[ref].prev = edge.active;
            p->points[ref].seen_decl = true;
            return ref;
        }
        break;
    case NODE_FOR: {
        ASTRef before = edge.active;
        ZeroCCCleanupEdge header = edge;
        header.in_loop_header = true;
        edge.active = zc_cleanup_list(p, &n->left, header, depth, false);
        header.active = edge.active;
        zc_cleanup_visit(p, n->right, header, depth);
        zc_cleanup_visit(p, (ASTRef)n->aux.step, header, depth);
        edge.break_to = edge.continue_to = edge.active;
        zc_cleanup_visit(p, (ASTRef)n->aux.alt, edge, depth);
        if (p->rewrite && !p->failed && edge.active != before) {
            ASTRef loop = zc_cleanup_wrap(p, n);
            if (!loop) break;
            n->left = loop;
            zc_cleanup_append(p, &zero_cc_ast_get(p->arena, loop)->next, edge.active, before);
        }
        return before;
    }
    case NODE_WHILE:
    case NODE_DO_WHILE: {
        ZeroCCCleanupEdge header = edge;
        header.in_loop_header = true;
        zc_cleanup_visit(p, n->left, header, depth);
        edge.break_to = edge.continue_to = edge.active;
        zc_cleanup_visit(p, n->right, edge, depth);
        break;
    }
    case NODE_SWITCH:
        zc_cleanup_visit(p, n->left, edge, depth);
        edge.break_to = edge.switch_from = edge.active;
        edge.in_switch = true;
        zc_cleanup_visit(p, n->right, edge, depth);
        break;
    case NODE_CASE:
    case NODE_DEFAULT:
        if (edge.in_switch && edge.active != edge.switch_from) {
            zc_cleanup_error(p, n, "switch label enters the lifetime of a cleanup local");
        }
        return zc_cleanup_visit(p, n->tag == NODE_CASE ? n->right : n->left, edge, depth);
    case NODE_LABEL:
        if (!p->rewrite) {
            p->points[ref] = (ZeroCCCleanupPoint){.prev = edge.active, .next_label = p->labels};
            p->labels = ref;
        }
        return zc_cleanup_visit(p, n->left, edge, depth);
    case NODE_GOTO:
        zc_cleanup_goto(p, n, edge);
        break;
    case NODE_RETURN:
        zc_cleanup_visit(p, n->left, edge, depth);
        zc_cleanup_exit(p, n, edge.active, AST_NULL);
        break;
    case NODE_BREAK:
    case NODE_CONTINUE:
        if (edge.in_loop_header) {
            zc_cleanup_error(p, n, "loop header jumps are not supported in functions with cleanup locals");
        } else {
            zc_cleanup_exit(p, n, edge.active, n->tag == NODE_BREAK ? edge.break_to : edge.continue_to);
        }
        break;
    case NODE_ASM: {
        if ((size_t)n->int_val >= p->c->asm_st.stmt_count) break;
        ZeroCCAsmStmt *as = &p->c->asm_st.stmts[n->int_val];
        if (as->is_goto) zc_cleanup_error(p, n, "asm goto is not supported in a function with cleanup locals");
        for (int i = 0; i < as->out_count; i++) zc_cleanup_visit(p, as->out_exprs[i], edge, depth);
        for (int i = 0; i < as->in_count; i++) zc_cleanup_visit(p, as->in_exprs[i], edge, depth);
        break;
    }
    case NODE_VLA_DIM_SLOT:
        break; /* left references a different arena */
    default:
        zc_cleanup_list(p, &n->left, edge, depth, false);
        zc_cleanup_list(p, &n->right, edge, depth, false);
        if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
            zc_cleanup_visit(p, (ASTRef)n->aux.alt, edge, depth);
        }
        break;
    }
    return edge.active;
}

bool zero_cc_expand_cleanups(ZeroCCCompiler *c, SemContext *sem, ASTRef body,
                             ZeroCCType return_type, bool has_nested) {
    ZeroCCASTArena *arena = sem->ast_arena;
    ZeroCCASTNode *first = zero_cc_ast_get(arena, arena->first_cleanup_decl);
    if (!first) return true;
    const size_t original_count = arena->count;
    ZeroCCCleanup p = {.c = c, .sem = sem, .arena = arena, .return_type = return_type};
    if (has_nested) {
        zc_cleanup_error(&p, first, "cleanup locals are not supported with GNU nested functions");
        return false;
    }
    p.points = calloc(original_count, sizeof(*p.points));
    if (!p.points) {
        zc_cleanup_error(&p, first, "out of memory analyzing cleanup declarations");
        return false;
    }
    ZeroCCCleanupEdge root = {0};
    zc_cleanup_visit(&p, body, root, 0);
    for (size_t i = 1; i < original_count && !p.failed; i++) {
        ZeroCCASTNode *n = zero_cc_ast_get(arena, (ASTRef)i);
        if (n->tag == NODE_DECL && n->cleanup_fn && !p.points[i].seen_decl) {
            zc_cleanup_error(&p, n, "unsupported cleanup declaration position");
        }
    }
    if (!p.failed) {
        p.rewrite = true;
        zc_cleanup_visit(&p, body, root, 0);
    }
    free(p.points);
    return !p.failed;
}
