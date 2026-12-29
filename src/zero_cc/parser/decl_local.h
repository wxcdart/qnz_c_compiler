/* Local-declaration parsing (Sprint 114 Tier B: implementation moved to
 * decl_local.c - this was a 2,200-line header included into the parser.c
 * translation unit). Only the single cross-file entry point is declared
 * here; everything else is TU-local to decl_local.c. */
#ifndef ZERO_CC_PARSER_DECL_LOCAL_H
#define ZERO_CC_PARSER_DECL_LOCAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "zero_cc/parser/parser.h"
#include "zero_cc/types/types.h"
#include "zero_cc/semantic/decl.h"

void zc_rewrite_storage_auto(ZeroCCCompiler *c, bool file_scope);
bool zero_cc_parse_local_decl(ZeroCCCompiler *c,
                              ZeroCCASTArena *arena,
                              SemContext *ctx,
                              uint32_t line,
                              uint32_t col,
                              ASTRef *out_ref);

/* Give a `T[]` compound literal type the length of the initializer whose
 * brace is at `brace_pos`; other types are left alone. */
void zc_complete_array_from_init(ZeroCCCompiler *c, ZeroCCType *type, size_t brace_pos);
/* Measure (without consuming tokens) the byte size of an unsized-array
 * initializer; see init_measure.c. */
size_t zero_cc_measure_array_init_at(ZeroCCCompiler *c, ZeroCCType *elem,
                                     size_t brace_pos, size_t *out_count);

bool zero_cc_parse_local_labels(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                SemContext *ctx, uint32_t line, uint32_t col, ASTRef *out_ref);

/* Hang a variably modified declaration's runtime bound on its node: a VLA's
 * outermost dimension, or the row bound of a `T (*p)[n]` pointer. */
static inline void zc_decl_note_vla(ZeroCCASTNode *dn, const ZeroCCType *type,
                                    bool has_any_vla, ASTRef outer_dim) {
    if (has_any_vla && type->tag == TYPE_ARRAY) {
        dn->flags |= NODE_DECL_IS_VLA;
        dn->right = outer_dim;
    } else if (type->tag == TYPE_PTR) {
        for (const ZeroCCType *row = type->base; row && row->tag == TYPE_ARRAY; row = row->base) {
            if (!row->is_vla || !row->vla_dim) continue;
            dn->flags |= NODE_DECL_ROW_BOUND;
            dn->right = (ASTRef)row->vla_dim;
            break;
        }
    }
}

/* A nested body is re-parsed later; it still sees these `__label__` names. */
void zc_save_local_labels(ZeroCCCompiler *c, ZeroCCFunction *nf);
void zc_restore_local_labels(ZeroCCCompiler *c, const ZeroCCFunction *nf);

#endif /* ZERO_CC_PARSER_DECL_LOCAL_H */
