/* =========================================================================
 *  parser.c
 *  C99 AST Parser and Code Generator
 *
 *  This file acts as a wrapper that includes the split parser modules.
 *  ========================================================================= */

#include "zero_cc/types/types.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/ast_arena.h"
#include "zero_cc/parser/ast_expr.h"
#include "zero_cc/parser/ast_stmt.h"
#include "zero_cc/parser/ast_dump.h"

/* Public entry point for Expression AST parsing (definition moved here;
 * ast_expr.h is included by many modules, so the body must live in a
 * single TU). */
ASTRef zero_cc_parse_expr_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    if (!c || !arena) return AST_NULL;
    return parse_expr_ast_internal(c, arena);
}

/* AST arena lifecycle & body-audit walkers (moved from ast_arena.h:
 * single-definition TU - the header is now declarations-only). */
void zero_cc_ast_arena_init(ZeroCCASTArena *arena, size_t initial_cap) {
    if (!arena) return;
    (void)initial_cap;
    arena->first_cleanup_decl = AST_NULL;
    arena->chunk_capacity = 8;
    arena->chunks = (ZeroCCASTNode **)calloc(arena->chunk_capacity, sizeof(ZeroCCASTNode *));
    if (!arena->chunks) {
        arena->chunk_count = 0;
        arena->count = 0;
        return;
    }
    arena->chunks[0] = (ZeroCCASTNode *)calloc(ZERO_CC_AST_CHUNK_SIZE, sizeof(ZeroCCASTNode));
    if (!arena->chunks[0]) {
        free(arena->chunks);
        arena->chunks = NULL;
        arena->chunk_capacity = 0;
        arena->chunk_count = 0;
        arena->count = 0;
        return;
    }
    arena->chunk_count = 1;
    arena->count = 1; /* Reserve index 0 for AST_NULL */
}

void zero_cc_ast_arena_free(ZeroCCASTArena *arena) {
    if (!arena) return;
    if (arena->chunks) {
        for (size_t i = 0; i < arena->chunk_count; i++) {
            if (arena->chunks[i]) free(arena->chunks[i]);
        }
        free(arena->chunks);
        arena->chunks = NULL;
    }
    arena->chunk_count = 0;
    arena->chunk_capacity = 0;
    arena->count = 0;
}

void zero_cc_ast_arena_reset(ZeroCCASTArena *arena) {
    if (!arena) return;
    arena->first_cleanup_decl = AST_NULL;
    if (arena->chunk_count > 0 && arena->chunks && arena->chunks[0]) {
        memset(&arena->chunks[0][0], 0, sizeof(ZeroCCASTNode));
        arena->count = 1; /* Keep index 0 as AST_NULL, reuse allocated chunks */
    } else {
        arena->count = 0;
    }
}

ASTRef zero_cc_ast_alloc_node(ZeroCCASTArena *arena, ZeroCCASTTag tag) {
    if (!arena || !arena->chunks) return AST_NULL;

    size_t chunk_idx = arena->count >> ZERO_CC_AST_CHUNK_BITS;
    size_t node_idx  = arena->count & ZERO_CC_AST_CHUNK_MASK;

    if (chunk_idx >= arena->chunk_count) {
        if (chunk_idx >= arena->chunk_capacity) {
            size_t new_cap = arena->chunk_capacity ? arena->chunk_capacity * 2 : 8;
            ZeroCCASTNode **new_chunks = (ZeroCCASTNode **)realloc(arena->chunks, new_cap * sizeof(ZeroCCASTNode *));
            if (!new_chunks) return AST_NULL;
            arena->chunks = new_chunks;
            arena->chunk_capacity = new_cap;
        }
        ZeroCCASTNode *new_chunk = (ZeroCCASTNode *)calloc(ZERO_CC_AST_CHUNK_SIZE, sizeof(ZeroCCASTNode));
        if (!new_chunk) return AST_NULL;
        arena->chunks[chunk_idx] = new_chunk;
        arena->chunk_count++;
    }

    ASTRef ref = (ASTRef)arena->count++;
    ZeroCCASTNode *node = &arena->chunks[chunk_idx][node_idx];
    memset(node, 0, sizeof(*node));
    node->tag = (uint16_t)tag;
    return ref;
}

