#include "zero_cc/semantic/visitor.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "zero_cc/semantic/stmt.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/semantic/expr.h"
#include "zero_cc/types/types.h"
#include "zero_cc/types/type_info.h"

static bool zc_cleanup_param_compatible(TypeInfo *param, TypeInfo *object) {
    if (!type_is_pointer(param) || !param->details.pointer.base) return false;
    TypeInfo *base = param->details.pointer.base;
    uint32_t cv = TYPE_MOD_CONST | TYPE_MOD_VOLATILE;
    if ((object->modifiers & cv) & ~base->modifiers) return false;
    return type_is_void(base) || (type_equal(base, object) && type_size(base) == type_size(object));
}

bool sem_context_init(SemContext *ctx, Arena *perm, Arena *tmp, DiagBuf *diags, ZeroCCASTArena *ast_arena, struct ZeroCCCompiler *compiler) {
    if (!ctx || !perm || !tmp || !diags) return false;
    ctx->perm_arena = perm;
    ctx->tmp_arena = tmp;
    ctx->diags = diags;
    ctx->current_scope = NULL;
    ctx->current_fn_ret_type = NULL;
    ctx->in_loop = false;
    ctx->in_switch = false;
    ctx->ast_arena = ast_arena;
    ctx->compiler = compiler;
    ctx->label_count = 0;
    ctx->ancestor_label_count = 0; /* callers keep SemContext on the stack: was read uninitialised */
    ctx->label_cap = 0;
    ctx->labels = NULL;

    /* Enter global scope */
    if (!scope_enter(&ctx->current_scope, ctx->perm_arena)) {
        return false;
    }

    /* Add thread-local variables to global scope */
    if (compiler) {
        for (size_t i = 0; i < compiler->thread_local_count; i++) {
            const char *name = compiler->thread_locals[i].name;
            ZeroCCType *ty = &compiler->thread_locals[i].type;
            TypeInfo *ti = zero_cc_type_to_typeinfo(perm, *ty);
            if (ti) {
                Symbol *sym = scope_put_symbol(ctx->current_scope, name, SYMBOL_VAR, ti);
                if (sym) {
                    sym->flags |= (1 << 0); /* Mark as TLS */
                }
            }
        }
    }

    return true;
}

void sem_context_destroy(SemContext *ctx) {
    if (!ctx) return;
    while (ctx->current_scope) {
        scope_leave(&ctx->current_scope);
    }
}

/* ---------------- user labels (C99 6.8.4.3) ---------------- */

void sem_reset_labels(SemContext *ctx) {
    if (ctx) ctx->label_count = 0;
}

static void sem_register_label(SemContext *ctx, const char *name, size_t len) {
    if (!ctx || !name) return;
    if (len == 0) len = strlen(name);
    if (ctx->label_count >= ctx->label_cap) {
        size_t newcap = ctx->label_cap ? ctx->label_cap * 2 : 16;
        char **newlabels = (char **)arena_alloc(ctx->tmp_arena, newcap * sizeof(char *));
        if (!newlabels) return;
        /* Carry over the existing entries - dropping them left the grown
         * table full of NULLs and sem_find_label segfaulted on the first
         * strlen (c-torture compile/jmp.c: a chain of >= 9 labels). */
        for (size_t i = 0; i < ctx->label_count; i++) newlabels[i] = ctx->labels[i];
        ctx->labels = newlabels;
        ctx->label_cap = newcap;
    }
    char *copy = (char *)arena_alloc(ctx->tmp_arena, len + 1);
    if (!copy) return;
    memcpy(copy, name, len);
    copy[len] = '\0';
    ctx->labels[ctx->label_count++] = copy;
}

bool sem_find_label(SemContext *ctx, const char *name, size_t len) {
    if (!ctx || !name) return false;
    if (len == 0) len = strlen(name);
    for (size_t i = 0; i < ctx->label_count; i++) {
        if (!ctx->labels[i]) continue;
        size_t l = strlen(ctx->labels[i]);
        if (l == len && memcmp(ctx->labels[i], name, len) == 0) return true;
    }
    return false;
}

/* Sprint 99: GNU `__label__ x;` declares a local of label-value type;
 * `goto x;` / `&&x` use the label named x. The variable lives in the
 * CURRENT function's local table (reset per function, so a nested body
 * analysis only sees the nested fn's own locals). */
static bool sem_is_label_value_var(SemContext *ctx, const char *name) {
    if (!ctx || !name || !ctx->compiler) return false;
    ZeroCCSym *s = zero_cc_find_local(ctx->compiler, name);
    return s != NULL && s->is_label_value;
}

/* `&&X` visibility: a label defined in the current function, a __label__
 * variable of the current function, or a label of any ANCESTOR function
 * (a nested function may take the address of an enclosing function's
 * label - c-torture 920415-1: `void *x(){ return &&l; }` with `l:` in
 * the enclosing function). */
static bool sem_label_addr_visible(SemContext *ctx, const char *name, size_t len) {
    if (sem_find_label(ctx, name, len) || sem_is_label_value_var(ctx, name)) return true;
    if (!name) return false;
    if (len == 0) len = strlen(name);
    for (int i = 0; i < ctx->ancestor_label_count; i++) {
        size_t l = strlen(ctx->ancestor_labels[i]);
        if (l == len && memcmp(ctx->ancestor_labels[i], name, len) == 0) return true;
    }
    return false;
}

/* `goto X` visibility: same as &&X, plus labels of any ANCESTOR
 * function (nonlocal goto - the nested fn restores the ancestor's frame
 * at the jump, see OP_NONLOCAL_GOTO). */
static bool sem_goto_label_visible(SemContext *ctx, const char *name, size_t len) {
    if (sem_label_addr_visible(ctx, name, len)) return true;
    if (!name) return false;
    if (len == 0) len = strlen(name);
    for (int i = 0; i < ctx->ancestor_label_count; i++) {
        size_t l = strlen(ctx->ancestor_labels[i]);
        if (l == len && memcmp(ctx->ancestor_labels[i], name, len) == 0) return true;
    }
    return false;
}

static void sem_collect_labels_impl(SemContext *ctx, ASTRef ref, int depth) {
    if (!ctx || !ctx->ast_arena || ref == AST_NULL || depth > 128) return;
    /* Walk the sibling chain iteratively: a block of N statements is a
     * next-linked list, and recursing per statement would blow the depth
     * guard on large bodies (c-torture compile/20001226-1: 4096 statements
     * - the labels at the tail were never collected and every goto to them
     * REJECTed as "label used but not defined").  Only the tree depth
     * (left/right/aux nesting) counts against the guard. */
    ASTRef cur = ref;
    while (ctx && ctx->ast_arena && cur != AST_NULL && depth <= 128) {
        ZeroCCASTNode *n = zero_cc_ast_get(ctx->ast_arena, cur);
        if (!n) break;
        if (n->tag == NODE_LABEL) {
            sem_register_label(ctx, n->s.str, n->s_len);
        }
        /* Tag-aware child edges: aux.step/aux.alt only exist on NODE_FOR
         * (step, body) and NODE_IF / NODE_TERNARY (else).  On every other
         * tag they alias s.str / int_val in the payload union — following
         * them walks garbage thin-pointers (the label/goto name length ends
         * up in aux.step). */
        /* NODE_VLA_DIM_SLOT.left is a TU-arena dim-expression ref (see
         * parser/vla_struct.h), not a node of this arena: following it
         * walked an unrelated chain, and where that chain looped back
         * the walk branched exponentially up to the depth guard (a
         * packed VLA struct made the -O0 compile of
         * test/jit/vla_struct_members.c run for minutes). */
        if (n->tag != NODE_VLA_DIM_SLOT) {
            if (n->left != AST_NULL) sem_collect_labels_impl(ctx, n->left, depth + 1);
            if (n->right != AST_NULL) sem_collect_labels_impl(ctx, n->right, depth + 1);
        }
        if (n->tag == NODE_FOR) {
            if (n->aux.step != AST_NULL) sem_collect_labels_impl(ctx, n->aux.step, depth + 1);
            if (n->aux.alt != AST_NULL) sem_collect_labels_impl(ctx, n->aux.alt, depth + 1);
        } else if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
            if (n->aux.alt != AST_NULL) sem_collect_labels_impl(ctx, n->aux.alt, depth + 1);
        }
        cur = n->next;
    }
}

