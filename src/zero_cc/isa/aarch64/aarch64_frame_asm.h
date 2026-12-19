#ifndef ZERO_CC_AARCH64_FRAME_ASM_H
#define ZERO_CC_AARCH64_FRAME_ASM_H

#include <stdio.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/isa_backend.h"

/* Prologue: stp x29, x30, [sp, #-16]!, mov x29, sp, sub sp, sp, #frame_size, save callee-saved */
static void aarch64_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
static void aarch64_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
static void aarch64_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) {
    if (c->lowering.is_frameless) return;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;

    size_t aligned_sz = (stack_size + 15) & ~((size_t)15);

    if (c->lowering.frame_align > 16) {
        /* C11 _Alignas(N) realign mode: lower SP to align_down(E-16, N)
         * through x16 (SP cannot take a logical-op destination). Slots
         * are [SP' - k] via frame_delta = frame; epilogue = FP-mode leave.
         * CSR slots are SP-anchored at frame-offset(sp). */
        size_t N = (size_t)c->lowering.frame_align;
        fprintf(out, "\tstp\tx29, x30, [sp, #-16]!\n");
        fprintf(out, "\tmov\tx29, sp\n");
        fprintf(out, "\tmov\tx16, sp\n");
        fprintf(out, "\tand\tx16, x16, #-%zu\n", N);
        fprintf(out, "\tsub\tx16, x29, x16\n");
        fprintf(out, "\tsub\tsp, sp, x16\n");
        if ((size_t)c->lowering.frame_delta > 4095) {
            /* Immediate SUB caps at 4095 (12-bit << 12). */
            fprintf(out, "\tmov\tx16, #0x%zX\n", (size_t)c->lowering.frame_delta);
            fprintf(out, "\tsub\tsp, sp, x16\n");
        } else {
            fprintf(out, "\tsub\tsp, sp, #%zu\n", (size_t)c->lowering.frame_delta);
        }

        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (reg == 29 || reg == 30) continue; /* x29, x30 saved by stp */
            if (!((mask >> reg) & 1u)) continue;
            const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            fprintf(out, "\tstr\t%s, [sp, #%d]\n", reg_name,
                    (int)c->lowering.frame_delta - offset);
        }
        /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling. */
        if (c->lowering.sp_snap_off > 0) {
            fprintf(out, "\tstr\tsp, [sp, #%d]\n",
                    (int)c->lowering.frame_delta - c->lowering.sp_snap_off);
        }
        return;
    }

    if (c->lowering.omit_frame_pointer) {
        /* Option 4: no frame pointer. Save only the return address (16 bytes
         * to keep SP 16-byte aligned); slots are addressed from SP with a
         * delta of `aligned_sz`. */
        size_t adj = c->lowering.aarch64_leaf_adjust ? c->lowering.aarch64_leaf_adjust : aligned_sz;
        if (!c->lowering.aarch64_leaf_adjust)
            fprintf(out, "\tstr\tx30, [sp, #-16]!\n");
        if (adj > 4095) {
            fprintf(out, "\tmov\tx16, #0x%zX\n", adj);
            fprintf(out, "\tsub\tsp, sp, x16\n");
        } else if (adj > 0) {
            fprintf(out, "\tsub\tsp, sp, #%zu\n", adj);
        }

        /* Save callee-saved registers x19..x28 at [sp, #aligned_sz-offset] */
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (reg == 29 || reg == 30) continue; /* Handled by frame setup. */
            if (!((mask >> reg) & 1u)) continue;
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            aarch64_emit_store_asm(c, reg, BE(c)->sp_reg, zero_cc_frame_disp(c, -offset), out);
        }
        /* Sprint 99: SP snapshot + entry-x29 snapshot (x29 is untouched in
         * OFP mode, so it still holds the caller's value). */
        if (c->lowering.sp_snap_off > 0) {
            aarch64_emit_store_asm(c, BE(c)->sp_reg, BE(c)->sp_reg,
                                   zero_cc_frame_disp(c, -c->lowering.sp_snap_off), out);
            if (c->lowering.fp_snap_off > 0) {
                aarch64_emit_store_asm(c, BE(c)->fp_reg, BE(c)->sp_reg,
                                       zero_cc_frame_disp(c, -c->lowering.fp_snap_off), out);
            }
        }
        return;
    }

    /* Frame setup with x29 at top of local frame so negative offsets [x29, #-off] lie above sp */
    fprintf(out, "\tstp\tx29, x30, [sp, #-16]!\n");
    fprintf(out, "\tmov\tx29, sp\n");
    if (aligned_sz > 4095) {
        /* Immediate SUB caps at 4095 (12-bit << 12); large frames (many
         * spilled 128-bit temps) need the register form. (Sprint 109) */
        fprintf(out, "\tmov\tx16, #0x%zX\n", aligned_sz);
        fprintf(out, "\tsub\tsp, sp, x16\n");
    } else if (aligned_sz > 0) {
        fprintf(out, "\tsub\tsp, sp, #%zu\n", aligned_sz);
    }

    /* Save callee-saved registers x19..x28 at [x29, #-offset] (only allocated ones) */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (reg == 29 || reg == 30) continue; /* x29, x30 already saved by stp */
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        fprintf(out, "\tstr\t%s, [x29, #-%d]\n", reg_name, offset);
    }
    /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling. */
    if (c->lowering.sp_snap_off > 0) {
        fprintf(out, "\tstr\tsp, [x29, #-%d]\n", (int)c->lowering.sp_snap_off);
    }
}