static inline size_t zero_cc_ast_node_count_impl(ZeroCCASTArena *arena, ASTRef ref, int depth) {
    size_t total = 0;
    /* Siblings are iterated, not recursed into: depth counts nesting only. */
    while (arena && ref != AST_NULL && depth <= 64) {
        ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
        if (!n) break;
        total += 1;
        total += (n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) ? zero_cc_ast_node_count_impl(arena, n->left, depth + 1) : 0;
        total += n->right != AST_NULL ? zero_cc_ast_node_count_impl(arena, n->right, depth + 1) : 0;
        if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
            if (n->aux.alt != AST_NULL) total += zero_cc_ast_node_count_impl(arena, n->aux.alt, depth + 1);
        } else if (n->tag == NODE_FOR) {
            if (n->aux.step != AST_NULL) total += zero_cc_ast_node_count_impl(arena, n->aux.step, depth + 1);
            if (n->aux.alt != AST_NULL) total += zero_cc_ast_node_count_impl(arena, n->aux.alt, depth + 1);
        }
        ref = n->next;
    }
    return total;
}

size_t zero_cc_ast_node_count(ZeroCCASTArena *arena, ASTRef root) {
    return zero_cc_ast_node_count_impl(arena, root, 0);
}

static inline ASTRef zero_cc_ast_clone_impl(ZeroCCASTArena *src_arena, ASTRef src_ref, ZeroCCASTArena *dst_arena, int depth);

static inline ASTRef zero_cc_ast_clone_node(ZeroCCASTArena *src_arena, ASTRef src_ref, ZeroCCASTArena *dst_arena, int depth) {
    if (!src_arena || src_ref == AST_NULL || !dst_arena || depth > 256) return AST_NULL;
    ZeroCCASTNode *src_n = zero_cc_ast_get(src_arena, src_ref);
    if (!src_n) return AST_NULL;
    ZeroCCASTNode src_copy = *src_n;

    ASTRef dst_ref = zero_cc_ast_alloc_node(dst_arena, (ZeroCCASTTag)src_copy.tag);
    if (dst_ref == AST_NULL) return AST_NULL;
    ZeroCCASTNode *dst_n = zero_cc_ast_get(dst_arena, dst_ref);
    if (!dst_n) return AST_NULL;

    /* Copy entire node structure */
    *dst_n = src_copy;

    /* Recursively clone children (re-fetching dst_n in case dst_arena reallocs) */
    if (src_copy.left != AST_NULL && src_copy.tag != NODE_VLA_DIM_SLOT) { /* VLA dim slot: left is a TU-arena ref, kept verbatim */
        ASTRef cl = zero_cc_ast_clone_impl(src_arena, src_copy.left, dst_arena, depth + 1);
        dst_n = zero_cc_ast_get(dst_arena, dst_ref);
        if (dst_n) dst_n->left = cl;
    }
    if (src_copy.right != AST_NULL) {
        ASTRef cr = zero_cc_ast_clone_impl(src_arena, src_copy.right, dst_arena, depth + 1);
        dst_n = zero_cc_ast_get(dst_arena, dst_ref);
        if (dst_n) dst_n->right = cr;
    }
    if (src_copy.tag == NODE_IF || src_copy.tag == NODE_TERNARY) {
        if (src_copy.aux.alt != AST_NULL) {
            ASTRef ca = zero_cc_ast_clone_impl(src_arena, src_copy.aux.alt, dst_arena, depth + 1);
            dst_n = zero_cc_ast_get(dst_arena, dst_ref);
            if (dst_n) dst_n->aux.alt = ca;
        }
    } else if (src_copy.tag == NODE_CASE) {
        if (src_copy.aux.step != AST_NULL) {
            ASTRef cs = zero_cc_ast_clone_impl(src_arena, src_copy.aux.step, dst_arena, depth + 1);
            dst_n = zero_cc_ast_get(dst_arena, dst_ref);
            if (dst_n) dst_n->aux.step = cs;
        }
    } else if (src_copy.tag == NODE_FOR) {
        if (src_copy.aux.step != AST_NULL) {
            ASTRef cs = zero_cc_ast_clone_impl(src_arena, src_copy.aux.step, dst_arena, depth + 1);
            dst_n = zero_cc_ast_get(dst_arena, dst_ref);
            if (dst_n) dst_n->aux.step = cs;
        }
        if (src_copy.aux.alt != AST_NULL) {
            ASTRef ca = zero_cc_ast_clone_impl(src_arena, src_copy.aux.alt, dst_arena, depth + 1);
            dst_n = zero_cc_ast_get(dst_arena, dst_ref);
            if (dst_n) dst_n->aux.alt = ca;
        }
    }
    /* ->next is handled by zero_cc_ast_clone_impl (iterative). */
    dst_n = zero_cc_ast_get(dst_arena, dst_ref);
    if (dst_n) dst_n->next = AST_NULL;
    return dst_ref;
}