void sem_collect_labels(SemContext *ctx, ASTRef root) {
    if (ctx) sem_reset_labels(ctx);
    sem_collect_labels_impl(ctx, root, 0);
}

void sem_node_error(SemContext *ctx, const ZeroCCASTNode *node, const char *fmt, ...) {
    if (!ctx || !ctx->diags) return;
    uint32_t line = node ? node->line : 0;
    uint32_t col = node ? node->col : 0;

    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    diag_report(ctx->diags, line, col, "%s", buf);
}

TypeInfo *node_type(SemContext *ctx, const ZeroCCASTNode *node) {
    if (!ctx || !node || node->aux.extra == 0) return NULL;
    /* Since index 0 is used as sentinel for unset, actual arena offset is (extra - 1) */
    size_t offset = (size_t)(node->aux.extra - 1);
    return (TypeInfo *)arena_index_to_ptr(ctx->perm_arena, offset);
}

void node_set_type(SemContext *ctx, ZeroCCASTNode *node, TypeInfo *type) {
    if (!ctx || !node || !type) return;
    size_t offset = arena_index_of(ctx->perm_arena, type);
    if (offset == (size_t)-1) return;
    node->aux.extra = (uint32_t)(offset + 1);
}

ZeroCCASTNode *sem_get_node(SemContext *ctx, ASTRef ref) {
    if (!ctx || !ctx->ast_arena || ref == AST_NULL) return NULL;
    return zero_cc_ast_get(ctx->ast_arena, ref);
}

/* A floating value flowing into an integer object is converted as if by a
 * cast, so lowering has one conversion path for every destination. */
ASTRef sem_convert_fp_to_int(SemContext *ctx, ASTRef ref, TypeInfo *src, TypeInfo *dst) {
    if (ref == AST_NULL || !src || !dst || !type_is_floating(src) || !type_is_integer(dst) ||
        dst->kind == TYPE_KIND_BOOL) /* != 0.0, which lowering already does */
        return ref;
    ASTRef cast = zero_cc_ast_alloc_node(ctx->ast_arena, NODE_CAST);
    ZeroCCASTNode *node = zero_cc_ast_get(ctx->ast_arena, cast);
    ZeroCCASTNode *value = zero_cc_ast_get(ctx->ast_arena, ref);
    node->left = ref;
    node->line = value->line;
    node->col = value->col;
    node->next = value->next;
    value->next = AST_NULL;
    node_set_type(ctx, node, dst);
    return cast;
}

TypeInfo *sem_analyze_ref(SemContext *ctx, ASTRef ref) {
    ZeroCCASTNode *n = sem_get_node(ctx, ref);
    if (!n) return NULL;
    return sem_analyze_node(ctx, n);
}

bool sem_implicit_fn_decl(SemContext *ctx, uint32_t line, uint32_t col, const char *name) {
    if (!ctx || !ctx->diags || !ctx->current_scope || !name || !*name) return false;
    if (scope_lookup(ctx->current_scope, name)) return false;
    /* Names the NODE_IDENT handler resolves as compiler builtins must not
     * be shadowed by an implicit `int name(...)` declaration (the implicit
     * symbol wins scope lookup and the special typing is lost - e.g. the
     * GNU complex extractors `__real__`/`__imag__` or `__builtin_conjf`). */
    if (strncmp(name, "__builtin_", 10) == 0 || strncmp(name, "__sync_", 7) == 0 ||
        strncmp(name, "__atomic_", 9) == 0 || strncmp(name, "__zerocc_", 9) == 0) {
        return false;
    }
    if (strcmp(name, "__alignof__") == 0 || strcmp(name, "_Alignof") == 0 ||
        strcmp(name, "__real__") == 0 || strcmp(name, "__real") == 0 ||
        strcmp(name, "__imag__") == 0 || strcmp(name, "__imag") == 0 ||
        strcmp(name, "__func__") == 0 || strcmp(name, "__PRETTY_FUNCTION__") == 0 ||
        strcmp(name, "__FUNCTION__") == 0 ||
        strcmp(name, "alloca") == 0) {
        return false;
    }
    /* Sprint 980: names the bundled virtual headers deliberately exclude
     * (tools/verify/header_coverage.py EXCLUSIONS is the registry; the
     * coverage gate checks this table against it). An implicit declaration
     * would silently bind the host libc symbol with an int(...) guess, so
     * reject the call at compile time instead of warning. A user-supplied
     * declaration (real header, own prototype) is found by scope lookup
     * above and never reaches here. */
    static const struct { const char *name; const char *header; }
    virtual_header_exclusions[] = {
        {"isalnum_l", "ctype.h"}, {"isalpha_l", "ctype.h"},
        {"isblank_l", "ctype.h"}, {"iscntrl_l", "ctype.h"},
        {"isdigit_l", "ctype.h"}, {"isgraph_l", "ctype.h"},
        {"islower_l", "ctype.h"}, {"isprint_l", "ctype.h"},
        {"ispunct_l", "ctype.h"}, {"isspace_l", "ctype.h"},
        {"isupper_l", "ctype.h"}, {"isxdigit_l", "ctype.h"},
        {"tolower_l", "ctype.h"}, {"toupper_l", "ctype.h"},
        {"toascii", "ctype.h"},
        {"dlinfo", "dlfcn.h"},
        {"mtx_timedlock", "threads.h"}, {"tss_create", "threads.h"},
        {"tss_delete", "threads.h"}, {"tss_get", "threads.h"},
        {"tss_set", "threads.h"},
    };
    for (size_t i = 0; i < sizeof(virtual_header_exclusions) /
                               sizeof(virtual_header_exclusions[0]); i++) {
        if (strcmp(name, virtual_header_exclusions[i].name) == 0) {
            diag_report_error(ctx->diags, line, col, NULL,
                              "'%s' is not provided by the bundled <%s> "
                              "(virtual-header exclusion); implicit "
                              "declaration would silently bind the host "
                              "libc symbol",
                              name, virtual_header_exclusions[i].header);
            return false;
        }
    }
    /* Intel vector intrinsics (_mm_*, _mm256_*, _mm512_*) return vectors or
     * masks, so the gnu89 implicit-int fallback is never right: the call would
     * link against a nonexistent function or read garbage from eax. Reject it
     * instead of warning (the name is an intrinsic the headers do not define). */
    if (strncmp(name, "_mm_", 4) == 0 || strncmp(name, "_mm256_", 7) == 0 ||
        strncmp(name, "_mm512_", 7) == 0) {
        diag_report_error(ctx->diags, line, col, NULL,
                          "call to undeclared intrinsic '%s' (not provided by the bundled intrinsics headers)",
                          name);
        return false;
    }
    /* Did-you-mean against the visible scope BEFORE inserting the implicit
     * symbol (otherwise the name matches itself at distance 0). */
    const char *names[1024];
    size_t n = scope_chain_names(ctx->current_scope, names, 1024);
    const char *sugg = diag_best_match(name, strlen(name), names, n);
    TypeInfo *fn_t = type_function(ctx->perm_arena, type_int(ctx->perm_arena), NULL, 0, false);
    Symbol *imp = scope_put_symbol(ctx->current_scope, name, SYMBOL_FUNC, fn_t);
    if (!imp) return false;
    imp->node = NULL;
    if (sugg) {
        diag_report_warning(ctx->diags, line, col, NULL,
                            "implicit declaration of function '%s' (gnu89); did you mean '%s'?",
                            name, sugg);
    } else {
        diag_report_warning(ctx->diags, line, col, NULL,
                            "implicit declaration of function '%s' (gnu89)", name);
    }
    return true;
}

