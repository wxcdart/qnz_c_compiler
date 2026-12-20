#ifndef ZERO_CC_LOWERING_EXPR_INTERNAL_H
#define ZERO_CC_LOWERING_EXPR_INTERNAL_H

#include "zero_cc/ir/lowering/internal.h"

/* Expression cases split out of lower_expr_body (the lowering/expr folder). */
int zc_lower_expr_int(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_vla_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_vla_dim_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_bool(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_nullptr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_float(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_string(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_label_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_ident(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_ternary(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_compound_lit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_stmt_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_index(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);
int zc_lower_expr_member(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node);

/* Helpers shared between expr.c and the expr folder. */
int ast_expr_is_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
bool zc_type_offset_is_float(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_float128(const ZeroCCCompiler *c, const ZeroCCType *t, size_t off);
int zc_type_offset_decimal_width(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_decimal128(const ZeroCCType *t, size_t off);
ZeroTypeTag zc_type_offset_int128_tag(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_half(const ZeroCCType *t, size_t off);
bool zc_type_offset_is_bf16(const ZeroCCType *t, size_t off);
int zc_half_init_bits(ZeroCCCompiler *c, int val_temp);
int zc_bf16_init_bits(ZeroCCCompiler *c, int val_temp);
int zc_f128_new_obj(ZeroCCCompiler *c);

/* Flag/tag agreement check at every expression boundary: the producer-side
 * invariant that the side-channel flags match the semantic type of the temp
 * just produced. Mismatches are the "consumer must remember the producer's
 * type" bug class - slice 1 reports them, slice 2 makes the tags the source
 * of truth. Never fatal (no behavior change); the hard gate is
 * tools/type_tag_verifier.py. */
static inline void zc_temp_tag_check_flags(ZeroCCCompiler *c, uint32_t t) {
    uint8_t cls = zc_tag_class(zc_temp_tag(c, t));
    bool bad = c->expr.is_float
               ? cls != ZC_TAGCLS_FLOAT
               : c->expr.is_128
                 ? !(cls == ZC_TAGCLS_INT128 || cls == ZC_TAGCLS_UINT128)
                 : (cls == ZC_TAGCLS_FLOAT || cls == ZC_TAGCLS_INT128 ||
                    cls == ZC_TAGCLS_UINT128);
    if (!bad) return;
    size_t n = ++c->ir.type_tag_mismatches;
    /* Report at 1st, 10th, 100th, ... mismatch (log-rate-limited). */
    size_t p = 1;
    while (p < n) p *= 10;
    if (p == n) {
        const ZeroCCFunction *fn = zero_cc_get_current_fn(c);
        const char *tu = c->lex.source_filename;
        fprintf(stderr,
            "type-tag check: %zu flag/type mismatches so far "
            "(temp r%u: class=%u float=%d t128=%d) [tu=%s function=%s]\n",
            n, (unsigned)t, (unsigned)cls, (int)c->expr.is_float,
            (int)c->expr.is_128, tu && *tu ? tu : "<unknown>",
            fn && fn->name[0] ? fn->name : "<unknown>");
    }
}

#endif