/* Clone a node and its sibling chain. Siblings are linked in a loop, so a block
 * with hundreds of statements costs no recursion depth: depth counts nesting
 * only (a recursive ->next used to truncate every statement past the 256th
 * level, silently dropping the tail of long bodies). */
static inline ASTRef zero_cc_ast_clone_impl(ZeroCCASTArena *src_arena, ASTRef src_ref, ZeroCCASTArena *dst_arena, int depth) {
    ASTRef first = AST_NULL, prev = AST_NULL;
    while (src_ref != AST_NULL) {
        ASTRef cur = zero_cc_ast_clone_node(src_arena, src_ref, dst_arena, depth);
        if (cur == AST_NULL) break;
        if (prev == AST_NULL) first = cur;
        else {
            ZeroCCASTNode *pn = zero_cc_ast_get(dst_arena, prev);
            if (pn) pn->next = cur;
        }
        prev = cur;
        ZeroCCASTNode *sn = zero_cc_ast_get(src_arena, src_ref);
        src_ref = sn ? sn->next : AST_NULL;
    }
    return first;
}

ASTRef zero_cc_ast_clone(ZeroCCASTArena *src_arena, ASTRef root, ZeroCCASTArena *dst_arena) {
    return zero_cc_ast_clone_impl(src_arena, root, dst_arena, 0);
}

static inline bool zero_cc_ast_has_call_impl(ZeroCCASTArena *arena, ASTRef ref, const char *target_name, int depth) {
next_sibling:
    if (!arena || ref == AST_NULL || depth > 64) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;

    if (n->tag == NODE_CALL) {
        if (!target_name) return true;
        ZeroCCASTNode *callee = zero_cc_ast_get(arena, n->left);
        if (callee && callee->tag == NODE_IDENT && callee->s.str) {
            if (strcmp(callee->s.str, target_name) == 0) return true;
        }
    }

    if ((n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) && zero_cc_ast_has_call_impl(arena, n->left, target_name, depth + 1)) return true;
    if (n->right != AST_NULL && zero_cc_ast_has_call_impl(arena, n->right, target_name, depth + 1)) return true;
    if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
        if (n->aux.alt != AST_NULL && zero_cc_ast_has_call_impl(arena, n->aux.alt, target_name, depth + 1)) return true;
    } else if (n->tag == NODE_FOR) {
        if (n->aux.step != AST_NULL && zero_cc_ast_has_call_impl(arena, n->aux.step, target_name, depth + 1)) return true;
        if (n->aux.alt != AST_NULL && zero_cc_ast_has_call_impl(arena, n->aux.alt, target_name, depth + 1)) return true;
    }
    /* Siblings are iterated, not recursed into: depth counts nesting only, so a
     * long statement list cannot hit the depth cap. */
    if (n->next != AST_NULL) { ref = n->next; goto next_sibling; }
    return false;
}

bool zero_cc_ast_has_call(ZeroCCASTArena *arena, ASTRef root, const char *target_name) {
    return zero_cc_ast_has_call_impl(arena, root, target_name, 0);
}

/*
 * Sprint 35 Phase 1 (inline audit): body features the call-site inliner
 * cannot lower safely.  Each predicate walks left/right/next plus the
 * if/ternary else (aux.alt) and for-loop step/body (aux.step/aux.alt),
 * mirroring zero_cc_ast_has_call_impl.
 */

/* NODE_VLA_DIM_SLOT.left is a TU-arena dim-expression ref (parser/vla_struct.h), not a node of
 * this arena: every walker in this file skips it (following it loops and branches to the depth cap). */