void sem_walk_node(SemContext *ctx, ZeroCCASTNode *node) {
    (void)sem_analyze_node(ctx, node);
}

TypeInfo *sem_analyze_node(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    TypeInfo *res = NULL;

    switch (node->tag) {
        /* Literals & Primary */
        case NODE_INT: {
            /* C99 6.4.4.1: the literal's type follows its suffix/value
             * (0x12345678ABCDEF0LLU is unsigned long long, not int) — this
             * drives usual-arithmetic-conversion widths for the whole
             * enclosing expression. */
            TypeInfo *el;
            if (node->flags & 32u) {
                if (node->int_val >= INT32_MIN && node->int_val <= INT32_MAX) {
                    el = type_int(ctx->perm_arena);
                } else if (node->int_val > INT32_MAX && node->int_val <= INT64_C(0xFFFFFFFF)) {
                    el = type_uint(ctx->perm_arena);
                } else {
                    el = type_long(ctx->perm_arena);
                }
            } else {
                el = type_int_literal(ctx->perm_arena,
                                      (uint8_t)(node->flags & 7u), node->int_val);
            }
            if (node->flags & 8u) {
                res = type_new(ctx->perm_arena);
                if (res) {
                    res->kind = TYPE_KIND_COMPLEX;
                    res->details.array.base = el;
                    res->details.array.count = 2;
                }
            } else {
                res = el;
            }
            break;
        }
        case NODE_FLOAT: {
            uint8_t vsuf = (uint8_t)(node->flags & 0xFF);
            uint8_t vdw = (uint8_t)((node->flags >> 8) & 3);
            if (vdw) {
                /* C23 decimal literal: see semantic/expr.c. */
                res = vdw == 1 ? type_float(ctx->perm_arena) : type_double(ctx->perm_arena);
                if (res) {
                    res->is_decimal = true;
                    res->dec_width = vdw == 1 ? 32 : vdw == 2 ? 64 : 128;
                }
            } else if (vsuf & 8) {
                /* Sprint 1430: Qi / f128i is _Complex _Float128
                 * (mirror of semantic/expr.c). */
                bool quad_el = (vsuf & 128) || ((vsuf & 32) && !(vsuf & 1));
                TypeInfo *el = (vsuf & 1) && !quad_el ? type_float(ctx->perm_arena) :
                                            type_double(ctx->perm_arena);
                if (el && quad_el) el->is_float128 = true;
                else if (el && (vsuf & 2) && !zc_long_double_is_double(ctx->compiler))
                    el->is_long_double = true; /* 734: 1.0iL is _Complex long double */
                res = type_new(ctx->perm_arena);
                if (res) {
                    res->kind = TYPE_KIND_COMPLEX;
                    res->details.array.base = el;
                    res->details.array.count = 2;
                }
            } else if (vsuf & 32 && !(vsuf & 1)) {
                /* __float128 literal via Q/q suffix (GCC extension): the
                 * 16-byte __float128 object model (value in the low 8 bytes).
                 * Bit 5 (0x20) is set by the lexer for `6.0Q`/`6.0q`;
                 * bit 0 (0x01) would indicate _Float32 (`1.0f32`), which is
                 * handled by the vsuf & 1 branch below. */
                res = type_double(ctx->perm_arena);
                if (res) res->is_float128 = true;
            } else if (vsuf & 128) {
                res = type_double(ctx->perm_arena);
                if (res) res->is_float128 = true;
            } else if (vsuf & 64) {
                res = type_double(ctx->perm_arena);
            } else if (vsuf & 4) {
                res = type_ushort(ctx->perm_arena);
                if (res) res->is_bf16 = true;
            } else if (vsuf & 16) {
                res = type_ushort(ctx->perm_arena);
                if (res) res->is_half = true;
            } else if (vsuf & 1) {
                res = type_float(ctx->perm_arena);
                if ((vsuf & 32) && res) res->is_float32 = true;
            } else {
                res = type_double(ctx->perm_arena);
                /* Internal arithmetic stays double-width, but an l/L
                 * literal needs the same ABI type as a declared long double. */
                if (res && (vsuf & 2) && !zc_long_double_is_double(ctx->compiler)) {
                    res->is_long_double = true;
                }
            }
            break;
        }
        case NODE_STRING: {
            TypeInfo *char_t = (node->flags & NODE_STRING_UTF16) ? type_ushort(ctx->perm_arena) :
                (node->flags & NODE_FLAG_WIDE) ?
                (node->flags & NODE_STRING_UNSIGNED ? type_uint(ctx->perm_arena) : type_int(ctx->perm_arena)) : type_plain_char(ctx->perm_arena, zc_plain_char_unsigned(ctx->compiler));
            res = type_pointer_to(ctx->perm_arena, char_t);
            break;
        }
        case NODE_BOOL: {
            res = type_bool(ctx->perm_arena);
            break;
        }
        case NODE_NULLPTR: {
            TypeInfo *v = type_void(ctx->perm_arena);
            res = type_pointer_to(ctx->perm_arena, v);
            break;
        }
        case NODE_CLEANUP_ADDR: {
            size_t slot = (size_t)node->int_val;
            if (slot < ctx->compiler->loc.count) {
                TypeInfo *obj = zero_cc_type_to_typeinfo(ctx->perm_arena, ctx->compiler->loc.syms[slot].type);
                res = type_pointer_to(ctx->perm_arena, obj);
            }
            break;
        }
        case NODE_IDENT: {
            const char *ident_name = node->s.str;
            if (ident_name) {
                Symbol *sym = scope_lookup(ctx->current_scope, ident_name);
                if (node->flags & NODE_IDENT_CLEANUP_FN) {
                    /* The callback was bound at the declaration, before later
                     * local variables could shadow the function. */
                    for (Scope *sc = ctx->current_scope; sc; sc = sc->parent) {
                        Symbol *candidate = scope_lookup_current(sc, ident_name);
                        if (candidate && candidate->kind == SYMBOL_FUNC) {
                            res = candidate->type;
                            break;
                        }
                    }
                } else if (sym) {
                    res = sym->type;
                } else if (strcmp(ident_name, "__func__") == 0 ||
                           strcmp(ident_name, "__PRETTY_FUNCTION__") == 0 ||
                           strcmp(ident_name, "__FUNCTION__") == 0) {
                    /* __func__ / __PRETTY_FUNCTION__ / __FUNCTION__ are
                     * implicitly declared as char[] (pointer to the
                     * function-name string) */
                    res = type_pointer_to(ctx->perm_arena, type_plain_char(ctx->perm_arena, zc_plain_char_unsigned(ctx->compiler)));
                } else if (strncmp(ident_name, "__builtin_", 10) == 0 ||
                           strncmp(ident_name, "__sync_", 7) == 0 ||
                           strncmp(ident_name, "__atomic_", 9) == 0 ||
                           strncmp(ident_name, "__zerocc_", 9) == 0) {
                    TypeInfo *ret = type_builtin_libc_return(
                        ctx->perm_arena, ident_name, zc_long_double_is_double(ctx->compiler),
                        ctx->compiler->is_win64_abi);
                    if (!ret) ret = type_int(ctx->perm_arena);
                    res = type_function(ctx->perm_arena, ret, NULL, 0, !type_builtin_is_libm(ident_name));
                } else if (strcmp(ident_name, "__alignof__") == 0 ||
                           strcmp(ident_name, "_Alignof") == 0 ||
                           strcmp(ident_name, "__builtin_alignof") == 0) {
                    res = type_function(ctx->perm_arena, type_int(ctx->perm_arena), NULL, 0, true);
                } else if (strcmp(ident_name, "__real") == 0 ||
                           strcmp(ident_name, "__real__") == 0 ||
                           strcmp(ident_name, "__imag") == 0 ||
                           strcmp(ident_name, "__imag__") == 0) {
                    /* GNU complex part extractors: __real(E) / __real__(E). */
                    res = type_function(ctx->perm_arena, type_double(ctx->perm_arena),
                                        NULL, 0, true);
                } else if (strcmp(ident_name, "__builtin_alloca") == 0 ||
                           strcmp(ident_name, "alloca") == 0) {
                    res = type_function(ctx->perm_arena,
                                        type_pointer_to(ctx->perm_arena, type_void(ctx->perm_arena)),
                                        NULL, 0, true);
                } else {
                    /* "did you mean" against every visible symbol in the
                     * scope chain (vars, functions, typedefs, tags). */
                    const char *names[1024];
                    size_t n = scope_chain_names(ctx->current_scope, names, 1024);
                    const char *sugg = diag_best_match(ident_name, strlen(ident_name), names, n);
                    if (sugg) {
                        sem_node_error(ctx, node,
                            "use of undeclared identifier '%s'; did you mean '%s'?",
                            ident_name, sugg);
                    } else {
                        sem_node_error(ctx, node, "use of undeclared identifier '%s'", ident_name);
                    }
                }
            }
            break;
        }

        /* Operators / Expressions */
        case NODE_VLA_SLOT:
            /* The row form of `sizeof` types its operand for lowering. */
            if (node->left != AST_NULL) (void)sem_analyze_ref(ctx, node->left);
            break;
        case NODE_UNOP: {
            TypeInfo *operand_type = sem_analyze_ref(ctx, node->left);
            if (operand_type) {
                uint32_t op = node->aux.op;
                if (op == '&' || op == TK_AMP) {
                    res = type_pointer_to(ctx->perm_arena, operand_type);
                } else if (op == '*' || op == TK_STAR) {
                    if (type_is_pointer(operand_type)) {
                        res = operand_type->details.pointer.base;
                    } else if (type_is_array(operand_type)) {
                        res = operand_type->details.array.base;
                    } else {
                        res = operand_type;
                    }
                } else if (op == '!' || op == TK_BANG) {
                    res = type_int(ctx->perm_arena);
                } else if (op == TK_INC || op == TK_DEC) {
                    if ((operand_type->modifiers & TYPE_MOD_CONST) != 0) {
                        sem_node_error(ctx, node, "cannot modify const-qualified operand");
                    }
                    res = operand_type;
                } else if ((op == '+' || op == TK_PLUS || op == '-' || op == TK_MINUS ||
                            op == '~' || op == TK_TILDE) &&
                           !type_is_vector(operand_type) &&
                           operand_type->kind != TYPE_KIND_COMPLEX) {
                    /* C11 6.5.3.3: unary + - ~ apply the integer promotions
                     * (~(unsigned char)1 is the int -2, sizeof(~c) == 4).
                     * Stamping the operand type made the lowering temp tag
                     * narrow while the NOT width mark was the promoted
                     * int (Sprint 569: vbsl* NEON inlines, type-tag I1).
                     * Mirrors expr_handle_unary in semantic/expr.c. */
                    res = type_promote(ctx->perm_arena, operand_type);
                } else {
                    res = operand_type;
                }
            }
            break;
        }
        case NODE_BINOP: {
            TypeInfo *lt = sem_analyze_ref(ctx, node->left);
            TypeInfo *rt = sem_analyze_ref(ctx, node->right);
            if (lt && rt) {
                uint32_t op = node->aux.op;
                /* Comparison operators (<, <=, >, >=, ==, !=) always return int */
                bool is_comparison = (op == '<' || op == '>' || op == TK_LT || op == TK_GT ||
                                      op == TK_LE || op == TK_GE || op == TK_EQ || op == TK_NE);
                /* GNU vector: element-wise; the result keeps the vector
                 * type. Comparisons of floating-point element vectors yield
                 * a same-size integer-element vector (GCC semantics). */
                /* C99 6.5.5: complex arithmetic keeps the complex type;
                 * complex ==/!= yields int. */
                if (op == TK_LOGAND || op == TK_LOGOR) {
                    res = type_int(ctx->perm_arena);
                } else if (lt->kind == TYPE_KIND_COMPLEX || rt->kind == TYPE_KIND_COMPLEX) {
                    if (is_comparison) {
                        res = type_int(ctx->perm_arena);
                    } else {
                        /* 734: usual arithmetic conversions, not the
                         * complex operand's type (1.0L + cd is cld). */
                        res = promote_binary(op, lt, rt, ctx->perm_arena, NULL);
                        if (!res) res = (lt->kind == TYPE_KIND_COMPLEX) ? lt : rt;
                    }
                } else if (type_is_vector(lt) || type_is_vector(rt)) {
                    const TypeInfo *vec = type_is_vector(lt) ? lt : rt;
                    if (is_comparison) {
                        TypeInfo *cr = type_vector_cmp_result(ctx->perm_arena, vec);
                        if (cr) res = cr;
                    }
                    if (!res) res = (TypeInfo *)vec;
                } else if (is_comparison) {
                    res = type_int(ctx->perm_arena);
                } else if (lt->is_decimal || rt->is_decimal) {
                    /* C23 decimal binop: result is the wider decimal
                     * type (see promote.c rule 0a). */
                    const TypeInfo *d = lt->is_decimal ? lt : rt;
                    if (lt->is_decimal && rt->is_decimal && rt->dec_width > d->dec_width) d = rt;
                    res = d->dec_width == 32 ? type_float(ctx->perm_arena) : type_double(ctx->perm_arena);
                    if (res) { res->is_decimal = true; res->dec_width = d->dec_width; }
                } else if (lt->kind == TYPE_KIND_DOUBLE || rt->kind == TYPE_KIND_DOUBLE) {
                    res = type_double(ctx->perm_arena);
                    /* A __float128 operand (kind DOUBLE + flag) keeps
                     * its flag on the result - dropping it makes
                     * consumers read the address-form quad value as a
                     * plain double. */
                    if ((lt->is_float128 || rt->is_float128) && res) res->is_float128 = true;
                    /* Sprint 524: same for long double - dropping the
                     * flag typed v + 1 as plain double at call sites. */
                    if ((lt->is_long_double || rt->is_long_double) && res) res->is_long_double = true;
                } else if (lt->kind == TYPE_KIND_FLOAT || rt->kind == TYPE_KIND_FLOAT) {
                    res = type_float(ctx->perm_arena);
                    if ((lt->is_float32 || rt->is_float32) && res) res->is_float32 = true;
                } else if ((op == '+' || op == TK_PLUS || op == '-' || op == TK_MINUS) &&
                           (type_is_array(lt) || type_is_array(rt)) &&
                           (type_is_array(lt) || type_is_pointer(lt) || type_is_integer(lt)) &&
                           (type_is_array(rt) || type_is_pointer(rt) || type_is_integer(rt))) {
                    /* C99 6.3.2.1p3 + 6.5.6: an array operand decays to a
                     * pointer to its element type (which may itself be an
                     * array: `m + i` on char m[3][28] is char (*)[28]). */
                    bool l_ptrish = type_is_array(lt) || type_is_pointer(lt);
                    bool r_ptrish = type_is_array(rt) || type_is_pointer(rt);
                    if (l_ptrish && r_ptrish) {
                        res = (op == '-' || op == TK_MINUS) ? type_long(ctx->perm_arena)
                              : (type_is_array(lt) ? type_pointer_to(ctx->perm_arena, lt->details.array.base) : lt);
                    } else if (l_ptrish) {
                        res = type_is_array(lt) ? type_pointer_to(ctx->perm_arena, lt->details.array.base) : lt;
                    } else if (op == '+' || op == TK_PLUS) {
                        res = type_pointer_to(ctx->perm_arena, rt->details.array.base);
                    } else {
                        res = type_common_arithmetic_type(ctx->perm_arena, lt, rt);
                    }
                } else if (type_is_pointer(lt) && type_is_pointer(rt)) {
                    /* Pointer-pointer operations (except comparisons which are handled above).
                     * C11 6.5.6p9: pointer - pointer yields ptrdiff_t (long), not a pointer. */
                    if (op == '-' || op == TK_MINUS) {
                        res = type_long(ctx->perm_arena);
                    } else {
                        res = lt;
                    }
                } else if (type_is_pointer(lt)) {
                    res = lt;
                } else if (type_is_pointer(rt) && (op == '+' || op == TK_PLUS)) {
                    res = rt;
                } else if (op == TK_SHL || op == TK_SHR) {
                    res = type_promote(ctx->perm_arena, lt);
                } else {
                    res = type_common_arithmetic_type(ctx->perm_arena, lt, rt);
                    if (!res) {
                        if (lt->kind == TYPE_KIND_LONG || rt->kind == TYPE_KIND_LONG) {
                            res = type_long(ctx->perm_arena);
                        } else {
                            res = type_int(ctx->perm_arena);
                        }
                    }
                }
            }
            break;
        }
        case NODE_ASSIGN: {
            TypeInfo *lt = sem_analyze_ref(ctx, node->left);
            TypeInfo *rt = sem_analyze_ref(ctx, node->right);
            if (lt && rt) {
                if ((lt->modifiers & TYPE_MOD_CONST) != 0) {
                    sem_node_error(ctx, node, "cannot assign to const-qualified variable");
                }
                /* Compound assignment (x %= 3): compatibility is judged on
                 * the UNDERLYING binary result (vector %= scalar keeps the
                 * vector type), not the raw RHS type. */
                uint32_t asg_op = node->aux.op;
                bool is_simple_assign = (asg_op == '=' || asg_op == TK_ASSIGN || asg_op == EXPR_TK_ASSIGN);
                TypeInfo *check_t = rt;
                if (!is_simple_assign) {
                    uint32_t underlying = 0;
                    switch (asg_op) {
                        case TK_ADD_ASSIGN: underlying = '+'; break;
                        case TK_SUB_ASSIGN: underlying = '-'; break;
                        case TK_MUL_ASSIGN: underlying = '*'; break;
                        case TK_DIV_ASSIGN: underlying = '/'; break;
                        case TK_MOD_ASSIGN: underlying = '%'; break;
                        case TK_AND_ASSIGN: underlying = '&'; break;
                        case TK_OR_ASSIGN:  underlying = '|'; break;
                        case TK_XOR_ASSIGN: underlying = '^'; break;
                        case TK_SHL_ASSIGN: underlying = TK_SHL; break;
                        case TK_SHR_ASSIGN: underlying = TK_SHR; break;
                        default: underlying = 0; break;
                    }
                    if (underlying != 0) {
                        TypeInfo *ur = promote_binary(underlying, lt, rt, ctx->perm_arena, NULL);
                        if (ur) check_t = ur;
                        else if (lt->kind == TYPE_KIND_COMPLEX ||
                                 rt->kind == TYPE_KIND_COMPLEX) {
                            /* Bitwise/modulo/shift compound assignment on a
                             * complex operand is a constraint violation
                             * (only += -= *= /= are defined). */
                            sem_node_error(ctx, node,
                                "incompatible types in compound assignment: "
                                "invalid operands to binary operator with complex");
                        }
                    }
                }
                if (!type_compatible_assign(lt, check_t) &&
                    !(is_simple_assign && expr_empty_asm_pointer_tie(ctx, node, lt, rt))) {
                    sem_node_error(ctx, node, "incompatible types in assignment");
                }
                /* A bit-field converts in lowering, which knows its width. */
                ZeroCCASTNode *lhs = sem_get_node(ctx, node->left);
                if (is_simple_assign && !(lhs && lhs->tag == NODE_MEMBER &&
                                          (lhs->flags & NODE_MEMBER_IS_BITFIELD)))
                    node->right = sem_convert_fp_to_int(ctx, node->right, rt, lt);
            }
            res = lt;
            break;
        }
        case NODE_TERNARY: {
            TypeInfo *cond_t = sem_analyze_ref(ctx, node->left);
            ASTRef then_ref = node->right ? node->right : node->left; /* `a ?: b` */
            TypeInfo *then_t = node->right ? sem_analyze_ref(ctx, node->right) : cond_t;
            TypeInfo *else_t = sem_analyze_ref(ctx, node->aux.alt);
            res = expr_conditional_type(ctx, zero_cc_ast_get(ctx->ast_arena, then_ref), then_t,
                                        zero_cc_ast_get(ctx->ast_arena, node->aux.alt), else_t);
            if (!res) res = then_t ? then_t : else_t;
            break;
        }
        case NODE_COMMA: {
            (void)sem_analyze_ref(ctx, node->left);
            res = sem_analyze_ref(ctx, node->right);
            break;
        }
        case NODE_CAST: {
            (void)sem_analyze_ref(ctx, node->left);
            /* Preserve cast target type annotated by parser or default to int */
            TypeInfo *dst_t = expr_node_type(ctx, node);
            res = dst_t ? dst_t : type_int(ctx->perm_arena);
            break;
        }
        case NODE_INDEX: {
            TypeInfo *arr_t = sem_analyze_ref(ctx, node->left);
            TypeInfo *idx_t = sem_analyze_ref(ctx, node->right);
            if (arr_t) {
                if (type_is_pointer(arr_t)) {
                    res = arr_t->details.pointer.base;
                } else if (type_is_array(arr_t)) {
                    res = arr_t->details.array.base;
                } else if (type_is_vector(arr_t)) {
                    /* GNU vector: v[i] yields the i-th lane (element type). */
                    res = arr_t->details.array.base;
                }
            }
            if (!res && idx_t) {
                /* Mirror form `int[(ptr)]` (C a[b] == *(a+b) == b[a]):
                 * the pointer operand is the index, so the element type
                 * comes from ITS pointee (c-torture pr22061-1:
                 * `N[(char *) x]` - without this the node is left
                 * untyped and lowering scales the pointer by the int
                 * base's sizeof, producing a wild address). */
                if (type_is_pointer(idx_t)) {
                    res = idx_t->details.pointer.base;
                } else if (type_is_array(idx_t)) {
                    res = idx_t->details.array.base;
                }
            }
            break;
        }
        case NODE_CALL: {
            /* gnu89 implicit function declaration (see sem_implicit_fn_decl):
             * a call through an undeclared identifier gets an implicit
             * `int name(...)` declaration at the call site. Must run
             * before the callee is analyzed or the identifier handler
             * rejects it as undeclared. */
            {
                ZeroCCASTNode *cn = sem_get_node(ctx, node->left);
                if (cn && cn->tag == NODE_IDENT && cn->s.str && !(cn->flags & NODE_IDENT_CLEANUP_FN)) {
                    (void)sem_implicit_fn_decl(ctx, cn->line, cn->col, cn->s.str);
                }
            }
            TypeInfo *fn_t = sem_analyze_ref(ctx, node->left);
            size_t arg_count = 0;
            TypeInfo *first_arg_t = NULL;
            TypeInfo *second_arg_t = NULL;
            bool any_arg_cx_quad = false;
            TypeInfo *vec_arg_t = NULL;
            ASTRef arg_ref = node->right;
            while (arg_ref != AST_NULL) {
                ZeroCCASTNode *arg_node = sem_get_node(ctx, arg_ref);
                if (arg_node) {
                    TypeInfo *at = sem_analyze_node(ctx, arg_node);
                    if (arg_count == 0) first_arg_t = at;
                    if (arg_count == 1) second_arg_t = at;
                    if (at && at->kind == TYPE_KIND_COMPLEX &&
                        at->details.array.base && at->details.array.base->is_float128)
                        any_arg_cx_quad = true;
                    if (at && type_is_vector(at)) vec_arg_t = at;
                    arg_count++;
                    arg_ref = arg_node->next;
                } else {
                    break;
                }
            }
            TypeInfo *proto_t = NULL;
            if (fn_t && type_is_function(fn_t)) {
                proto_t = fn_t;
                res = fn_t->details.function.ret;
            } else if (type_is_func_ptr(fn_t)) {
                proto_t = fn_t->details.pointer.base;
                res = proto_t->details.function.ret;
            }
            /* Sprint 1430 residual: a call passing/returning _Complex
             * _Float128 needs the excluded ABI placement; diagnose.
             * __builtin_complex/conj/creal/cimag are lowered inline. */
            if (ctx->compiler && ctx->compiler->tgt.isa == ISA_X86_64 && proto_t) {
                ZeroCCASTNode *cn2 = sem_get_node(ctx, node->left);
                const char *cname2 = (cn2 && cn2->tag == NODE_IDENT) ? cn2->s.str : NULL;
                const char *bn2 = cname2;
                if (bn2 && strncmp(bn2, "__builtin_", 10) == 0) bn2 += 10;
                bool inline_cx = bn2 && (!strcmp(bn2, "complex") || !strcmp(bn2, "conj") ||
                    !strcmp(bn2, "__real") || !strcmp(bn2, "__real__") ||
                    !strcmp(bn2, "__imag") || !strcmp(bn2, "__imag__") ||
                    !strcmp(bn2, "conjf") || !strcmp(bn2, "conjl") ||
                    !strcmp(bn2, "creal") || !strcmp(bn2, "crealf") || !strcmp(bn2, "creall") ||
                    !strcmp(bn2, "cimag") || !strcmp(bn2, "cimagf") || !strcmp(bn2, "cimagl"));
                bool abi_cx = any_arg_cx_quad;
                TypeInfo *ret2 = proto_t->details.function.ret;
                if (ret2 && ret2->kind == TYPE_KIND_COMPLEX &&
                    ret2->details.array.base && ret2->details.array.base->is_float128)
                    abi_cx = true;
                for (size_t p = 0; p < proto_t->details.function.param_cnt && !abi_cx; p++) {
                    TypeInfo *pt = proto_t->details.function.params[p];
                    if (pt && pt->kind == TYPE_KIND_COMPLEX &&
                        pt->details.array.base && pt->details.array.base->is_float128)
                        abi_cx = true;
                }
                if (abi_cx && !inline_cx)
                    sem_node_error(ctx, node,
                        "_Complex _Float128 parameter/return is not supported on x86-64");
            }
            /* GNU part extractors require a complex operand: `__real(E)` /
             * `__imag(E)` on a non-complex value is a constraint violation
             * (GCC: "__real applied to a non-complex value").  Reject
             * cleanly instead of lowering a scalar temp as an address. */
            {
                ZeroCCASTNode *pn = sem_get_node(ctx, node->left);
                const char *pname = (pn && pn->tag == NODE_IDENT && pn->s.str) ? pn->s.str : NULL;
                if (pname &&
                    (strcmp(pname, "__real") == 0 || strcmp(pname, "__real__") == 0 ||
                     strcmp(pname, "__imag") == 0 || strcmp(pname, "__imag__") == 0)) {
                    if (sem_rewrite_real_part(ctx, node, first_arg_t, pname[2] == 'i')) {
                        res = first_arg_t;
                        break;
                    }
                    if (!first_arg_t || first_arg_t->kind != TYPE_KIND_COMPLEX) {
                        sem_node_error(ctx, node, "'%s' applied to a non-complex value", pname);
                    } else if (first_arg_t->details.array.base) {
                        res = first_arg_t->details.array.base;
                    }
                }
                /* Sprint 1430: conj/creal/cimag keep the argument's
                 * complex/element type (mirror of expr_handle_call);
                 * __builtin_complex(re, im) yields the complex type of
                 * the common real type. Without this a _Complex
                 * _Float128 result is typed complex double and
                 * consumers load its parts through the double model. */
                if (pname) {
                    const char *bn = pname;
                    if (strncmp(bn, "__builtin_", 10) == 0) bn += 10;
                    if (first_arg_t && first_arg_t->kind == TYPE_KIND_COMPLEX) {
                        if (!strcmp(bn, "conj") || !strcmp(bn, "conjf") || !strcmp(bn, "conjl"))
                            res = first_arg_t;
                        else if ((!strcmp(bn, "creal") || !strcmp(bn, "crealf") ||
                                  !strcmp(bn, "creall") || !strcmp(bn, "cimag") ||
                                  !strcmp(bn, "cimagf") || !strcmp(bn, "cimagl")) &&
                                 first_arg_t->details.array.base)
                            res = first_arg_t->details.array.base;
                    }
                    if (!strcmp(pname, "__builtin_complex") && first_arg_t && second_arg_t &&
                        type_is_arithmetic(first_arg_t) && type_is_arithmetic(second_arg_t)) {
                        TypeInfo *el = NULL;
                        if (first_arg_t->is_float128 || second_arg_t->is_float128) {
                            el = type_double(ctx->perm_arena);
                            if (el) el->is_float128 = true;
                        } else {
                            el = type_common_arithmetic_type(ctx->perm_arena,
                                                             first_arg_t, second_arg_t);
                        }
                        if (el) res = type_complex(ctx->perm_arena, el);
                    }
                }
            }
            /* Wide generic calls lower through a runtime ABI with fixed
             * arity. The runtime entry names with a leading byte count
             * are not subject to the builtin check. */
            ZeroCCASTNode *callee_node = sem_get_node(ctx, node->left);
            const char *callee_name = (callee_node && callee_node->tag == NODE_IDENT)
                                          ? callee_node->s.str : NULL;
            if (sem_is_generic_atomic_builtin(callee_name) && type_is_pointer(first_arg_t)) {
                TypeInfo *object = first_arg_t->details.pointer.base;
                if (type_is_struct(object) || type_is_vector(object)) {
                    (void)expr_complete_record(ctx, object);
                    size_t size = type_size(object);
                    if (size == 32 || size == 64) {
                        /* AArch32 word atomics cannot yet implement the pool.
                         * The locked runtime ABI is not provided for Win64. */
                        if (ctx->compiler && (ctx->compiler->tgt.isa == ISA_AARCH32 ||
                                              ctx->compiler->is_win64_abi)) {
                            sem_node_error(ctx, node,
                                "'%s' does not support %zu-byte atomic struct or vector objects on this target",
                                callee_name, size);
                            break;
                        }
                        bool cas = strcmp(callee_name, "__atomic_compare_exchange") == 0;
                        bool exchange = strcmp(callee_name, "__atomic_exchange") == 0;
                        size_t required = cas ? 6 : exchange ? 4 : 3;
                        if (arg_count != required) {
                            sem_node_error(ctx, node, "'%s' expects %zu arguments", callee_name, required);
                        } else {
                            const ZeroCCASTNode *ptr = sem_get_node(ctx, node->right);
                            for (size_t i = 1; i < (cas || exchange ? 3u : 2u); ++i) {
                                ptr = sem_get_node(ctx, ptr->next);
                                TypeInfo *buffer = expr_node_type(ctx, ptr);
                                TypeInfo *pointee = type_is_pointer(buffer) ? buffer->details.pointer.base : NULL;
                                (void)expr_complete_record(ctx, pointee);
                                if (type_size(pointee) != size) {
                                    sem_node_error(ctx, ptr,
                                        "argument %zu of '%s' must point to a %zu-byte object",
                                        i + 1, callee_name, size);
                                }
                            }
                        }
                    }
                }
            }
            /* C99 6.7.5.3p6: when the callee has a prototype, the argument
             * count must match it (variadic: at least the named parameters).
             * No-prototype function types (empty-paren decls, implicit
             * declarations) place no constraint. */
            if (proto_t && proto_t->details.function.is_prototype) {
                size_t param_cnt = proto_t->details.function.param_cnt;
                /* Generic atomic builtins vs libatomic namesakes: see
                 * sem_is_generic_atomic_builtin. */
                if (sem_is_generic_atomic_builtin(callee_name)) {
                    /* builtin form; prototype is the runtime entry point */
                } else if (proto_t->details.function.is_variadic) {
                    if (arg_count < param_cnt) {
                        if (callee_name)
                            sem_node_error(ctx, node,
                                "too few arguments to call '%s': prototype requires at least %zu, %zu given",
                                callee_name, param_cnt, arg_count);
                        else
                            sem_node_error(ctx, node,
                                "too few arguments to call: prototype requires at least %zu, %zu given",
                                param_cnt, arg_count);
                    }
                } else if (arg_count != param_cnt) {
                    if (callee_name)
                        sem_node_error(ctx, node,
                            "argument count mismatch in call to '%s': prototype declares %zu parameter(s), %zu argument(s) given",
                            callee_name, param_cnt, arg_count);
                    else
                        sem_node_error(ctx, node,
                            "argument count mismatch in call: prototype declares %zu parameter(s), %zu argument(s) given",
                            param_cnt, arg_count);
                }
            }
            if (res) {
                (void)expr_complete_record(ctx, res);
                if (type_is_pointer(res))
                    (void)expr_complete_record(ctx, res->details.pointer.base);
            }
            expr_node_set_type(ctx, node, res);
            /* Sprint 579: __atomic_load_n/exchange_n/fetch_* on a
             * _Complex pointee yield that complex type (mirror of
             * expr_handle_call). */
            {
                ZeroCCASTNode *cn = sem_get_node(ctx, node->left);
                if (cn && cn->tag == NODE_IDENT && cn->s.str &&
                    first_arg_t && type_is_pointer(first_arg_t) &&
                    first_arg_t->details.pointer.base &&
                    first_arg_t->details.pointer.base->kind == TYPE_KIND_COMPLEX &&
                    (strcmp(cn->s.str, "__atomic_load_n") == 0 ||
                     strcmp(cn->s.str, "__atomic_exchange_n") == 0 ||
                     strncmp(cn->s.str, "__atomic_fetch_", 15) == 0 ||
                     strncmp(cn->s.str, "__sync_fetch_and_", 17) == 0 ||
                     strcmp(cn->s.str, "__sync_lock_test_and_set") == 0)) {
                    res = first_arg_t->details.pointer.base;
                    expr_node_set_type(ctx, node, res);
                }
            }
            /* __builtin_shuffle(a, b), __builtin_shufflevector(a, b, ...), and __builtin_zerocc_v*(a, ...): the
             * result carries the first vector argument's VectorTypeInfo, not
             * the implicit int return of an undeclared builtin. */
            if (arg_count >= 1 && res && !type_is_vector(res)) {
                ZeroCCASTNode *cn = sem_get_node(ctx, node->left);
                if (cn && cn->tag == NODE_IDENT && cn->s.str &&
                    (((arg_count == 2 && strcmp(cn->s.str, "__builtin_shuffle") == 0) ||
                      (arg_count >= 2 && strcmp(cn->s.str, "__builtin_shufflevector") == 0)) ||
                     (strncmp(cn->s.str, "__builtin_zerocc_v", 18) == 0 &&
                      !(strlen(cn->s.str) >= 5 && strcmp(cn->s.str + strlen(cn->s.str) - 5, "_mask") == 0)))) {
                    if (first_arg_t && type_is_vector(first_arg_t)) {
                        if (strcmp(cn->s.str, "__builtin_shufflevector") == 0 && first_arg_t->details.array.base) {
                            size_t elsz = type_size(first_arg_t->details.array.base);
                            size_t n_indices = (arg_count >= 2) ? (arg_count - 2) : 0;
                            size_t total_sz = n_indices * elsz;
                            if (total_sz > 0 && total_sz != type_size(first_arg_t)) {
                                res = type_vector(ctx->perm_arena, first_arg_t->details.array.base, total_sz);
                            } else {
                                res = first_arg_t;
                            }
                        } else {
                            res = first_arg_t;
                        }
                        expr_node_set_type(ctx, node, res);
                    } else if (vec_arg_t) {
                        res = vec_arg_t;
                        expr_node_set_type(ctx, node, res);
                    }
                }
            }
            /* __builtin_zerocc_v* forms with no vector argument (maskz loads):
             * the result is the enclosing function's vector return type. */
            {
                ZeroCCASTNode *cn = sem_get_node(ctx, node->left);
                if (cn && cn->tag == NODE_IDENT && cn->s.str &&
                    strncmp(cn->s.str, "__builtin_zerocc_v", 18) == 0 &&
                    !(strlen(cn->s.str) >= 5 && strcmp(cn->s.str + strlen(cn->s.str) - 5, "_mask") == 0) &&
                    !(first_arg_t && type_is_vector(first_arg_t)) && !vec_arg_t &&
                    ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                    res = ctx->current_fn_ret_type;
                    expr_node_set_type(ctx, node, res);
                }
            }
            {
                ZeroCCASTNode *cn = sem_get_node(ctx, node->left);
                if (cn && cn->tag == NODE_IDENT && cn->s.str &&
                    strncmp(cn->s.str, "__builtin_zerocc_sve_", 21) == 0) {
                    if (strcmp(cn->s.str, "__builtin_zerocc_sve_red") == 0) {
                        /* Scalar reduction: kind (arg 1) picks float/double
                         * (6..8, esz arg 0), unsigned (1,4,5), else signed. */
                        ZeroCCASTNode *a0 = sem_get_node(ctx, node->right);
                        ZeroCCASTNode *a1 = a0 ? sem_get_node(ctx, a0->next) : NULL;
                        int64_t esz = (a0 && a0->tag == NODE_INT) ? a0->int_val : 2;
                        int64_t kind = (a1 && a1->tag == NODE_INT) ? a1->int_val : 0;
                        res = (kind >= 6) ? (esz == 3 ? type_double(ctx->perm_arena)
                                                      : type_float(ctx->perm_arena))
                              : (kind == 1 || kind == 4 || kind == 5)
                                  ? type_ulong(ctx->perm_arena)
                                  : type_long(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_sve_cnt") == 0) {
                        res = type_ulong(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_sve_st1") == 0) {
                        res = type_void(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_sve_ptrue") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_sve_pfalse") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_sve_plog") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_sve_while") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_sve_cmp") == 0) {
                        /* SVE predicate definitions return svbool_t, a 64-byte vector under -msve. */
                        if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                            res = ctx->current_fn_ret_type;
                            expr_node_set_type(ctx, node, res);
                        }
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_sve_ptrue") != 0 &&
                               strcmp(cn->s.str, "__builtin_zerocc_sve_pfalse") != 0 &&
                               strcmp(cn->s.str, "__builtin_zerocc_sve_while") != 0 &&
                               strcmp(cn->s.str, "__builtin_zerocc_sve_cmp") != 0 &&
                               strcmp(cn->s.str, "__builtin_zerocc_sve_cnt") != 0 &&
                               strcmp(cn->s.str, "__builtin_zerocc_sve_red") != 0) {
                        if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                            res = ctx->current_fn_ret_type;
                            expr_node_set_type(ctx, node, res);
                        } else if (vec_arg_t) {
                            res = vec_arg_t;
                            expr_node_set_type(ctx, node, res);
                        }
                    }
                }
                if (cn && cn->tag == NODE_IDENT && cn->s.str &&
                    strncmp(cn->s.str, "__builtin_zerocc_rvv_", 21) == 0) {
                    if (strcmp(cn->s.str, "__builtin_zerocc_rvv_vfmv_f_s") == 0) {
                        res = type_float(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_rvv_vse") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_rvv_vsse") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_rvv_vsuxei") == 0) {
                        res = type_void(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else if (strcmp(cn->s.str, "__builtin_zerocc_rvv_vsetvl") == 0 ||
                               strcmp(cn->s.str, "__builtin_zerocc_rvv_vmv_x_s") == 0) {
                        res = type_ulong(ctx->perm_arena);
                        expr_node_set_type(ctx, node, res);
                    } else {
                        if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                            res = ctx->current_fn_ret_type;
                            expr_node_set_type(ctx, node, res);
                        } else if (vec_arg_t) {
                            res = vec_arg_t;
                            expr_node_set_type(ctx, node, res);
                        }
                    }
                }
            }
            break;
        }
        case NODE_COMPOUND_LIT: {
            ASTRef cur_ref = node->left;
            while (cur_ref != AST_NULL) {
                (void)sem_analyze_ref(ctx, cur_ref);
                ZeroCCASTNode *elem = zero_cc_ast_get(ctx->ast_arena, cur_ref);
                cur_ref = elem ? elem->next : AST_NULL;
            }
            res = expr_node_type(ctx, node);
            break;
        }
        case NODE_STMT_EXPR: {
            ZeroCCASTNode *block = sem_get_node(ctx, node->left);
            if (block) {
                stmt_handle_block(ctx, block);
            }
            TypeInfo *last_t = NULL;
            if (block) {
                ASTRef cur = block->left;
                while (cur != AST_NULL) {
                    ZeroCCASTNode *st = sem_get_node(ctx, cur);
                    if (!st) break;
                    if (st->next == AST_NULL) {
                        if (st->tag == NODE_EXPR_STMT && st->left != AST_NULL) {
                            last_t = expr_node_type(ctx, sem_get_node(ctx, st->left));
                        }
                    }
                    cur = st->next;
                }
            }
            res = last_t ? last_t : type_void(ctx->perm_arena);
            expr_node_set_type(ctx, node, res);
            break;
        }
        case NODE_MEMBER: {
            res = expr_handle_member(ctx, node);
            break;
        }
        case NODE_VA_START: {
            res = expr_handle_va_start(ctx, node);
            break;
        }
        case NODE_VA_ARG: {
            res = expr_handle_va_arg(ctx, node);
            break;
        }

        /* Statements */
        case NODE_ASM: {
            /* Sprint 135: analyze the operand expressions (outputs first,
             * then inputs - source order) so their types are available to
             * the lowering's constraint/width checks. */
            if (ctx->compiler && node->int_val >= 0 &&
                (size_t)node->int_val < ctx->compiler->asm_st.stmt_count) {
                ZeroCCAsmStmt *as = &ctx->compiler->asm_st.stmts[node->int_val];
                for (int i = 0; i < as->out_count; i++) {
                    (void)sem_analyze_ref(ctx, as->out_exprs[i]);
                }
                for (int i = 0; i < as->in_count; i++) {
                    (void)sem_analyze_ref(ctx, as->in_exprs[i]);
                }
            }
            break;
        }
        case NODE_EXPR_STMT: {
            (void)sem_analyze_ref(ctx, node->left);
            break;
        }
        case NODE_BLOCK: {
            stmt_handle_block(ctx, node);
            break;
        }
        case NODE_IF: {
            stmt_handle_if(ctx, node);
            break;
        }
        case NODE_WHILE: {
            stmt_handle_while(ctx, node);
            break;
        }
        case NODE_DO_WHILE: {
            stmt_handle_do_while(ctx, node);
            break;
        }
        case NODE_FOR: {
            stmt_handle_for(ctx, node);
            break;
        }
        case NODE_SWITCH: {
            stmt_handle_switch(ctx, node);
            break;
        }
        case NODE_CASE: {
            stmt_handle_case(ctx, node);
            break;
        }
        case NODE_DEFAULT: {
            stmt_handle_default(ctx, node);
            break;
        }
        case NODE_BREAK: {
            stmt_handle_break(ctx, node);
            break;
        }
        case NODE_CONTINUE: {
            stmt_handle_continue(ctx, node);
            break;
        }
        case NODE_RETURN: {
            stmt_handle_return(ctx, node);
            break;
        }
        case NODE_LABEL: {
            /* Register and keep traversing: the labeled statement must be
             * analyzed too (it was previously skipped entirely). */
            sem_register_label(ctx, node->s.str, node->s_len);
            if (node->left != AST_NULL) {
                (void)sem_analyze_ref(ctx, node->left);
            }
            break;
        }
        case NODE_LABEL_ADDR: {
            if (node->s.str && !sem_label_addr_visible(ctx, node->s.str, node->s_len)) {
                sem_node_error(ctx, node, "label '%s' used but not defined", node->s.str);
            }
            res = type_pointer_to(ctx->perm_arena, type_void(ctx->perm_arena));
            break;
        }
        case NODE_GOTO: {
            if (node->left != AST_NULL) {
                /* Computed goto: goto *expr; */
                TypeInfo *t = sem_analyze_ref(ctx, node->left);
                if (t && !type_is_pointer(t) && !type_is_integer(t)) {
                    sem_node_error(ctx, node, "computed goto requires pointer or integer target");
                }
            } else if (node->s.str && !sem_goto_label_visible(ctx, node->s.str, node->s_len)) {
                sem_node_error(ctx, node, "label '%s' used but not defined", node->s.str);
            }
            break;
        }
        case NODE_DECL: {
            /* Synthetic block-scope VLA struct definition (no declarator:
             * `struct s { char b[n]; } __attribute__((packed));`) - no
             * variable to declare; the lowering captures the member
             * dimensions at this point. A real variable declaration of a
             * VLA struct keeps its type annotation and falls through. */
            if ((node->flags & NODE_DECL_VLA_STRUCT_DEF) && !decl_node_type(ctx, node)) {
                break;
            }
            /* Check if this is a function definition: has body (right != AST_NULL) and not a VLA */
            if (!(node->flags & NODE_DECL_HAS_BOUND) && node->right != AST_NULL) {
                /* Function definition */
                res = decl_handle_function_proto(ctx, node);
            } else if (node->flags & NODE_FLAG_FUNC_PROTO) {
                /* Function prototype (no body, has param list) */
                res = decl_handle_function_proto(ctx, node);
            } else {
                /* Variable declaration */
                Symbol *handler = node->cleanup_fn ? scope_lookup(ctx->current_scope, node->cleanup_fn) : NULL;
                res = decl_handle_var(ctx, node);
                if (res && node->cleanup_fn) {
                    if (!handler || handler->kind != SYMBOL_FUNC || !type_is_function(handler->type)) {
                        sem_node_error(ctx, node, "cleanup callback '%s' must name a declared function", node->cleanup_fn);
                    } else {
                        TypeInfo *fn = handler->type;
                        if (fn->details.function.is_prototype &&
                            (fn->details.function.param_cnt != 1 ||
                             !zc_cleanup_param_compatible(fn->details.function.params[0], res))) {
                            sem_node_error(ctx, node, "cleanup callback '%s' must accept a pointer to the object", node->cleanup_fn);
                        }
                    }
                }
            }
            break;
        }
        case NODE_TYPEDEF_DECL: {
            res = decl_handle_typedef(ctx, node);
            break;
        }
        default:
            break;
    }

    if (res) {
        node_set_type(ctx, node, res);
    }

    return res;
}
