#ifndef ZERO_CC_PARSER_VLA_STRUCT_H
#define ZERO_CC_PARSER_VLA_STRUCT_H

/* GNU variably-modified struct support (C11 6.7.2.1p18 extension, as
 * accepted by GCC -std=gnuXX): a block-scope struct/union may have an
 * array member whose dimension is a runtime expression:
 *
 *     struct s { int a; char b[argc]; };
 *     struct s t;                 // runtime-sized object
 *     int f(struct s x) { ... }   // param: (hidden ptr, size) ABI
 *     sizeof(t) / sizeof(x)       // runtime value
 *
 * Layout model (matches GCC):
 *  - STATIC layout: a VLA member contributes a 2-element placeholder, so
 *    every member gets a compile-time offset and the struct has a static
 *    size (ZeroCCType.size). Member access uses these static offsets.
 *  - RUNTIME object size: the members are re-laid out with the REAL
 *    dimension (each member aligned as usual, VLA member contributes
 *    dim * elem_size). This is what allocation, sizeof, and the
 *    by-value-parameter size word use. The re-layout is NOT a linear
 *    delta of the static size - alignment absorbs the difference when
 *    the dimension crosses an alignment boundary (sizeof of
 *    {int;char[N]} with N=4 is 8, not 10).
 *
 * Storage:
 *  - Locals: allocated with OP_VLA_ALLOC like VLA array locals; the frame
 *    slot holds the base pointer, the vla_slot_off slot holds the exact
 *    runtime size (so runtime sizeof works).
 *  - By-value parameters / call arguments: two consecutive GPR units -
 *    the object pointer, then the total runtime size. The callee stores
 *    the pointer in the parameter slot (addressed through
 *    sym->is_vla_struct) and the size in its reserved VLA slot.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "zero_cc/types/types.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/semantic/diagnostics.h"

/* Follow the (constant) array chain of a declared object type and return
 * the struct/union type carrying VLA members, or NULL. Stops at pointer
 * boundaries (a pointer to a VLA struct is just an 8-byte object). */
static inline const ZeroCCType *zc_find_vla_struct(const ZeroCCType *t) {
    for (const ZeroCCType *tt = t; tt; tt = tt->base) {
        if (tt->tag == TYPE_PTR) break;
        if (tt->tag == TYPE_ARRAY) {
            if (!tt->base) break;
            continue;
        }
        if ((tt->tag == TYPE_STRUCT || tt->tag == TYPE_UNION) && tt->is_vla_struct)
            return tt;
        break;
    }
    return NULL;
}

/* True when a declared object (or its constant-array element) is a
 * struct/union with VLA members - i.e. its storage is runtime-sized. */
static inline bool zc_type_is_vla_struct_obj(const ZeroCCType *t) {
    return zc_find_vla_struct(t) != NULL;
}

static inline ASTRef zc_vla_size_const(ZeroCCASTArena *a, int64_t v) {
    ASTRef r = zero_cc_ast_alloc_node(a, NODE_INT);
    ZeroCCASTNode *n = zero_cc_ast_get(a, r);
    n->int_val = v;
    return r;
}

static inline ASTRef zc_vla_size_binop(ZeroCCASTArena *a, ASTRef l, ASTRef r, uint32_t op) {
    ASTRef ref = zero_cc_ast_alloc_node(a, NODE_BINOP);
    ZeroCCASTNode *n = zero_cc_ast_get(a, ref);
    n->left = l;
    n->right = r;
    n->aux.op = op;
    return ref;
}

/* (x + a - 1) & ~(a - 1) - runtime align-up (a is a power of two).
 * Note: ~(a-1) as a two's-complement constant is -a (not -(a-1)). */