static inline bool zero_cc_ast_walk(ZeroCCASTArena *arena, ASTRef ref, int depth,
                                    bool (*pred)(ZeroCCASTNode *, size_t), size_t ctx) {
    (void)depth;
next_sibling:
    if (!arena || ref == AST_NULL || depth > 128) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (pred(n, ctx)) return true;
    if ((n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) && zero_cc_ast_walk(arena, n->left, depth + 1, pred, ctx)) return true;
    if (n->right != AST_NULL && zero_cc_ast_walk(arena, n->right, depth + 1, pred, ctx)) return true;
    if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
        if (n->aux.alt != AST_NULL && zero_cc_ast_walk(arena, n->aux.alt, depth + 1, pred, ctx)) return true;
    } else if (n->tag == NODE_FOR) {
        if (n->aux.step != AST_NULL && zero_cc_ast_walk(arena, n->aux.step, depth + 1, pred, ctx)) return true;
        if (n->aux.alt != AST_NULL && zero_cc_ast_walk(arena, n->aux.alt, depth + 1, pred, ctx)) return true;
    }
    /* Siblings are iterated, not recursed into: depth counts nesting only, so a
     * long statement list cannot hit the depth cap. */
    if (n->next != AST_NULL) { ref = n->next; goto next_sibling; }
    return false;
}

/* True if the body declares ANY local variable (including for-loop init
 * declarations and static locals).  Local symbols are registered at parse
 * time into the callee's per-function table, which is not visible from the
 * caller where the body is re-lowered: unregistered locals lower to
 * TEMP_NONE and silently corrupt the call site. */
static bool zero_cc_ast_pred_local_decl(ZeroCCASTNode *n, size_t ctx) {
    (void)ctx;
    return (n->tag == NODE_DECL && !(n->flags & NODE_DECL_FUNC_PROTO)) ||
           n->tag == NODE_COMPOUND_LIT;
}
bool zero_cc_ast_has_local_decl(ZeroCCASTArena *arena, ASTRef root) {
    return zero_cc_ast_walk(arena, root, 0, zero_cc_ast_pred_local_decl, 0);
}

/* True if the body contains a label or goto.  User labels resolve through
 * a global name-based map (get_or_create_user_ir_label), so a label in an
 * inlined body with the same name as a caller label would alias the
 * caller's target. */
static bool zero_cc_ast_pred_label_goto(ZeroCCASTNode *n, size_t ctx) {
    (void)ctx;
    return n->tag == NODE_LABEL || n->tag == NODE_GOTO || n->tag == NODE_LABEL_ADDR;
}
bool zero_cc_ast_has_label_goto(ZeroCCASTArena *arena, ASTRef root) {
    return zero_cc_ast_walk(arena, root, 0, zero_cc_ast_pred_label_goto, 0);
}

static bool zero_cc_ast_pred_asm(ZeroCCASTNode *n, size_t ctx) {
    (void)ctx;
    return n->tag == NODE_ASM;
}
bool zero_cc_ast_has_asm(ZeroCCASTArena *arena, ASTRef root) {
    return zero_cc_ast_walk(arena, root, 0, zero_cc_ast_pred_asm, 0);
}

/* True if the body takes the address of a value parameter (&param).
 * Inlined parameters are bound to virtual registers with no stack slot,
 * so &param lowers to an invalid LEA (the Sprint 35 Phase 1 audit found
 * this segfaulting at -O2). */
