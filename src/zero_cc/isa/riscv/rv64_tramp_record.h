/* RV64 nested-function stubs: a record that arrives in FP registers (LP64D)
 * is rebuilt in the stub frame, then passed on in the nested function's
 * integer convention. Shared by the raw and assembly-text stubs. */
#ifndef ZERO_CC_ISA_RV64_TRAMP_RECORD_H
#define ZERO_CC_ISA_RV64_TRAMP_RECORD_H

#include "zero_cc/ir/lowering/abi_value_layout.h"

#define ZC_RV_TRAMP_IMAGE_SRC 7

typedef struct {
    struct { int src, dst; uint8_t size; } copy[ZERO_CC_TRAMP_MAX_UNITS];
    int n, bytes;
} ZcRvTrampImage;

/* Consume the entry registers of one record parameter. Returns its image
 * position (relative to the image area), or 0 when it uses the integer
 * convention. Word w of the image is at position - 8*w below s0. */
static inline int zc_rv_tramp_record(ZeroCCCompiler *c, const ZeroCCType *t, int gpr_off,
                                     int fp_off, int *e_gpr, int *e_fp, ZcRvTrampImage *img) {
    if (c->tgt.isa != ISA_RISCV64 || t->tag != TYPE_STRUCT || t->size > 16 || !c->sem_ctx)
        return 0;
    ZcHfaLayout l = zc_hfa_layout_ti(c, zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t),
                                     ZC_HFA_FIXED_ARG);
    if (!zc_rv64_fp_record_fits(&l.rv, *e_fp, *e_gpr, 8, 8) ||
        img->n + (int)l.rv.n > ZERO_CC_TRAMP_MAX_UNITS) return 0;
    int top = img->bytes += 16;
    for (unsigned i = 0; i < l.rv.n; ++i) {
        ZcRv64Leaf leaf = l.rv.leaf[i];
        img->copy[img->n].src = leaf.fp ? fp_off + 16 * (*e_fp)++ : gpr_off + 8 * (*e_gpr)++;
        img->copy[img->n].dst = top - leaf.off;
        img->copy[img->n++].size = leaf.size;
    }
    return top;
}

/* Put the image area below everything else in the stub frame. */
static inline void zc_rv_tramp_place_image(ZcRvTrampImage *img, ZeroCCTrampUnit *u, int n,
                                           size_t base) {
    for (int i = 0; i < img->n; ++i) img->copy[i].dst += (int)base;
    for (int i = 0; i < n; ++i)
        if (u[i].src == ZC_RV_TRAMP_IMAGE_SRC) {
            u[i].src = 3;
            u[i].src_off += (int)base;
        }
}

#endif