static inline ASTRef zc_vla_size_align_up(ZeroCCASTArena *a, ASTRef x, size_t al) {
    if (al <= 1) return x;
    return zc_vla_size_binop(a,
                             zc_vla_size_binop(a, x, zc_vla_size_const(a, (int64_t)al - 1), TK_PLUS),
                             zc_vla_size_const(a, -(int64_t)al), TK_AMP);
}

/* Build an AST expression for the RUNTIME total size of a VLA struct
 * type: the member walk with the real dimensions (see the file header).
 * Constant segments are folded; each VLA member injects
 * dim_expr * elem_size, and a struct member that is itself a VLA struct
 * (or an array of them) recurses. Returns AST_NULL when the type has no
 * VLA member (callers should not then need a runtime size).
 *
 * The dimension expressions were captured in `dim_arena` (the TU arena)
 * at the struct definition. Instead of re-evaluating them at every use
 * site, the size expression embeds NODE_VLA_DIM_SLOT nodes: the
 * dimension values are captured ONCE when the struct definition executes
 * (GCC semantics - a `n++; sizeof(struct s)` reads the value at the
 * definition, not at the sizeof) and stored in per-function frame slots
 * (c->lowering.vla_struct_captures). A use site in a different function
 * (e.g. a nested function) falls back to evaluating the original dim
 * expression (node->left, cloned on demand). */
static inline ASTRef zc_vla_struct_size_ast(ZeroCCASTArena *arena, ZeroCCASTArena *dim_arena, const ZeroCCType *st, const char *tag) {
    (void)dim_arena;
    if (!st || !st->is_vla_struct || !st->members) return AST_NULL;

    /* Index of the VLA member among the struct's VLA members (member
     * order) - matches the capture slot index at the definition site. */
    uint32_t vla_dim_idx = 0;

    /* Accumulator: `cval` tracks the value while the tree is still a
     * pure constant; `tree` is materialized as soon as a runtime piece
     * (a VLA dimension) is injected. */
    int64_t cval = 0;
    bool have_tree = false;
    ASTRef tree = AST_NULL;

    for (size_t i = 0; i < st->member_count && st->members; i++) {
        const ZeroCCStructMember *m = &st->members[i];
        /* Align the running offset to the member's alignment. */
        if (m->align > 1) {
            if (!have_tree) {
                cval = (cval + (int64_t)m->align - 1) & ~((int64_t)m->align - 1);
            } else {
                if (cval > 0) {
                    tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                    cval = 0;
                }
                tree = zc_vla_size_align_up(arena, tree, m->align);
            }
        }
        if (m->is_vla) {
            if (m->vla_dim == 0) continue;
            if (!have_tree) {
                tree = zc_vla_size_const(arena, cval);
                have_tree = true;
                cval = 0;
            } else if (cval > 0) {
                tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                cval = 0;
            }
            ASTRef piece = zero_cc_ast_alloc_node(arena, NODE_VLA_DIM_SLOT);
            ZeroCCASTNode *pn = zero_cc_ast_get(arena, piece);
            /* tag must be PERSISTENT (the registered struct's name or an
             * interned string): the node outlives the caller's stack. */
            pn->s.str = tag && tag[0] ? tag : st->struct_name;
            pn->s_len = strlen(pn->s.str);
            /* desig_idx is the only non-union-aliased 32-bit slot -
             * aux.alt shares int_val's high half with s.str and would
             * truncate a 48-bit string pointer. */
            pn->desig_idx = (uint32_t)vla_dim_idx++;
            pn->left = (ASTRef)m->vla_dim; /* TU-arena dim expr (fallback) */
            if (m->base && (m->base->tag == TYPE_STRUCT || m->base->tag == TYPE_UNION) &&
                m->base->is_vla_struct) {
                /* VLA array of a VLA struct: the per-element size is the
                 * element's RUNTIME size (times the constant dims). */
                ASTRef sub = zc_vla_struct_size_ast(arena, dim_arena, m->base, m->base->struct_name);
                if (sub != AST_NULL) {
                    size_t extra = (m->base->size > 0) ? (m->vla_elem_size / m->base->size) : 1;
                    if (extra > 1)
                        sub = zc_vla_size_binop(arena, sub, zc_vla_size_const(arena, (int64_t)extra), TK_STAR);
                    piece = zc_vla_size_binop(arena, piece, sub, TK_STAR);
                }
            } else if (m->vla_elem_size > 1) {
                piece = zc_vla_size_binop(arena, piece, zc_vla_size_const(arena, (int64_t)m->vla_elem_size), TK_STAR);
            }
            tree = zc_vla_size_binop(arena, tree, piece, TK_PLUS);
            continue;
        }
        /* A member whose type is (an array of) a VLA struct contributes
         * its RUNTIME size per element. */
        const ZeroCCType *nested = NULL;
        size_t ncount = 1;
        if (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) {
            if (m->base) nested = m->base;
        } else if (m->tag == TYPE_ARRAY && m->base) {
            if (m->base->tag == TYPE_STRUCT || m->base->tag == TYPE_UNION) {
                nested = m->base;
                ncount = (m->base->size > 0) ? (m->size / m->base->size) : 0;
            }
        }
        if (nested && nested->is_vla_struct) {
            ASTRef sub = zc_vla_struct_size_ast(arena, dim_arena, nested, nested->struct_name);
            if (sub != AST_NULL) {
                if (!have_tree) {
                    tree = zc_vla_size_const(arena, cval);
                    have_tree = true;
                    cval = 0;
                } else if (cval > 0) {
                    tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                    cval = 0;
                }
                if (ncount > 1)
                    sub = zc_vla_size_binop(arena, sub, zc_vla_size_const(arena, (int64_t)ncount), TK_STAR);
                tree = zc_vla_size_binop(arena, tree, sub, TK_PLUS);
                continue;
            }
        }
        cval += (int64_t)m->size;
    }
    if (!have_tree) return zc_vla_size_const(arena, cval);
    if (cval > 0) {
        tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
    }
    return zc_vla_size_align_up(arena, tree, st->align);
}