static bool zero_cc_ast_addr_of_param_impl(ZeroCCASTArena *arena, ASTRef ref, int depth,
                                           const char *param_names[], size_t param_count) {
next_sibling:
    if (!arena || ref == AST_NULL || depth > 128) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (n->tag == NODE_UNOP && n->aux.op == TK_AMP && n->left != AST_NULL) {
        ZeroCCASTNode *op = zero_cc_ast_get(arena, n->left);
        if (op && op->tag == NODE_IDENT && op->s.str) {
            for (size_t p = 0; p < param_count; p++) {
                if (param_names[p] && strcmp(op->s.str, param_names[p]) == 0) return true;
            }
        }
    }
    if ((n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) && zero_cc_ast_addr_of_param_impl(arena, n->left, depth + 1, param_names, param_count)) return true;
    if (n->right != AST_NULL && zero_cc_ast_addr_of_param_impl(arena, n->right, depth + 1, param_names, param_count)) return true;
    if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
        if (n->aux.alt != AST_NULL && zero_cc_ast_addr_of_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    } else if (n->tag == NODE_FOR) {
        if (n->aux.step != AST_NULL && zero_cc_ast_addr_of_param_impl(arena, n->aux.step, depth + 1, param_names, param_count)) return true;
        if (n->aux.alt != AST_NULL && zero_cc_ast_addr_of_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    }
    /* Siblings are iterated, not recursed into: depth counts nesting only, so a
     * long statement list cannot hit the depth cap. */
    if (n->next != AST_NULL) { ref = n->next; goto next_sibling; }
    return false;
}
bool zero_cc_ast_addr_of_param(ZeroCCASTArena *arena, ASTRef root,
                               const char *param_names[], int param_count) {
    if (param_count <= 0) return false;
    return zero_cc_ast_addr_of_param_impl(arena, root, 0, param_names, (size_t)param_count);
}

/* True if the body accesses a member (p->m / s.m, incl. chains p->a->b and
 * (*p)->m) whose innermost base is a value parameter. Frameless-leaf
 * parameter promotion binds parameters to virtual registers with
 * stack_offset == 0; the member-access lowering paths (base pointer load /
 * base LEA) read the parameter from the frame slot instead of the promoted
 * vreg, so in a frameless function `0(%rbp)` is the caller's SAVED frame
 * pointer -- garbage. Such parameters must not be promoted (the function
 * keeps its frame and PARAM_SAVE slots, where the slot offsets are valid).
 * Modelled on zero_cc_ast_addr_of_param_impl. */
static bool zero_cc_ast_member_on_param_impl(ZeroCCASTArena *arena, ASTRef ref, int depth,
                                             const char *param_names[], size_t param_count) {
next_sibling:
    if (!arena || ref == AST_NULL || depth > 128) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (n->tag == NODE_MEMBER) {
        /* Unwrap the direct base: a member chain (s.m.n) or a dereference
         * ((*p)->m). Only the INNERMOST base matters here -- outer nodes
         * in a chain have a member expression as their base and are caught
         * by the inner NODE_MEMBER. */
        ASTRef b = n->left;
        while (b != AST_NULL) {
            ZeroCCASTNode *bn = zero_cc_ast_get(arena, b);
            if (!bn) break;
            if (bn->tag == NODE_MEMBER) { b = bn->left; continue; }
            if (bn->tag == NODE_UNOP && (bn->aux.op == '*' || bn->aux.op == TK_STAR)) { b = bn->left; continue; }
            break;
        }
        if (b != AST_NULL) {
            ZeroCCASTNode *bn = zero_cc_ast_get(arena, b);
            if (bn && bn->tag == NODE_IDENT && bn->s.str) {
                for (size_t p = 0; p < param_count; p++) {
                    if (param_names[p] && strcmp(bn->s.str, param_names[p]) == 0) return true;
                }
            }
        }
    }
    if ((n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) && zero_cc_ast_member_on_param_impl(arena, n->left, depth + 1, param_names, param_count)) return true;
    if (n->right != AST_NULL && zero_cc_ast_member_on_param_impl(arena, n->right, depth + 1, param_names, param_count)) return true;
    if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
        if (n->aux.alt != AST_NULL && zero_cc_ast_member_on_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    } else if (n->tag == NODE_FOR) {
        if (n->aux.step != AST_NULL && zero_cc_ast_member_on_param_impl(arena, n->aux.step, depth + 1, param_names, param_count)) return true;
        if (n->aux.alt != AST_NULL && zero_cc_ast_member_on_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    }
    /* Siblings are iterated, not recursed into: depth counts nesting only, so a
     * long statement list cannot hit the depth cap. */
    if (n->next != AST_NULL) { ref = n->next; goto next_sibling; }
    return false;
}
bool zero_cc_ast_member_on_param(ZeroCCASTArena *arena, ASTRef root,
                                 const char *param_names[], int param_count) {
    if (param_count <= 0) return false;
    return zero_cc_ast_member_on_param_impl(arena, root, 0, param_names, (size_t)param_count);
}

/* True if the body assigns to a value parameter (x = ... / x op= ...).
 * Inlined parameters bind to the caller's argument virtual registers; a write
 * to a parameter has no matching stack slot, so the store is dropped while a
 * later read of the parameter still sees the original argument -- e.g.
 * `int bump(int x){ x += 100; return x*2; }` inlined as `v*2` (the `+100` vanishes,
 * Sprint 41). Such functions must not be inlined. (Increment/decrement are not
 * supported, so NODE_ASSIGN covers every write form. */
static bool zero_cc_ast_assigns_to_param_impl(ZeroCCASTArena *arena, ASTRef ref, int depth,
                                              const char *param_names[], size_t param_count) {
next_sibling:
    if (!arena || ref == AST_NULL || depth > 128) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if ((n->tag == NODE_ASSIGN || (n->tag == NODE_UNOP && (n->aux.op == TK_INC || n->aux.op == TK_DEC))) && n->left != AST_NULL) {
        ZeroCCASTNode *lhs = zero_cc_ast_get(arena, n->left);
        while (lhs && lhs->tag == NODE_MEMBER) {
            lhs = zero_cc_ast_get(arena, lhs->left);
        }
        if (lhs && lhs->tag == NODE_IDENT && lhs->s.str) {
            for (size_t p = 0; p < param_count; p++) {
                if (param_names[p] && strcmp(lhs->s.str, param_names[p]) == 0) return true;
            }
        }
    }
    if ((n->left != AST_NULL && n->tag != NODE_VLA_DIM_SLOT) && zero_cc_ast_assigns_to_param_impl(arena, n->left, depth + 1, param_names, param_count)) return true;
    if (n->right != AST_NULL && zero_cc_ast_assigns_to_param_impl(arena, n->right, depth + 1, param_names, param_count)) return true;
    if (n->tag == NODE_IF || n->tag == NODE_TERNARY) {
        if (n->aux.alt != AST_NULL && zero_cc_ast_assigns_to_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    } else if (n->tag == NODE_FOR) {
        if (n->aux.step != AST_NULL && zero_cc_ast_assigns_to_param_impl(arena, n->aux.step, depth + 1, param_names, param_count)) return true;
        if (n->aux.alt != AST_NULL && zero_cc_ast_assigns_to_param_impl(arena, n->aux.alt, depth + 1, param_names, param_count)) return true;
    }
    /* Siblings are iterated, not recursed into: depth counts nesting only, so a
     * long statement list cannot hit the depth cap. */
    if (n->next != AST_NULL) { ref = n->next; goto next_sibling; }
    return false;
}
bool zero_cc_ast_assigns_to_param(ZeroCCASTArena *arena, ASTRef root,
                                                  const char *param_names[], int param_count) {
    if (param_count <= 0) return false;
    return zero_cc_ast_assigns_to_param_impl(arena, root, 0, param_names, (size_t)param_count);
}


static ZeroCCTypeNode *g_type_pool_head = NULL;

void zero_cc_type_pool_free(void) {
    ZeroCCTypeNode *curr = g_type_pool_head;
    while (curr) {
        ZeroCCTypeNode *next = curr->next;
        free(curr);
        curr = next;
    }
    g_type_pool_head = NULL;
}

/* Member-array ownership (make asan / LeakSanitizer): collect distinct
 * member-array pointers; an array referenced by several types (the
 * canonical struct def + typedef aliases + locals/params of that type)
 * is recorded exactly once. */
#define ZC_STRUCT_OWNER_SET_CAP 1024 /* > any sane distinct-struct count */

static void zc_struct_owner_add(ZeroCCStructMember **set, size_t *n,
                                ZeroCCStructMember *m) {
    if (!m) return;
    for (size_t i = 0; i < *n; i++)
        if (set[i] == m) return;
    if (*n < ZC_STRUCT_OWNER_SET_CAP) set[(*n)++] = m;
    /* Set full: skip - recording more is harmless, the per-compile sweep
     * repeats and picks the rest up (see zero_cc_note_members_array). */
}

/* Single owner for every struct/union member array: append a distinct
 * pointer to the compiler's members_arrays list (freed once in
 * zero_cc_compiler_free).  Arrays are never freed per-compile - the
 * structs/typedefs tables persist across compiles, so a per-compile free
 * would dangle an array the next compile still reads; and an array
 * retired by a zero_cc_register_struct overwrite is unreachable from the
 * tables by the end of the compile, so a per-compile free would leak it
 * (c-torture-style sibling redefinitions; LSan 1664 B in the
 * vla_struct_diag_test WANT_ERROR case). */
void zero_cc_note_members_array(ZeroCCCompiler *c, ZeroCCStructMember *m) {
    if (!c || !m) return;
    for (size_t i = 0; i < c->syms.members_arrays_count; i++)
        if (c->syms.members_arrays[i] == m) return;
    if (c->syms.members_arrays_count == c->syms.members_arrays_cap) {
        size_t ncap = c->syms.members_arrays_cap ? c->syms.members_arrays_cap * 2 : 32;
        ZeroCCStructMember **nl =
            (ZeroCCStructMember **)realloc(c->syms.members_arrays, ncap * sizeof(*nl));
        if (!nl) return;
        c->syms.members_arrays = nl;
        c->syms.members_arrays_cap = ncap;
    }
    c->syms.members_arrays[c->syms.members_arrays_count++] = m;
}

void zero_cc_free_all_struct_arrays(ZeroCCCompiler *c) {
    ZeroCCStructMember *owners[ZC_STRUCT_OWNER_SET_CAP];
    size_t n = 0;
    if (c) {
        for (size_t i = 0; i < c->syms.struct_count; i++)
            zc_struct_owner_add(owners, &n, c->syms.structs[i].type.members);
        for (size_t i = 0; i < c->syms.typedef_count; i++)
            zc_struct_owner_add(owners, &n, c->syms.typedefs[i].type.members);
        for (size_t i = 0; i < c->loc.count; i++)
            zc_struct_owner_add(owners, &n, c->loc.syms[i].type.members);
        for (size_t i = 0; i < c->syms.function_count; i++) {
            zc_struct_owner_add(owners, &n, c->syms.functions[i].return_type.members);
            if (c->syms.functions[i].param_types) {
                for (size_t j = 0; j < c->syms.functions[i].param_count; j++)
                    zc_struct_owner_add(owners, &n,
                                        c->syms.functions[i].param_types[j].members);
            }
        }
        for (size_t i = 0; i < c->thread_local_count && i < 64; i++)
            zc_struct_owner_add(owners, &n, c->thread_locals[i].type.members);
    }
    /* The pool nodes are the live holders of nested anonymous-struct
     * member arrays - iterate the list directly (chasing `base` pointers
     * from the tables would dangle once the pool is freed). */
    for (ZeroCCTypeNode *node = g_type_pool_head; node; node = node->next)
        zc_struct_owner_add(owners, &n, node->type.members);
    /* RECORD only (see zero_cc_note_members_array) - zero_cc_compiler_free
     * is the single point of release. Member arrays remain valid for DWARF
     * emission and post-compilation inspection until compiler_free. */
    for (size_t i = 0; i < n; i++) zero_cc_note_members_array(c, owners[i]);
}

ZeroCCType *zero_cc_type_alloc_base(const ZeroCCType *base) {
    if (!base) return NULL;
    ZeroCCTypeNode *node = (ZeroCCTypeNode *)malloc(sizeof(ZeroCCTypeNode));
    if (!node) return NULL;
    node->type = *base;
    node->next = g_type_pool_head;
    g_type_pool_head = node;
    return &node->type;
}

void *zero_cc_type_pool_alloc_fn_params(size_t n) {
    ZeroCCTypePoolArrNode *node = (ZeroCCTypePoolArrNode *)calloc(
        1, sizeof(*node) + (n > 0 ? n : 1) * sizeof(ZeroCCType));
    if (!node) return NULL;
    node->n_elems = n;
    node->next = g_type_pool_head;
    /* The node's first field is the pool-list link (same offset/type as
     * ZeroCCTypeNode.next), so linking the node itself keeps pool_free's
     * free(curr) on the original allocation pointer. */
    g_type_pool_head = (ZeroCCTypeNode *)node;
    return node->elems;
}

/* Build-integrity canary: lets the driver detect stale object files compiled
 * against an older ZeroCCASTNode layout. A struct-size change without a full
 * rebuild silently corrupts AST thin pointers (designated-init string
 * pointers, int64 constants) and crashes far from the real cause. */
size_t zero_cc_ast_node_size(void) { return sizeof(ZeroCCASTNode); }
