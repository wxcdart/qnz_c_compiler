/* Per-function machine prologue. Included once by mc.c. */
#ifndef ZERO_CC_LOWERING_MC_PROLOGUE_H
#define ZERO_CC_LOWERING_MC_PROLOGUE_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/isa/x86/x86_ms_xmm.h"

static void zc_mc_save_csrs(ZeroCCCompiler *c, ZeroCCSehPrologue *seh) {
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
    if (mask && BE(c)->conv && BE(c)->conv->callee_saved_gpr && BE(c)->core.emit_store) {
        const int *callee_regs = BE(c)->conv->callee_saved_gpr;
        const int32_t *slot_offsets = BE(c)->conv->callee_save_slot_offsets;
        int count = BE(c)->conv->callee_saved_gpr_count;
        for (int i = 0; i < count; i++) {
            int reg = callee_regs[i];
            if ((mask >> reg) & 1u) {
                int32_t slot = slot_offsets ? slot_offsets[i] : (8 + (i * 8));
                int32_t disp = zc_seh_csr_disp(c, slot);
                BE(c)->core.emit_store(c, reg, zc_seh_csr_base(c), disp);
                if (seh && seh->recorded) {
                    size_t n = seh->save_count++;
                    seh->saves[n].code_end = me_get_offset(c) - seh->start;
                    seh->saves[n].reg = (uint8_t)reg;
                    seh->saves[n].stack_offset = (uint32_t)(disp + seh->frame_offset);
                }
            }
        }
    }
    zc_ms_xmm_save(c);
    if (seh && seh->recorded) {
        x86_win64_xmm_save(c, seh);
        seh->length = me_get_offset(c) - seh->start;
    }
}

/* Emit function prologue directly (without IR instruction) */
void emit_prologue_mc(ZeroCCCompiler *c, size_t frame_size) {
    /* Use the backend's emit_prologue function */
    if (BE(c)->core.emit_prologue) {
        BE(c)->core.emit_prologue(c, frame_size, 0);
    }
    ZeroCCSehPrologue *seh = zc_win64_seh(c) ? &c->syms.functions[c->lowering.current_func_idx].seh : NULL;
    bool recorded = seh && seh->recorded;
    if (recorded) {
        zc_mc_save_csrs(c, seh);
        x86_win64_seh_body_stack(c, seh);
    }
    if (c->lowering.has_stack_protector && BE(c)->core.emit_stack_guard_init) {
        BE(c)->core.emit_stack_guard_init(c, c->lowering.canary_stack_off);
    }
    /* Sprint 99: snapshot the body-time SP (after frame setup, before any
     * VLA adjustment) for nonlocal-goto pair marshalling. */
    if (c->lowering.sp_snap_off > 0 && BE(c)->core.emit_store) {
        int32_t sd = zero_cc_frame_disp(c, -c->lowering.sp_snap_off);
        BE(c)->core.emit_store(c, BE(c)->sp_reg, zero_cc_frame_base_reg(c), sd);
        /* Frame-pointer-omitted functions never touch the FP register,
         * so here it still holds the caller's (entry-time) value. Keep it:
         * a nonlocal-goto landing point must re-establish that value after
         * the foreign jump overwrites the register with the target anchor,
         * otherwise the caller's frame pointer is clobbered when this
         * function returns (the OFP epilogue has no `leave`). */
        if (c->lowering.fp_snap_off > 0 && c->lowering.omit_frame_pointer) {
            int32_t fd = zero_cc_frame_disp(c, -c->lowering.fp_snap_off);
            BE(c)->core.emit_store(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c), fd);
        }
    }
    if (!recorded) zc_mc_save_csrs(c, seh);
}

#endif