/* Compute dynamic runtime offset of a member inside a VLA struct.
 * Returns AST_NULL if the member is not found or has no dynamic offset. */
static inline ASTRef zc_vla_struct_member_offset_ast(ZeroCCASTArena *arena, ZeroCCASTArena *dim_arena,
                                                     const ZeroCCType *st, const char *tag,
                                                     const char *target_member_name) {
    (void)dim_arena;
    if (!st || !st->is_vla_struct || !st->members || !target_member_name) return AST_NULL;

    uint32_t vla_dim_idx = 0;
    int64_t cval = 0;
    bool have_tree = false;
    ASTRef tree = AST_NULL;

    for (size_t i = 0; i < st->member_count && st->members; i++) {
        const ZeroCCStructMember *m = &st->members[i];
        if (m->name[0] && strcmp(m->name, target_member_name) == 0) {
            if (m->align > 1) {
                if (!have_tree) {
                    cval = (cval + (int64_t)m->align - 1) & ~((int64_t)m->align - 1);
                } else {
                    if (cval > 0) {
                        tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                        cval = 0;
                    }
                    tree = zc_vla_size_align_up(arena, tree, m->align);
                }
            }
            if (!have_tree) return zc_vla_size_const(arena, cval);
            if (cval > 0) {
                tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
            }
            return tree;
        }

        if (m->align > 1) {
            if (!have_tree) {
                cval = (cval + (int64_t)m->align - 1) & ~((int64_t)m->align - 1);
            } else {
                if (cval > 0) {
                    tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                    cval = 0;
                }
                tree = zc_vla_size_align_up(arena, tree, m->align);
            }
        }
        if (m->is_vla) {
            if (m->vla_dim == 0) continue;
            if (!have_tree) {
                tree = zc_vla_size_const(arena, cval);
                have_tree = true;
                cval = 0;
            } else if (cval > 0) {
                tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                cval = 0;
            }
            ASTRef piece = zero_cc_ast_alloc_node(arena, NODE_VLA_DIM_SLOT);
            ZeroCCASTNode *pn = zero_cc_ast_get(arena, piece);
            pn->s.str = tag && tag[0] ? tag : st->struct_name;
            pn->s_len = strlen(pn->s.str);
            pn->desig_idx = (uint32_t)vla_dim_idx++;
            pn->left = (ASTRef)m->vla_dim;
            if (m->base && (m->base->tag == TYPE_STRUCT || m->base->tag == TYPE_UNION) &&
                m->base->is_vla_struct) {
                ASTRef sub = zc_vla_struct_size_ast(arena, dim_arena, m->base, m->base->struct_name);
                if (sub != AST_NULL) {
                    size_t extra = (m->base->size > 0) ? (m->vla_elem_size / m->base->size) : 1;
                    if (extra > 1)
                        sub = zc_vla_size_binop(arena, sub, zc_vla_size_const(arena, (int64_t)extra), TK_STAR);
                    piece = zc_vla_size_binop(arena, piece, sub, TK_STAR);
                }
            } else if (m->vla_elem_size > 1) {
                piece = zc_vla_size_binop(arena, piece, zc_vla_size_const(arena, (int64_t)m->vla_elem_size), TK_STAR);
            }
            tree = zc_vla_size_binop(arena, tree, piece, TK_PLUS);
            continue;
        }

        const ZeroCCType *nested = NULL;
        size_t ncount = 1;
        if (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) {
            if (m->base) nested = m->base;
        } else if (m->tag == TYPE_ARRAY && m->base) {
            if (m->base->tag == TYPE_STRUCT || m->base->tag == TYPE_UNION) {
                nested = m->base;
                ncount = (m->base->size > 0) ? (m->size / m->base->size) : 0;
            }
        }
        if (nested && nested->is_vla_struct) {
            ASTRef sub = zc_vla_struct_size_ast(arena, dim_arena, nested, nested->struct_name);
            if (sub != AST_NULL) {
                if (!have_tree) {
                    tree = zc_vla_size_const(arena, cval);
                    have_tree = true;
                    cval = 0;
                } else if (cval > 0) {
                    tree = zc_vla_size_binop(arena, tree, zc_vla_size_const(arena, cval), TK_PLUS);
                    cval = 0;
                }
                if (ncount > 1)
                    sub = zc_vla_size_binop(arena, sub, zc_vla_size_const(arena, (int64_t)ncount), TK_STAR);
                tree = zc_vla_size_binop(arena, tree, sub, TK_PLUS);
                continue;
            }
        }
        cval += (int64_t)m->size;
    }
    return AST_NULL;
}

