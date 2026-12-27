/* xmm6-xmm15 are callee-saved in the Microsoft x64 convention. An ms_abi
 * function compiled for System V keeps them in one frame block at
 * lowering.ms_xmm_off (Sprint 1345). PE -fseh has its own saves. */
#ifndef ZERO_CC_X86_MS_XMM_H
#define ZERO_CC_X86_MS_XMM_H

#include <stdio.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/x86/x86_64_internal.h"

enum { ZC_MS_XMM_FIRST = 6, ZC_MS_XMM_COUNT = 10, ZC_MS_XMM_BYTES = 10 * 16 };

static inline int32_t zc_ms_xmm_disp(const ZeroCCCompiler *c, int i) {
    return zero_cc_frame_disp(c, -(c->lowering.ms_xmm_off - 16 * i));
}

static inline void zc_ms_xmm_save(ZeroCCCompiler *c) {
    if (!c->lowering.ms_xmm_off) return;
    for (int i = 0; i < ZC_MS_XMM_COUNT; i++)
        x86_emit_vstore(c, ZC_MS_XMM_FIRST + i, zero_cc_frame_base_reg(c), zc_ms_xmm_disp(c, i));
}

static inline void zc_ms_xmm_restore(ZeroCCCompiler *c) {
    if (!c->lowering.ms_xmm_off) return;
    for (int i = 0; i < ZC_MS_XMM_COUNT; i++)
        x86_emit_vload(c, ZC_MS_XMM_FIRST + i, zero_cc_frame_base_reg(c), zc_ms_xmm_disp(c, i));
}

static inline void zc_ms_xmm_save_asm(ZeroCCCompiler *c, FILE *out) {
    if (!c->lowering.ms_xmm_off) return;
    const char *base = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    for (int i = 0; i < ZC_MS_XMM_COUNT; i++)
        fprintf(out, "\tmovups\t%%xmm%d, %d(%%%s)\n", ZC_MS_XMM_FIRST + i,
                (int)zc_ms_xmm_disp(c, i), base);
}

static inline void zc_ms_xmm_restore_asm(ZeroCCCompiler *c, FILE *out) {
    if (!c->lowering.ms_xmm_off) return;
    const char *base = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    for (int i = 0; i < ZC_MS_XMM_COUNT; i++)
        fprintf(out, "\tmovups\t%d(%%%s), %%xmm%d\n", (int)zc_ms_xmm_disp(c, i), base,
                ZC_MS_XMM_FIRST + i);
}

#endif