static void aarch64_emit_stack_guard_init_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = c->lowering.omit_frame_pointer ? "sp" : "x29";
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    fprintf(out, "\tadrp\tx16, __stack_chk_guard\n");
    fprintf(out, "\tadd\tx16, x16, :lo12:__stack_chk_guard\n");
    fprintf(out, "\tldr\tx16, [x16]\n");
    fprintf(out, "\tstr\tx16, [%s, #%d]\n", base_name, (int)disp);
    fprintf(out, "\tmov\tx16, #0\n");
}

static void aarch64_emit_stack_guard_check_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = c->lowering.omit_frame_pointer ? "sp" : "x29";
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    size_t fn_idx = c->lowering.current_func_idx;
    fprintf(out, "\tldr\tx16, [%s, #%d]\n", base_name, (int)disp);
    fprintf(out, "\tadrp\tx17, __stack_chk_guard\n");
    fprintf(out, "\tadd\tx17, x17, :lo12:__stack_chk_guard\n");
    fprintf(out, "\tldr\tx17, [x17]\n");
    fprintf(out, "\tsubs\tx16, x16, x17\n");
    fprintf(out, "\tb.eq\t.LSP_ok_%zu\n", fn_idx);
    fprintf(out, "\tbl\t__stack_chk_fail\n");
    fprintf(out, ".LSP_ok_%zu:\n", fn_idx);
}

/* Epilogue: restore callee-saved, mov sp, x29, ldp x29, x30, [sp], #16, ret */
static void aarch64_emit_epilogue_asm(ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    if (c->lowering.is_frameless) {
        fprintf(out, "\tret\n");
        return;
    }

    if (c->lowering.omit_frame_pointer && c->lowering.frame_align <= 16) {
        /* Option 4: restore CSRs from [sp, #aligned_sz-offset], raise SP by
         * the frame, restore x30, ret. (_Alignas realign mode falls through
         * to the FP-mode leave: x29 holds the pre-realign base.) */
        size_t aligned_sz = (size_t)c->lowering.frame_delta;
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (reg == 29 || reg == 30) continue;
            if (!((mask >> reg) & 1u)) continue;
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            aarch64_emit_load_asm(c, reg, BE(c)->sp_reg, zero_cc_frame_disp(c, -offset), out);
        }

        size_t adj = c->lowering.aarch64_leaf_adjust ? c->lowering.aarch64_leaf_adjust : aligned_sz;
        if (adj > 4095) {
            fprintf(out, "\tmov\tx16, #0x%zX\n", adj);
            fprintf(out, "\tadd\tsp, sp, x16\n");
        } else if (adj > 0) {
            fprintf(out, "\tadd\tsp, sp, #%zu\n", adj);
        }
        if (!c->lowering.aarch64_leaf_adjust)
            fprintf(out, "\tldr\tx30, [sp], #16\n");
        fprintf(out, "\tret\n");
        return;
    }

    /* Restore callee-saved registers (only allocated ones);
     * _Alignas realign mode: SP-anchored [sp, #frame-offset]. */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (reg == 29 || reg == 30) continue;
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        if (c->lowering.frame_align > 16) {
            fprintf(out, "\tldr\t%s, [sp, #%d]\n", reg_name,
                    (int)c->lowering.frame_delta - offset);
        } else {
            fprintf(out, "\tldr\t%s, [x29, #-%d]\n", reg_name, offset);
        }
    }

    fprintf(out, "\tmov\tsp, x29\n");
    fprintf(out, "\tldp\tx29, x30, [sp], #16\n");
    fprintf(out, "\tret\n");
}

#endif