/* Sprint 1467: runtime size of a VLA member named by a sizeof operand.
 * The member's static size is 0 (placeholder layout); its runtime size
 * is the dimension captured at the struct definition (NODE_VLA_DIM_SLOT,
 * as in zc_vla_struct_size_ast) times the element size. Operand shapes:
 * a member chain (ident ('.'|'->') member ...), (*ident) '.' chain, or
 * ident '[' index ']' '.' chain, each optionally wrapped in parens
 * and/or typeof/typeof_unqual. Returns AST_NULL for any other shape. */
static inline ASTRef zc_sizeof_vla_member_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                              size_t operand_pos, size_t pos) {
    size_t at = operand_pos, end = pos;
    for (;;) {
        if (at < end && c->lex.tokens[at].type == TK_LPAREN &&
            end > at + 1 && c->lex.tokens[end - 1].type == TK_RPAREN) {
            at++; end--; continue;
        }
        if (at + 1 < end &&
            (c->lex.tokens[at].type == TK_TYPEOF ||
             c->lex.tokens[at].type == TK_TYPEOF_UNQUAL) &&
            c->lex.tokens[at + 1].type == TK_LPAREN &&
            c->lex.tokens[end - 1].type == TK_RPAREN) {
            at += 2; end--; continue;
        }
        break;
    }
    const char *ident = NULL;
    const char *chain[8];
    int nchain = 0;
    size_t scan = at;
    if (scan + 3 < end && c->lex.tokens[scan].type == TK_LPAREN &&
        c->lex.tokens[scan + 1].type == TK_STAR &&
        c->lex.tokens[scan + 2].type == TK_IDENT &&
        c->lex.tokens[scan + 3].type == TK_RPAREN) {
        ident = c->lex.tokens[scan + 2].str_val;
        scan += 4;
    } else if (scan < end && c->lex.tokens[scan].type == TK_IDENT) {
        ident = c->lex.tokens[scan].str_val;
        scan++;
        if (scan < end && c->lex.tokens[scan].type == TK_LBRACKET) {
            int depth = 0;
            while (scan < end) {
                if (c->lex.tokens[scan].type == TK_LBRACKET) depth++;
                else if (c->lex.tokens[scan].type == TK_RBRACKET && --depth == 0) {
                    scan++;
                    break;
                }
                scan++;
            }
            if (depth != 0) return AST_NULL;
        }
    }
    if (!ident) return AST_NULL;
    while (scan + 1 < end &&
           (c->lex.tokens[scan].type == TK_DOT ||
            c->lex.tokens[scan].type == TK_ARROW) &&
           c->lex.tokens[scan + 1].type == TK_IDENT && nchain < 8) {
        chain[nchain++] = c->lex.tokens[scan + 1].str_val;
        scan += 2;
    }
    if (nchain == 0 || scan != end) return AST_NULL;
    ZeroCCSym *sym = zero_cc_find_local(c, ident);
    if (!sym) return AST_NULL;
    const ZeroCCType *st = NULL;
    if (sym->type.tag == TYPE_PTR) {
        const ZeroCCType *pointee = sym->type.base;
        if (pointee && pointee->struct_name[0])
            st = zero_cc_find_struct(c, pointee->struct_name);
        if (!st) st = pointee;
    } else {
        st = zc_find_vla_struct(&sym->type);
        if (!st) {
            const ZeroCCType *t = &sym->type;
            while (t && t->tag == TYPE_ARRAY) t = t->base;
            if (t && t->struct_name[0]) st = zero_cc_find_struct(c, t->struct_name);
            if (!st) st = t;
        }
    }
    /* Walk intermediate struct members to the struct owning the last. */
    for (int ci = 0; ci + 1 < nchain; ci++) {
        if (!st || !st->members) return AST_NULL;
        const ZeroCCStructMember *m = NULL;
        for (size_t mi = 0; mi < st->member_count; mi++)
            if (strcmp(st->members[mi].name, chain[ci]) == 0) { m = &st->members[mi]; break; }
        if (!m || !m->base) return AST_NULL;
        const ZeroCCType *next = m->base;
        while (next && next->tag == TYPE_ARRAY) next = next->base;
        if (next && next->struct_name[0]) {
            const ZeroCCType *reg = zero_cc_find_struct(c, next->struct_name);
            if (reg) next = reg;
        }
        st = next;
    }
    if (!st || !st->is_vla_struct || !st->members) return AST_NULL;
    uint32_t vla_idx = 0;
    for (size_t mi = 0; mi < st->member_count; mi++) {
        const ZeroCCStructMember *m = &st->members[mi];
        if (m->is_vla && strcmp(m->name, chain[nchain - 1]) == 0) {
            ASTRef dim = zero_cc_ast_alloc_node(arena, NODE_VLA_DIM_SLOT);
            ZeroCCASTNode *dn = zero_cc_ast_get(arena, dim);
            dn->s.str = st->struct_name;
            dn->s_len = strlen(dn->s.str);
            dn->desig_idx = vla_idx;
            dn->left = (ASTRef)m->vla_dim;
            if (m->vla_elem_size > 1)
                return zc_vla_size_binop(arena, dim,
                                         zc_vla_size_const(arena, (int64_t)m->vla_elem_size),
                                         TK_STAR);
            return dim;
        }
        if (m->is_vla) vla_idx++;
    }
    return AST_NULL;
}

