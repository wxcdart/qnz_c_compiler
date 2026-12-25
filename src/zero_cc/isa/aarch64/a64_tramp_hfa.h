/* AArch64 nested-function stubs: HFA arguments arriving through a pointer.
 * An indirect caller cannot know the target is nested, so it passes an HFA
 * the AAPCS64 way (one SIMD register per member, or its packed image on the
 * stack). The nested function itself keeps the internal GPR/hidden-pointer
 * convention, so the stub rebuilds each HFA object in its frame and hands
 * that on. Shared by the machine-code and text-asm stub emitters. */
#ifndef ZERO_CC_ISA_A64_TRAMP_HFA_H
#define ZERO_CC_ISA_A64_TRAMP_HFA_H

#include "zero_cc/ir/lowering/abi_value_layout.h"

typedef struct {
    unsigned lane_bytes;
    unsigned lanes;  /* 0 = not an HFA */
    unsigned words;  /* packed image size in 8-byte words */
    int reg;         /* first entry SIMD register, -1 = on the stack */
    int stk;         /* first entry stack word when reg < 0 */
    int top;         /* image starts at [x29 - top] */
} ZcA64TrampHfa;

/* Place one user parameter in the entry geometry. Returns false (and leaves
 * the cursors alone) when it is not an HFA. */
static inline bool zc_a64_tramp_hfa_entry(ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                          const ZeroCCType *t, int *fp, int *stack,
                                          ZcA64TrampHfa *out) {
    *out = (ZcA64TrampHfa){0};
    if (!c->sem_ctx || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) ||
        t->is_vla_struct || zero_cc_type_is_vector(t)) return false;
    ZcA64VarHfa h = zc_a64_hfa_classify(
        zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t),
        nf->is_variadic ? ZC_A64_HFA_VARIADIC_RECORD : ZC_A64_HFA_FIXED_ARGUMENT);
    if (!h.lanes) return false;
    out->lane_bytes = h.lane_bytes;
    out->lanes = h.lanes;
    out->words = h.stack_slots;
    out->reg = *fp;
    if (!zc_a64_var_hfa_take_fp(h, fp, 8)) {
        out->reg = -1;
        out->stk = zc_a64_var_hfa_stack_start(h, *stack);
        *stack = out->stk + (int)h.stack_slots;
    }
    return true;
}

/* Reserve a 16-byte aligned image area below `*end` bytes of frame. */
static inline void zc_a64_tramp_hfa_reserve(ZcA64TrampHfa *h, size_t *end) {
    *end += ((size_t)h->words * 8 + 15) & ~(size_t)15;
    h->top = (int)*end;
}

#endif