/* Sprint 1440: a member whose specifier type is a variably-modified
 * typedef (`typedef int T[n]; struct S { int a; T b[n]; };`, c-torture
 * pr41935) is itself a VLA member. The typedef type's `size` is only
 * the static factor (element size times constant dims), so laying the
 * member out from base_size alone made it one element at the wrong
 * alignment. Collect the chain's runtime bounds; the member's runtime
 * dimension is their product (times any runtime declarator bound) and
 * its vla_elem_size is the static factor times the constant declarator
 * dims. Bounds were captured at the typedef declaration (Sprint 1067),
 * so re-evaluating the product at the struct definition reads the
 * captured values, not the current dimension variables. */
static inline bool zc_member_vm_typedef_dims(const ZeroCCType *td, ASTRef *dims, int *ndims) {
    *ndims = 0;
    if (!td || td->tag != TYPE_ARRAY) return false;
    bool vm = false;
    for (const ZeroCCType *t = td; t && t->tag == TYPE_ARRAY; t = t->base) {
        if (!t->is_vla) continue;
        if (!t->vla_dim_tu) return false;
        vm = true;
        if (*ndims < 8) dims[(*ndims)++] = (ASTRef)t->vla_dim_tu;
    }
    return vm;
}

static inline ASTRef zc_member_vm_dim_product(ZeroCCASTArena *tua, const ASTRef *dims,
                                       int ndims, ASTRef extra) {
    ASTRef prod = AST_NULL;
    for (int i = 0; i < ndims; i++) {
        if (prod == AST_NULL) { prod = dims[i]; continue; }
        ASTRef bin = zero_cc_ast_alloc_node(tua, NODE_BINOP);
        ZeroCCASTNode *bn = zero_cc_ast_get(tua, bin);
        bn->left = prod;
        bn->right = dims[i];
        bn->aux.op = (uint32_t)TK_STAR;
        prod = bin;
    }
    if (extra != AST_NULL) {
        if (prod == AST_NULL) return extra;
        ASTRef bin = zero_cc_ast_alloc_node(tua, NODE_BINOP);
        ZeroCCASTNode *bn = zero_cc_ast_get(tua, bin);
        bn->left = prod;
        bn->right = extra;
        bn->aux.op = (uint32_t)TK_STAR;
        prod = bin;
    }
    return prod;
}

/* Fold a VM typedef member into the VLA-member model: combined runtime
 * dimension in *out_expr, static-factor element size in *out_elem.
 * Returns false when td is not variably modified; a union member is
 * diagnosed (same as a runtime declarator bound in a union). */
static inline bool zc_member_fold_vm_typedef(ZeroCCCompiler *c, ZeroCCASTArena *tua,
                                             const ZeroCCType *td, bool is_union,
                                             bool decl_vla, ASTRef decl_expr,
                                             size_t base_size, size_t elem_count,
                                             size_t *out_elem, ASTRef *out_expr) {
    ASTRef dims[8];
    int ndims = 0;
    if (!zc_member_vm_typedef_dims(td, dims, &ndims)) return false;
    if (is_union) {
        diag_report_error_at_token(c,
            "union member with variably-modified type is not supported");
        return true;
    }
    *out_elem = base_size * (elem_count / (decl_vla ? 2 : 1));
    *out_expr = zc_member_vm_dim_product(tua, dims, ndims,
                                         decl_vla ? decl_expr : AST_NULL);
    return true;
}

#endif /* ZERO_CC_PARSER_VLA_STRUCT_H */
