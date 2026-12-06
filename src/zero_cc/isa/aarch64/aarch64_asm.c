/*
 * AArch64 Assembly Emitter
 * ISA-specific assembly emission for GNU Assembler (GAS) syntax
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"

/* Hardware register names for AArch64 (indexed by hardware number) */
static const char *aarch64_hw_reg_names[] = {
    "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
    "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
    "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23",
    "x24", "x25", "x26", "x27", "x28", "x29", "x30", "sp"
};

/* Get register name by hardware number */
static const char *aarch64_get_hw_reg_name(int phys_reg) {
    if (phys_reg >= 0 && phys_reg < 32) {
        return aarch64_hw_reg_names[phys_reg];
    }
    return "x0";  /* Default */
}

/* Get vector register name by index */
static const char *aarch64_get_vec_reg_name(int vec_reg_idx) {
    static const char *const aarch64_vec_names[] = {
        "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
        "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15",
        "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
        "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"
    };
    if (vec_reg_idx < 0 || vec_reg_idx >= 32) {
        return "v0";  /* Default to v0 for invalid */
    }
    return aarch64_vec_names[vec_reg_idx];
}

/* Prologue: stp x29, x30, [sp, #-16]!, mov x29, sp, sub sp, sp, #frame_size, save callee-saved */
static void aarch64_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
static void aarch64_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
static void aarch64_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) {
    if (c->lowering.is_frameless) return;
    FILE *out = c->asm_out ? c->asm_out : stdout;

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
        fprintf(out, "\tstr\tx30, [sp, #-16]!\n");
        if (aligned_sz > 4095) {
            fprintf(out, "\tmov\tx16, #0x%zX\n", aligned_sz);
            fprintf(out, "\tsub\tsp, sp, x16\n");
        } else if (aligned_sz > 0) {
            fprintf(out, "\tsub\tsp, sp, #%zu\n", aligned_sz);
        }

        /* Save callee-saved registers x19..x28 at [sp, #aligned_sz-offset] */
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (reg == 29 || reg == 30) continue; /* x29, x30 already saved by str */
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
    FILE *out = c->asm_out ? c->asm_out : stdout;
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

        if (aligned_sz > 4095) {
            fprintf(out, "\tmov\tx16, #0x%zX\n", aligned_sz);
            fprintf(out, "\tadd\tsp, sp, x16\n");
        } else if (aligned_sz > 0) {
            fprintf(out, "\tadd\tsp, sp, #%zu\n", aligned_sz);
        }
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

/* MOV_IMM: mov dst, #imm */
static void aarch64_emit_mov_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    /* A single `mov` only accepts a 12-bit value (optionally rotated by an even
     * number of bits). For an arbitrary 64-bit constant we must build it from
     * 16-bit chunks with MOVZ (bit 0) + MOVK (higher chunks). (Sprint 41) */
    uint64_t v = (uint64_t)imm;
    uint32_t w0 = (uint32_t)(v & 0xFFFF);
    uint32_t w1 = (uint32_t)((v >> 16) & 0xFFFF);
    uint32_t w2 = (uint32_t)((v >> 32) & 0xFFFF);
    uint32_t w3 = (uint32_t)((v >> 48) & 0xFFFF);
    fprintf(out, "\tmovz\t%s, #%u\n", dst_name, w0);
    if (w1 || w2 || w3) fprintf(out, "\tmovk\t%s, #%u, lsl #16\n", dst_name, w1);
    if (w2 || w3)       fprintf(out, "\tmovk\t%s, #%u, lsl #32\n", dst_name, w2);
    if (w3)             fprintf(out, "\tmovk\t%s, #%u, lsl #48\n", dst_name, w3);
}

/* MOV_REG: mov dst, src */
static void aarch64_emit_mov_reg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmov\t%s, %s\n", dst_name, src_name);
}

/* LOAD: ldr dst, [base, #offset] */
static void aarch64_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset < -256 || (offset > 255 && (offset % 8 != 0 || offset > 32760))) {
        int32_t abs_off = offset < 0 ? -offset : offset;
        if (abs_off > 4095) {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            if (offset < 0) fprintf(out, "\tsub\tx16, %s, x16\n", base_name);
            else fprintf(out, "\tadd\tx16, %s, x16\n", base_name);
        } else {
            if (offset < 0) {
                fprintf(out, "\tsub\tx16, %s, #%d\n", base_name, -offset);
            } else {
                fprintf(out, "\tadd\tx16, %s, #%d\n", base_name, offset);
            }
        }
        fprintf(out, "\tldr\t%s, [x16]\n", dst_name);
    } else {
        fprintf(out, "\tldr\t%s, [%s, #%d]\n", dst_name, base_name, offset);
    }
}

/* STORE: str src, [base, #offset] */
static void aarch64_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset < -256 || (offset > 255 && (offset % 8 != 0 || offset > 32760))) {
        int32_t abs_off = offset < 0 ? -offset : offset;
        if (abs_off > 4095) {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            if (offset < 0) fprintf(out, "\tsub\tx16, %s, x16\n", base_name);
            else fprintf(out, "\tadd\tx16, %s, x16\n", base_name);
        } else {
            if (offset < 0) {
                fprintf(out, "\tsub\tx16, %s, #%d\n", base_name, -offset);
            } else {
                fprintf(out, "\tadd\tx16, %s, #%d\n", base_name, offset);
            }
        }
        fprintf(out, "\tstr\t%s, [x16]\n", src_name);
    } else {
        fprintf(out, "\tstr\t%s, [%s, #%d]\n", src_name, base_name, offset);
    }
}

/* ADD: add dst, src1, src2 */
static void aarch64_emit_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tadd\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* SUB: sub dst, src1, src2 */
static void aarch64_emit_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tsub\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* MUL: mul dst, src1, src2 */
static void aarch64_emit_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tmul\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* DIV: sdiv/udiv dst, src1, src2 */
static void aarch64_emit_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    const char *op = c->lowering.div_is_unsigned ? "udiv" : "sdiv";
    fprintf(out, "\t%s\t%s, %s, %s\n", op, dst_name, src1_name, src2_name);
}

/* MOD: dst = src1 % src2 (signed/unsigned)
 * tmp = src1 / src2 ;  dst = src1 - tmp * src2
 * Uses x16 (IP0), a caller-saved intra-procedural scratch register that the
 * register allocator does not assign to variables (mirrors aarch64.c emit_mod). */
static void aarch64_emit_mod_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    const char *op = c->lowering.div_is_unsigned ? "udiv" : "sdiv";
    fprintf(out, "\t%s\tx16, %s, %s\n", op, src1_name, src2_name);
    fprintf(out, "\tmsub\t%s, x16, %s, %s\n", dst_name, src2_name, src1_name);
}

/* AND: and dst, src1, src2 */
static void aarch64_emit_and_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tand\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* OR: orr dst, src1, src2 */
static void aarch64_emit_or_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\torr\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* XOR: eor dst, src1, src2 */
static void aarch64_emit_xor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\teor\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* LSL: lsl dst, src, shift */
static void aarch64_emit_shl_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tlsl\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* LSR: lsr dst, src, shift */
static void aarch64_emit_shr_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tlsr\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* ASR: asr dst, src, shift */
static void aarch64_emit_sar_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tasr\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* SEXT/ZEXT: sxtb/sxth/sxtw, uxtb/uxth/uxtw.
 * SXTB/SXTH/UXTB/UXTH use 32-bit (w) registers for both operands.
 * SXTW/UXTW extend a 32-bit value into a 64-bit register:
 * the destination is an X register and the SOURCE is a W register
 * (AArch64: SXTW Xd, Wn / UXTW Xd, Wn) - using an X register for the
 * source is an assembler error. */
static void aarch64_emit_extend_asm(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark"; 8+ = zero-extend
         * flag): at most a move is needed. */
        if (dst != src)
            fprintf(out, "\tmov\t%s, %s\n", dst_name, src_name);
        return;
    }
    const char *mnem;
    if (width == 1) mnem = sign ? "sxtb" : "uxtb";
    else if (width == 2) mnem = sign ? "sxth" : "uxth";
    else mnem = sign ? "sxtw" : "uxtw";
    if (width <= 2) {
        fprintf(out, "\t%s\tw%s, w%s\n", mnem, dst_name + 1, src_name + 1);
    } else {
        fprintf(out, "\t%s\tx%s, w%s\n", mnem, dst_name + 1, src_name + 1);
    }
}

/* CMP: cmp src1, src2 */
static void aarch64_emit_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tcmp\t%s, %s\n", src1_name, src2_name);
}

/* COND_SET: cset dst, cond */
static void aarch64_emit_cond_set_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    /* For FP (cond 6-9), use IEEE-correct FP condition codes:
     * mi (N=1), ls (C=0|Z=1), gt (Z=0&N=V), ge (N=V)
     * 10=eq, 11=ne, 12=vs (unord), 13=vc (ord) */
    const char *cc[] = {"lt", "le", "gt", "ge", "eq", "ne", "mi", "ls", "gt", "ge", "eq", "ne", "vs", "vc"};
    if (cond < 0 || cond > 13) return;
    fprintf(out, "\tcset\t%s, %s\n", dst_name, cc[cond]);
}

/* NEG: neg dst, src */
static void aarch64_emit_neg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tneg\t%s, %s\n", dst_name, src_name);
}

/* ADD_IMM: add dst, #imm (Sprint 40: was missing from -S) */
static void aarch64_emit_add_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tadd\t%s, %s, #%ld\n", dst_name, dst_name, (long)imm);
}

/* SUB_IMM: sub dst, #imm */
static void aarch64_emit_sub_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tsub\t%s, %s, #%ld\n", dst_name, dst_name, (long)imm);
}

/* INC: add dst, #1 */
static void aarch64_emit_inc_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tadd\t%s, %s, #1\n", dst_name, dst_name);
}

/* DEC: sub dst, #1 */
static void aarch64_emit_dec_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tsub\t%s, %s, #1\n", dst_name, dst_name);
}

/* NOT: mvn dst, src */
static void aarch64_emit_not_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmvn\t%s, %s\n", dst_name, src_name);
}

/* LEA: add/sub dst, base, #offset */
static void aarch64_emit_lea_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int32_t abs_off = (offset < 0) ? -offset : offset;
    if (abs_off > 4095) {
        fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
        if (offset < 0) {
            fprintf(out, "\tsub\t%s, %s, x16\n", dst_name, base_name);
        } else {
            fprintf(out, "\tadd\t%s, %s, x16\n", dst_name, base_name);
        }
    } else {
        if (offset < 0) {
            fprintf(out, "\tsub\t%s, %s, #%d\n", dst_name, base_name, -offset);
        } else {
            fprintf(out, "\tadd\t%s, %s, #%d\n", dst_name, base_name, offset);
        }
    }
}

/* DEREF: ldr dst, [src] */
static void aarch64_emit_deref_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tldr\t%s, [%s]\n", dst_name, src_name);
}

/* PARAM_SAVE_INT: save incoming integer parameter (or x8 sret pointer) to -offset(%%fp) (or SP+delta) */
static void aarch64_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
static void aarch64_emit_param_save_int_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out) {
    if (reg_idx < 0 || reg_idx > 8) return;
    aarch64_emit_store_asm(c, reg_idx, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -offset), out);
}

/* PARAM_SAVE_FP: save incoming FP parameter d0..d7 to -offset(%fp) (or SP+delta) */
static void aarch64_emit_param_save_fp_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out) {
    if (reg_idx < 0 || reg_idx >= 8) return;
    int32_t disp = zero_cc_frame_disp(c, -offset);
    if (is_single == 5) {
        /* _Float16 parameter: store only the low 16 bits. */
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        if (disp != 0) fprintf(out, "\tstr\th%d, [%s, #%d]\n", reg_idx, base_name, (int)disp);
        else fprintf(out, "\tstr\th%d, [%s]\n", reg_idx, base_name);
    } else if (is_single) {
        /* Sprint 115m: raw low-32 store - the incoming register's low 32
         * bits ARE the ABI float pattern (no fcvt narrow). */
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        if (disp != 0) fprintf(out, "\tstr\ts%d, [%s, #%d]\n", reg_idx, base_name, (int)disp);
        else fprintf(out, "\tstr\ts%d, [%s]\n", reg_idx, base_name);
    } else {
        aarch64_emit_store_fp_asm(c, reg_idx, zero_cc_frame_base_reg(c), disp, out);
    }
}

/* CALL - Full AArch64 AAPCS64 compliance (including x8 sret and indirect blr calls) */
static void aarch64_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out) {
    static const char *int_arg_regs[] = {"x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7"};
    static const char *fp_arg_regs[] = {"d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7"};

    int int_arg_idx = 0;
    int fp_arg_idx = 0;
    int indirect_temp = -1;
    int sret_temp = -1;
    int int_src_regs[8];
    int int_arg_temps[IR_CALL_MAX_ARGS];
    int total_int_count = 0;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;

    for (int i = 0; i < arg_count; i++) {
        int temp = arg_temps[i];
        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        const char *reg_name = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                   ? BE(c)->regs->fp_regs[phys_reg]
                                   : BE(c)->core.get_vec_reg_name(phys_reg);
        int arg_is_fp = is_fp ? is_fp[i] : 0;

        if (arg_is_fp == 2) {
            indirect_temp = temp;
        } else if (arg_is_fp == 3) {
            sret_temp = temp;
        } else if (arg_is_fp == 1 && (stack_pos ? stack_pos[i] : 255) >= 255 && fp_arg_idx < 8) {
            /* FP args go in d0..d7 (the 64-bit view of v0..v7) per AAPCS64.
             * FP args beyond d7 are stack args (handled below). */
            int fp_arg_reg = backend_get_fp_arg_reg(BE(c), fp_arg_idx);
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                if (BE(c)->core.emit_load_fp_asm && fp_arg_reg >= 0) {
                    BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
                }
            } else if (phys_reg >= 0) {
                fprintf(out, "\tfmov\t%s, d%s\n", fp_arg_regs[fp_arg_idx], reg_name + 1);
            }
            fp_arg_idx++;
        } else if (arg_is_fp == 0) {
            int_arg_temps[total_int_count++] = temp;
            if (int_arg_idx < 8) {
                int_src_regs[int_arg_idx++] = phys_reg;
            }
        }
    }

    /* Save indirect callee into x10 before clobbering argument registers */
    if (!func_name && indirect_temp >= 0) {
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, indirect_temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            BE(c)->core.emit_load_asm(c, 10 /* x10 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
        } else {
            int r_callee = regalloc_get_reg_for_temp(&c->regalloc, indirect_temp);
            fprintf(out, "\tmov\tx10, %s\n", BE(c)->core.get_hw_reg_name(r_callee));
        }
    }

    /* Save AAPCS64 sret pointer into x8 before clobbering argument registers */
    if (sret_temp >= 0) {
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, sret_temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            BE(c)->core.emit_load_asm(c, 8 /* x8 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
        } else {
            int r_sret = regalloc_get_reg_for_temp(&c->regalloc, sret_temp);
            fprintf(out, "\tmov\tx8, %s\n", BE(c)->core.get_hw_reg_name(r_sret));
        }
    }

    /* Stack args (from stack_pos): integer args beyond x0..x7 AND FP args
     * beyond d0..d7, in original argument order. Allocate a 16-byte aligned
     * area, slot k at [sp + k*8]. FP slots use the 64-bit d-precision store
     * (float args read back as their low 32 bits by the callee). */
    int n_stack = 0;
    int stack_pos_list[IR_CALL_MAX_ARGS];
    for (int i = 0; i < arg_count && i < IR_CALL_MAX_ARGS; i++) {
        int arg_pos = stack_pos ? stack_pos[i] : 255;
        if (arg_pos < 255 && arg_pos < IR_CALL_MAX_ARGS) {
            stack_pos_list[arg_pos] = i;
            if (arg_pos + 1 > n_stack) n_stack = arg_pos + 1;
        }
    }
    int legacy_n_stack = (!stack_pos && total_int_count > 8) ? total_int_count - 8 : 0;
    int stack_alloc = 0;
    if (stack_pos) {
        stack_alloc = ((n_stack * 8) + 15) & ~15;
        if (n_stack > 0) {
            fprintf(out, "\tsub\tsp, sp, #%d\n", stack_alloc);
            for (int pos = 0; pos < n_stack; pos++) {
                int i = stack_pos_list[pos];
                int arg_is_fp = is_fp ? is_fp[i] : 0;
                if (arg_is_fp == 1) {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                    fprintf(out, "\tstr\td%d, [sp, #%d]\n",
                            (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs) ? phys_reg : 0, pos * 8);
                } else {
                    int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                    if (sp >= 0) {
                        int32_t off = spill_base_offset + (sp + 1) * 8;
                        BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                        fprintf(out, "\tstr\tx9, [sp, #%d]\n", pos * 8);
                    } else {
                        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                        fprintf(out, "\tstr\t%s, [sp, #%d]\n", BE(c)->core.get_hw_reg_name(phys_reg), pos * 8);
                    }
                }
            }
        }
    } else {
        /* Legacy: int args beyond 8, in order (old behaviour) */
        n_stack = legacy_n_stack;
        stack_alloc = ((n_stack * 8) + 15) & ~15;
        if (n_stack > 0) {
            fprintf(out, "\tsub\tsp, sp, #%d\n", stack_alloc);
            for (int a = 8; a < total_int_count; a++) {
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_arg_temps[a]);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                    fprintf(out, "\tstr\tx9, [sp, #%d]\n", (a - 8) * 8);
                } else {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, int_arg_temps[a]);
                    fprintf(out, "\tstr\t%s, [sp, #%d]\n", BE(c)->core.get_hw_reg_name(phys_reg), (a - 8) * 8);
                }
            }
        }
    }

    /* Parallel move of integer arguments via stack push/pop so x0..x7 don't clobber each other */
    if (int_arg_idx > 0) {
        int alloc_bytes = ((int_arg_idx * 8) + 15) & ~15;
        fprintf(out, "\tsub\tsp, sp, #%d\n", alloc_bytes);
        for (int a = 0; a < int_arg_idx; a++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_arg_temps[a]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc + alloc_bytes), out);
                fprintf(out, "\tstr\tx9, [sp, #%d]\n", a * 8);
            } else {
                fprintf(out, "\tstr\t%s, [sp, #%d]\n", BE(c)->core.get_hw_reg_name(int_src_regs[a]), a * 8);
            }
        }
        for (int a = 0; a < int_arg_idx; a++) {
            fprintf(out, "\tldr\t%s, [sp, #%d]\n", int_arg_regs[a], a * 8);
        }
        fprintf(out, "\tadd\tsp, sp, #%d\n", alloc_bytes);
    }

    if (!func_name && indirect_temp >= 0) {
        fprintf(out, "\tblr\tx10\n");
    } else if (func_name) {
        fprintf(out, "\tbl\t%s\n", func_name);
    }

    /* Clean up stack arguments after call */
    if (n_stack > 0) {
        fprintf(out, "\tadd\tsp, sp, #%d\n", stack_alloc);
    }
}

/* RET: ret */
static void aarch64_emit_ret_asm(ZeroCCCompiler *, FILE *out) {
    fprintf(out, "\tret\n");
}

/* OS syscall (GAS text form). Same ABI and clobber logic as
 * aarch64_emit_syscall in aarch64.c: number in x8, args 1-6 in x0-x5,
 * result in x0 (= VREG_0). The kernel clobbers x0-x17 (x18 preserved), so
 * the clobbered registers that may hold caller values (x1-x8, x11-x15;
 * x8 carries the stub's exit_group number across main) are saved in a
 * 16-byte-aligned stack region before `svc #0` and restored after. The
 * region keeps SP 16-byte aligned as the kernel requires. Spill reloads
 * use x9 (scratch_reg1), the same idiom as aarch64_emit_call_asm. */
static void aarch64_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const char *linux_syscall_reg_names[7] = {"x8", "x0", "x1", "x2", "x3", "x4", "x5"};
    static const int clobbered_live_regs[] = {1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 15};
    static const int n_save = 13;
    static const int save_bytes = ((13 * 8) + 15) & ~15;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 7) ? arg_count : 7;

    /* Save the live values the kernel would clobber (16-byte aligned). */
    fprintf(out, "\tsub\tsp, sp, #%d\n", save_bytes);
    for (int r = 0; r < n_save; r++) {
        fprintf(out, "\tstr\t%s, [sp, #%d]\n",
                BE(c)->core.get_hw_reg_name(clobbered_live_regs[r]), r * 8);
    }
    int32_t extra_sp = save_bytes;

    /* Parallel move of the syscall arguments (same idiom as call_asm). */
    if (n > 0) {
        int alloc_bytes = ((n * 8) + 15) & ~15;
        fprintf(out, "\tsub\tsp, sp, #%d\n", alloc_bytes);
        for (int a = 0; a < n; a++) {
            int temp = arg_temps[a];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp_at(c, -off, extra_sp + alloc_bytes), out);
                fprintf(out, "\tstr\tx9, [sp, #%d]\n", a * 8);
            } else {
                fprintf(out, "\tstr\t%s, [sp, #%d]\n",
                        BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp)), a * 8);
            }
        }
        for (int a = 0; a < n; a++) {
            fprintf(out, "\tldr\t%s, [sp, #%d]\n", linux_syscall_reg_names[a], a * 8);
        }
        fprintf(out, "\tadd\tsp, sp, #%d\n", alloc_bytes);
    }

    fprintf(out, "\tsvc\t#0\n");

    /* Restore the saved registers (reverse order) and free the region. */
    for (int r = n_save - 1; r >= 0; r--) {
        fprintf(out, "\tldr\t%s, [sp, #%d]\n",
                BE(c)->core.get_hw_reg_name(clobbered_live_regs[r]), r * 8);
    }
    fprintf(out, "\tadd\tsp, sp, #%d\n", save_bytes);
}

/* OS clone (SYS_clone = 220). Arguments: flags, child_sp, ptid, tls, ctid */
static void aarch64_emit_clone_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const char *clone_reg_names[5] = {"x0", "x1", "x2", "x3", "x4"};
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 5) ? arg_count : 5;
    if (n > 0) {
        int alloc_bytes = ((n * 8) + 15) & ~15;
        fprintf(out, "\tsub\tsp, sp, #%d\n", alloc_bytes);
        for (int a = 0; a < n; a++) {
            int temp = arg_temps[a];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp_at(c, -off, alloc_bytes), out);
                fprintf(out, "\tstr\tx9, [sp, #%d]\n", a * 8);
            } else {
                fprintf(out, "\tstr\t%s, [sp, #%d]\n",
                        BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp)), a * 8);
            }
        }
        for (int a = 0; a < n; a++) {
            fprintf(out, "\tldr\t%s, [sp, #%d]\n", clone_reg_names[a], a * 8);
        }
        fprintf(out, "\tadd\tsp, sp, #%d\n", alloc_bytes);
    }
    fprintf(out, "\tmov\tx8, #220\n");
    fprintf(out, "\tsvc\t#0\n");
    fprintf(out, "\tcbnz\tx0, 1f\n");
    fprintf(out, "\tmov\tx29, #0\n");
    fprintf(out, "\tldp\tx1, x0, [sp], #16\n");
    fprintf(out, "\tblr\tx1\n");
    fprintf(out, "\tmov\tx8, #93\n");
    fprintf(out, "\tsvc\t#0\n");
    fprintf(out, "\tbrk\t#0\n");
    fprintf(out, "1:\n");
}

/* LABEL: label: */
static void aarch64_emit_label_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "%s:\n", label);
}

/* JMP: b label */
static void aarch64_emit_jmp_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb\t%s\n", label);
}

/* JEQ: b.eq label */
static void aarch64_emit_jeq_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.eq\t%s\n", label);
}

/* zero_san -fsanitize-trap (Sprint 167): the report block on the aarch64
 * trap path (text) - the checked value (in `res`), op and width go into
 * x2/x0/x1, then `bl __zerocsan_report`. The caller emits the brk (and the
 * skip label) after it: the label spans the block automatically, and the
 * per-ISA trap signal is kept. The value move comes first: `res` may be
 * x0/x1, which the immediate moves write. */
static void aarch64asm_emit_san_report_block(ZeroCCCompiler *c, int res,
                                             int width, int op, FILE *out) {
    const char *rn = BE(c)->core.get_hw_reg_name(res);
    fprintf(out, "\tmov\tx2, %s\n", rn);
    fprintf(out, "\tmov\tx0, #%d\n", op);
    fprintf(out, "\tmov\tx1, #%d\n", width);
    fprintf(out, "\tbl\t__zerocsan_report\n");
}

static void aarch64_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out) {
    const char *reg = BE(c)->core.get_hw_reg_name(phys);
    uint32_t check_id = c->asm_san_check_seq++;
    fprintf(out, "\t# AddressSanitizer memory access check\n");
    fprintf(out, "\tlsr\tx16, %s, #3\n", reg);
    fprintf(out, "\tadrp\tx17, __asan_shadow_offset\n");
    fprintf(out, "\tldr\tx17, [x17, :lo12:__asan_shadow_offset]\n");
    fprintf(out, "\tldrb\tw17, [x17, x16]\n");
    fprintf(out, "\tcbz\tw17, .Lasan_ok_%u\n", check_id);
    fprintf(out, "\tcmp\tw17, #7\n");
    fprintf(out, "\tb.hi\t.Lasan_fail_%u\n", check_id);
    fprintf(out, "\tand\tx16, %s, #7\n", reg);
    fprintf(out, "\tadd\tx16, x16, #%d\n", size);
    fprintf(out, "\tcmp\tx16, x17\n");
    fprintf(out, "\tb.ls\t.Lasan_ok_%u\n", check_id);
    fprintf(out, ".Lasan_fail_%u:\n", check_id);
    fprintf(out, "\tmov\tx0, %s\n", reg);
    fprintf(out, "\tmov\tx1, #%d\n", size);
    fprintf(out, "\tmov\tx2, #%d\n", is_write);
    fprintf(out, "\tmov\tx3, x17\n");
    fprintf(out, "\tbl\t__asan_report_error\n");
    fprintf(out, ".Lasan_ok_%u:\n", check_id);
}

/* zero_san (Sprint 163+): compare-based signed-overflow check + trap (text).
 * Mirrors aarch64_emit_ovf_trap (raw). Uses a self-contained label for the
 * branch. Sprint 168: check temporaries live in x16/x17 (never allocated to
 * temps by LRA), never in `a`/`b` - the original in-place clobber of the
 * (assumed-dead) operands miscompiled -O2/-O3 when LICM kept an operand live
 * across the check (f64loop: hoisted addend destroyed by `eor b, b, res`). */
static void aarch64_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b,
                                      int width, int op, FILE *out) {
    uint16_t lbl = c->ir_ovf_label++;
    char L[32];
    snprintf(L, sizeof L, ".Lovf_%u", (unsigned)lbl);
    const char *s1 = BE(c)->core.get_hw_reg_name(16);  /* x16 - OVF check scratch */
    const char *s2 = BE(c)->core.get_hw_reg_name(17);  /* x17 - OVF check scratch */
    /* Follow-on (Sprint 166): div-by-zero / shift-count checks (mirrors the
     * raw emitter). The divisor/count temp is in temp_dest (`res`; src1 is
     * TEMP_NONE for these ops); the check precedes the div/shift. */
    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        /* cbnz res, L: skip brk when the divisor/ptr != 0 */
        fprintf(out, "\tcbnz\t%s, %s\n", BE(c)->core.get_hw_reg_name(res), L);
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #0\n", rn);
        fprintf(out, "\tb.gt\t%s\n", L);
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #1\n", rn);
        fprintf(out, "\tb.ls\t%s\n", L);
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        /* Trap when the count is < 0 or >= the operand bit width (width*8;
         * `width` is in bytes). */
        char L2[32];
        uint16_t lbl2 = c->ir_ovf_label++;
        snprintf(L2, sizeof L2, ".Lovf_%u", (unsigned)lbl2);
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #0\n", rn);
        fprintf(out, "\tb.ge\t%s\n", L);              /* count >= 0: no trap */
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        fprintf(out, "\tcmp\t%s, #%d\n", rn, width * 8);
        fprintf(out, "\tb.lt\t%s\n", L2);             /* count < width bits: no trap */
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L2, out);
        return;
    }
    if (width < 8) {
        BE(c)->core.emit_extend_asm(c, 16, res, 4, 1, out);   /* sxtw x16, wres */
        BE(c)->core.emit_cmp_asm(c, res, 16, out);            /* cmp res, x16 */
        BE(c)->core.emit_jeq_asm(c, L, out);                 /* b.eq L: skip brk if fits */
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                   /* brk #0 */
        BE(c)->core.emit_label_asm(c, L, out);               /* L: */
        return;
    }
    if (op == ZC_OVF_OP_MUL) {
        const char *an = BE(c)->core.get_hw_reg_name(a), *bn = BE(c)->core.get_hw_reg_name(b), *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tsmulh\t%s, %s, %s\n", s1, an, bn);   /* x16 = high64(a*b) */
        fprintf(out, "\tasr\t%s, %s, #63\n", s2, rn);        /* x17 = signext(res) */
        BE(c)->core.emit_cmp_asm(c, 16, 17, out);         /* cmp x16, x17 */
        BE(c)->core.emit_jeq_asm(c, L, out);              /* b.eq L: skip brk if equal */
        if (c->sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                /* brk #0 */
        BE(c)->core.emit_label_asm(c, L, out);             /* L: */
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        /* ovf = signbit((a^res) & (a^b)); operands left intact. */
        BE(c)->core.emit_xor_asm(c, 16, res, a, out);      /* eor x16, res, a */
        BE(c)->core.emit_xor_asm(c, 17, a, b, out);        /* eor x17, a, b */
    } else { /* ADD: ovf = signbit((a^res) & (b^res)) */
        BE(c)->core.emit_xor_asm(c, 16, a, res, out);      /* eor x16, a, res */
        BE(c)->core.emit_xor_asm(c, 17, b, res, out);      /* eor x17, b, res */
    }
    BE(c)->core.emit_and_asm(c, 16, 16, 17, out);          /* and x16, x16, x17 */
    /* Sign-bit test via register value, not a flag-branch (b.pl after `and`
     * misfires in the qemu TB context; matches the compiler's compare-branch
     * style). asr sign-extends bit63 (-1 iff overflow); cbz skips the brk. */
    fprintf(out, "\tasr\t%s, %s, #63\n", s1, s1);
    fprintf(out, "\tcbz\t%s, %s\n", s1, L);
    if (c->sanitize_report)
        aarch64asm_emit_san_report_block(c, res, width, op, out);
    BE(c)->core.emit_trap_asm(c, out);                    /* brk #0 */
    BE(c)->core.emit_label_asm(c, L, out);                /* L: */
}

/* JNE: b.ne label */
static void aarch64_emit_jne_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.ne\t%s\n", label);
}

/* JLT: b.lt label */
static void aarch64_emit_jlt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.lt\t%s\n", label);
}

/* JLE: b.le label */
static void aarch64_emit_jle_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.le\t%s\n", label);
}

/* JGT: b.gt label */
static void aarch64_emit_jgt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.gt\t%s\n", label);
}

/* JGE: b.ge label */
static void aarch64_emit_jge_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tb.ge\t%s\n", label);
}

/* FP LOAD: ldr dN, [base, #offset] */
static void aarch64_emit_load_fp_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset < -256 || (offset > 255 && (offset % 8 != 0 || offset > 32760))) {
        int32_t abs_off = (offset < 0) ? -offset : offset;
        if (abs_off > 4095) {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            if (offset < 0) fprintf(out, "\tsub\tx16, %s, x16\n", base_name);
            else fprintf(out, "\tadd\tx16, %s, x16\n", base_name);
        } else {
            if (offset < 0) {
                fprintf(out, "\tsub\tx16, %s, #%d\n", base_name, -offset);
            } else {
                fprintf(out, "\tadd\tx16, %s, #%d\n", base_name, offset);
            }
        }
        fprintf(out, "\tldr\td%s, [x16]\n", dst_name + 1);
    } else {
        fprintf(out, "\tldr\td%s, [%s, #%d]\n", dst_name + 1, base_name, offset);
    }
}

/* FP STORE: str dN, [base, #offset] */
static void aarch64_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->regs->fp_regs[src];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset < -256 || (offset > 255 && (offset % 8 != 0 || offset > 32760))) {
        int32_t abs_off = (offset < 0) ? -offset : offset;
        if (abs_off > 4095) {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            if (offset < 0) fprintf(out, "\tsub\tx16, %s, x16\n", base_name);
            else fprintf(out, "\tadd\tx16, %s, x16\n", base_name);
        } else {
            if (offset < 0) {
                fprintf(out, "\tsub\tx16, %s, #%d\n", base_name, -offset);
            } else {
                fprintf(out, "\tadd\tx16, %s, #%d\n", base_name, offset);
            }
        }
        fprintf(out, "\tstr\td%s, [x16]\n", src_name + 1);
    } else {
        fprintf(out, "\tstr\td%s, [%s, #%d]\n", src_name + 1, base_name, offset);
    }
}

/* FP ADD: fadd dst, src1, src2 */
static void aarch64_emit_fp_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfadd\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* FP SUB: fsub dst, src1, src2 */
static void aarch64_emit_fp_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfsub\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* FP MUL: fmul dst, src1, src2 */
static void aarch64_emit_fp_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfmul\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* FP DIV: fdiv dst, src1, src2 */
static void aarch64_emit_fp_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfdiv\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* FP compare: fcmp dN, dM - sets NZCV like a subtract so the standard
 * cset-based OP_COND_SET path works unchanged. */
static void aarch64_emit_fp_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    fprintf(out, "\tfcmp\td%s, d%s\n",
            BE(c)->regs->fp_regs[src1] + 1, BE(c)->regs->fp_regs[src2] + 1);
}

/* FP MOV: fmov dst, src */
static void aarch64_emit_fp_mov_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src_name = BE(c)->regs->fp_regs[src];
    fprintf(out, "\tfmov\td%s, d%s\n", dst_name + 1, src_name + 1);
}

/* FP CVTSF: scvtf dD, xN (int -> double) */
static void aarch64_emit_fp_cvtsf_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[fp_dst];
    const char *src_name = BE(c)->core.get_hw_reg_name(int_src);
    fprintf(out, "\tscvtf\td%s, %s\n", dst_name + 1, src_name);
}

/* FP CVTSI: fcvtzs xN, dN (double -> int, truncate) */
static void aarch64_emit_fp_cvtsi_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(int_dst);
    const char *src_name = BE(c)->regs->fp_regs[fp_src];
    fprintf(out, "\tfcvtzs\t%s, d%s\n", dst_name, src_name + 1);
}

/* _Float16 bits (low 16 of a GPR) -> double: fmov s, w + fcvt d, h. */
static void aarch64_emit_fp_cvth2d_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *src_name = BE(c)->core.get_hw_reg_name(int_src);
    fprintf(out, "\tfmov\ts%d, w%s\n", fp_dst, src_name + 1);
    fprintf(out, "\tfcvt\td%d, h%d\n", fp_dst, fp_dst);
}

/* double -> _Float16 bits (GPR): fcvt h (scratch), fmov w, s. */
static void aarch64_emit_fp_cvtd2h_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(int_dst);
    int scr = BE(c)->fp_scratch_reg1;
    fprintf(out, "\tfcvt\th%d, d%d\n", scr, fp_src);
    fprintf(out, "\tfmov\tw%s, s%d\n", dst_name + 1, scr);
}

/* VLA_ALLOC: sub dst, sp, size */
static void aarch64_emit_vla_alloc_asm(ZeroCCCompiler *c, int dst, int size, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *size_name = BE(c)->core.get_hw_reg_name(size);
    fprintf(out, "\tsub\tx16, sp, %s\n", size_name);
    fprintf(out, "\tmov\tsp, x16\n");
    fprintf(out, "\tmov\t%s, x16\n", dst_name);
}

/* VARIADIC_SPILL: spill incoming x0..x7 and d0..d7 into the 16-slot save area */
static void aarch64_emit_variadic_spill_asm(ZeroCCCompiler *c, int count, int32_t offset, FILE *out) {
    (void)count;
    int base = zero_cc_frame_base_reg(c);
    int gp_regs = BE(c)->conv->int_arg_reg_count;
    int fp_regs = BE(c)->conv->fp_arg_reg_count;
    for (int i = 0; i < gp_regs; i++) {
        int r = BE(c)->conv->int_arg_regs[i];
        aarch64_emit_store_asm(c, r, base, zero_cc_frame_disp(c, -(offset + (int32_t)i * 8)), out);
    }
    for (int i = 0; i < fp_regs; i++) {
        int r = BE(c)->conv->fp_arg_regs[i];
        aarch64_emit_store_fp_asm(c, r, base, zero_cc_frame_disp(c, -(offset + (int32_t)(gp_regs + i) * 8)), out);
    }
}

/* =========================================================================
 * Vector Instruction Emission (NEON)
 * ========================================================================= */

/* Vector load (128-bit) - ldr q */
static void aarch64_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset != 0) {
        fprintf(out, "\tldr\tq%s, [%s, #%d]\n", dst_name + 1, base_name, offset);
    } else {
        fprintf(out, "\tldr\tq%s, [%s]\n", dst_name + 1, base_name);
    }
}

/* Vector store (128-bit) - str q */
static void aarch64_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset != 0) {
        fprintf(out, "\tstr\tq%s, [%s, #%d]\n", src_name + 1, base_name, offset);
    } else {
        fprintf(out, "\tstr\tq%s, [%s]\n", src_name + 1, base_name);
    }
}

/* Vector scalar single add - fadd s */
static void aarch64_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single sub - fsub s */
static void aarch64_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single mul - fmul s */
static void aarch64_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single div - fdiv s */
static void aarch64_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector packed single add - fadd.4s */
static void aarch64_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single sub - fsub.4s */
static void aarch64_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single mul - fmul.4s */
static void aarch64_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single div - fdiv.4s */
static void aarch64_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double add - fadd d */
static void aarch64_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double sub - fsub d */
static void aarch64_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double mul - fmul d */
static void aarch64_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double div - fdiv d */
static void aarch64_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector packed double add - fadd.2d */
static void aarch64_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double sub - fsub.2d */
static void aarch64_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double mul - fmul.2d */
static void aarch64_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double div - fdiv.2d */
static void aarch64_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int add - add.16b */
static void aarch64_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int sub - sub.16b */
static void aarch64_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int add - add.8h */
static void aarch64_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int sub - sub.8h */
static void aarch64_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int mul - mul.8h */
static void aarch64_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmul\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int add - add.4s */
static void aarch64_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int sub - sub.4s */
static void aarch64_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int mul - mul.4s */
static void aarch64_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmul\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector move scalar - fmov */
static void aarch64_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfmov\ts%s, s%s\n", dst_name + 1, src_name + 1);
}

/* Vector scalar double move - fmov (double) */
static void aarch64_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfmov\td%s, d%s\n", dst_name + 1, src_name + 1);
}

/* Vector move packed single - mov */
static void aarch64_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmov\t%s.4s, %s.4s\n", dst_name, src_name);
}

/* Vector move packed double - mov */
static void aarch64_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmov\t%s.2d, %s.2d\n", dst_name, src_name);
}

/* Vector bitwise and - and */
static void aarch64_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tand\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise or - orr */
static void aarch64_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\torr\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise xor - eor */
static void aarch64_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\teor\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector shuffle - ext */
static void aarch64_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\text\t%s.16b, %s.16b, %s.16b, #%d\n", dst_name, src1_name, src2_name, imm);
}

/* Convert scalar int to scalar single - scvtf s */
static void aarch64_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tscvtf\ts%s, %s\n", dst_name + 1, src_name);
}

/* Convert scalar single to scalar int - fcvtzs */
static void aarch64_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvtzs\t%s, s%s\n", dst_name, src_name + 1);
}

/* Convert scalar single to scalar double - fcvt d, s */
static void aarch64_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, src_name + 1);
}

/* Convert scalar double to scalar single - fcvt s, d */
static void aarch64_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvt\ts%s, d%s\n", dst_name + 1, src_name + 1);
}

/* Vector compare scalar single - fcmp */
static void aarch64_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out) {
    (void)dst; (void)pred;
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfcmp\ts%s, s%s\n", src1_name + 1, src2_name + 1);
}

/* Vector scalar double comparison - fcmp (double) */
static void aarch64_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out) {
    (void)dst; (void)pred;
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfcmp\td%s, d%s\n", src1_name + 1, src2_name + 1);
}

/* Horizontal SIMD Vector Reductions (Sprint 210) */
static void aarch64_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        if (esz == 3) {
            fprintf(out, "\tfaddp\td%s, v%s.2d\n", dst_name + 1, src_name + 1);
        } else {
            fprintf(out, "\tfaddp\tv%s.4s, v%s.4s, v%s.4s\n", dst_name + 1, src_name + 1, src_name + 1);
            fprintf(out, "\tfaddp\tv%s.4s, v%s.4s, v%s.4s\n", dst_name + 1, dst_name + 1, dst_name + 1);
            fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, dst_name + 1);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\taddv\ts16, v%s.4s\n", src_name + 1);
        fprintf(out, "\tfmov\tw%s, s16\n", dst_name + 1);
    }
}

static void aarch64_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        char reg_char = (esz == 3) ? 'd' : 's';
        const char *suf = (esz == 3) ? ".2d" : ".4s";
        fprintf(out, "\tfminnmv\t%c%s, v%s%s\n", reg_char, dst_name + 1, src_name + 1, suf);
        if (esz != 3) {
            fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, dst_name + 1);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tsminv\ts16, v%s.4s\n", src_name + 1);
        fprintf(out, "\tfmov\tw%s, s16\n", dst_name + 1);
    }
}

static void aarch64_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        char reg_char = (esz == 3) ? 'd' : 's';
        const char *suf = (esz == 3) ? ".2d" : ".4s";
        fprintf(out, "\tfmaxnmv\t%c%s, v%s%s\n", reg_char, dst_name + 1, src_name + 1, suf);
        if (esz != 3) {
            fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, dst_name + 1);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tsmaxv\ts16, v%s.4s\n", src_name + 1);
        fprintf(out, "\tfmov\tw%s, s16\n", dst_name + 1);
    }
}

static void aarch64_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *bname = BE(c)->core.get_hw_reg_name(base);
    if (esz == 8) {
        fprintf(out, "\tld1\t{%s.d}[0], [%s]\n", dst_name, bname);
        fprintf(out, "\tadd\tx16, %s, #%d\n", bname, stride);
        fprintf(out, "\tld1\t{%s.d}[1], [x16]\n", dst_name);
    } else {
        fprintf(out, "\tld1\t{%s.s}[0], [%s]\n", dst_name, bname);
        for (int lane = 1; lane < 4; lane++) {
            fprintf(out, "\tadd\tx16, %s, #%d\n", bname, lane * stride);
            fprintf(out, "\tld1\t{%s.s}[%d], [x16]\n", dst_name, lane);
        }
    }
}

static void aarch64_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *bname = BE(c)->core.get_hw_reg_name(base);
    if (esz == 8) {
        fprintf(out, "\tst1\t{%s.d}[0], [%s]\n", src_name, bname);
        fprintf(out, "\tadd\tx16, %s, #%d\n", bname, stride);
        fprintf(out, "\tst1\t{%s.d}[1], [x16]\n", src_name);
    } else {
        fprintf(out, "\tst1\t{%s.s}[0], [%s]\n", src_name, bname);
        for (int lane = 1; lane < 4; lane++) {
            fprintf(out, "\tadd\tx16, %s, #%d\n", bname, lane * stride);
            fprintf(out, "\tst1\t{%s.s}[%d], [x16]\n", src_name, lane);
        }
    }
}

static void aarch64_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *idx_name = BE(c)->core.get_vec_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            fprintf(out, "\tmov\tx16, %s.d[%d]\n", idx_name, k);
            fprintf(out, "\tadd\tx16, %s, x16, lsl #3\n", base_name);
            fprintf(out, "\tld1\t{%s.d}[%d], [x16]\n", dst_name, k);
        } else {
            fprintf(out, "\tsmov\tx16, %s.s[%d]\n", idx_name, k);
            fprintf(out, "\tadd\tx16, %s, x16, lsl #2\n", base_name);
            fprintf(out, "\tld1\t{%s.s}[%d], [x16]\n", dst_name, k);
        }
    }
}

static void aarch64_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *idx_name = BE(c)->core.get_vec_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            fprintf(out, "\tmov\tx16, %s.d[%d]\n", idx_name, k);
            fprintf(out, "\tadd\tx16, %s, x16, lsl #3\n", base_name);
            fprintf(out, "\tst1\t{%s.d}[%d], [x16]\n", src_name, k);
        } else {
            fprintf(out, "\tsmov\tx16, %s.s[%d]\n", idx_name, k);
            fprintf(out, "\tadd\tx16, %s, x16, lsl #2\n", base_name);
            fprintf(out, "\tst1\t{%s.s}[%d], [x16]\n", src_name, k);
        }
    }
}

static void aarch64_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out) {
    (void)esz;
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *true_name = BE(c)->core.get_vec_reg_name(src_true);
    const char *false_name = BE(c)->core.get_vec_reg_name(src_false);
    const char *mask_name = BE(c)->core.get_vec_reg_name(mask);
    if (dst != mask) {
        fprintf(out, "\tmov\t%s.16b, %s.16b\n", dst_name, mask_name);
    }
    fprintf(out, "\tbsl\t%s.16b, %s.16b, %s.16b\n", dst_name, true_name, false_name);
}

static void aarch64_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *s1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *s2_name = BE(c)->core.get_vec_reg_name(src2);
    const char *suffix = (esz == 8 || esz == 3) ? "2d" : "4s";
    if (is_fp) {
        const char *op = "fcmeq";
        const char *first = s1_name, *second = s2_name;
        bool invert = false;
        switch (cond) {
            case CC_EQ: op = "fcmeq"; break;
            case CC_NE: op = "fcmeq"; invert = true; break;
            case CC_GT: case CC_FLT_GT: op = "fcmgt"; break;
            case CC_GE: case CC_FLT_GE: op = "fcmge"; break;
            case CC_LT: case CC_FLT_LT: op = "fcmgt"; first = s2_name; second = s1_name; break;
            case CC_LE: case CC_FLT_LE: op = "fcmge"; first = s2_name; second = s1_name; break;
            default: op = "fcmeq"; break;
        }
        fprintf(out, "\t%s\t%s.%s, %s.%s, %s.%s\n", op, dst_name, suffix, first, suffix, second, suffix);
        if (invert) {
            fprintf(out, "\tmvn\t%s.16b, %s.16b\n", dst_name, dst_name);
        }
    } else {
        const char *op = "cmeq";
        const char *first = s1_name, *second = s2_name;
        bool invert = false;
        switch (cond) {
            case CC_EQ: op = "cmeq"; break;
            case CC_NE: op = "cmeq"; invert = true; break;
            case CC_GT: op = "cmgt"; break;
            case CC_GE: op = "cmge"; break;
            case CC_LT: op = "cmgt"; first = s2_name; second = s1_name; break;
            case CC_LE: op = "cmge"; first = s2_name; second = s1_name; break;
            default: op = "cmeq"; break;
        }
        fprintf(out, "\t%s\t%s.%s, %s.%s, %s.%s\n", op, dst_name, suffix, first, suffix, second, suffix);
        if (invert) {
            fprintf(out, "\tmvn\t%s.16b, %s.16b\n", dst_name, dst_name);
        }
    }
}

/* =========================================================================
 * ARM SVE Scalable Vector Extension Text Emitters (Sprint 203)
 * ========================================================================= */

static void aarch64_emit_sve_ptrue_asm(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out) {
    (void)c;
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *suf = sz_suf[esz & 3];
    if (pat == 31 || pat == 0) {
        fprintf(out, "\tptrue\tp%d%s, all\n", pd & 0xF, suf);
    } else {
        fprintf(out, "\tptrue\tp%d%s\n", pd & 0xF, suf);
    }
}

static void aarch64_emit_sve_pfalse_asm(ZeroCCCompiler *c, int pd, FILE *out) {
    (void)c;
    fprintf(out, "\tpfalse\tp%d.b\n", pd & 0xF);
}

static void aarch64_emit_sve_pstr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out) { fprintf(out, "\tstr\tp%d, [%s]\n", pn & 0xF, BE(c)->core.get_hw_reg_name(base)); }
static void aarch64_emit_sve_pldr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out) { fprintf(out, "\tldr\tp%d, [%s]\n", pn & 0xF, BE(c)->core.get_hw_reg_name(base)); }

static void aarch64_emit_sve_whilelt_asm(ZeroCCCompiler *c, int pd, int esz, int r1, int r2, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *r1_name = BE(c)->core.get_hw_reg_name(r1);
    const char *r2_name = BE(c)->core.get_hw_reg_name(r2);
    fprintf(out, "\twhilelt\tp%d%s, %s, %s\n", pd & 0xF, sz_suf[esz & 3], r1_name, r2_name);
}

static void aarch64_emit_sve_cnt_asm(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out) {
    static const char *const cnt_ops[] = {"cntb", "cnth", "cntw", "cntd"};
    const char *rd_name = BE(c)->core.get_hw_reg_name(rd);
    (void)pat;
    fprintf(out, "\t%s\t%s\n", cnt_ops[esz & 3], rd_name);
}

static void aarch64_emit_sve_ld1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out) {
    static const char *const ld_ops[] = {"ld1b", "ld1h", "ld1w", "ld1d"};
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zt_name = BE(c)->core.get_vec_reg_name(zt);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset != 0) {
        fprintf(out, "\t%s\t{z%s%s}, p%d/z, [%s, #%d, mul vl]\n",
                ld_ops[esz & 3], zt_name + 1, sz_suf[esz & 3], pg & 7, base_name, offset);
    } else {
        fprintf(out, "\t%s\t{z%s%s}, p%d/z, [%s]\n",
                ld_ops[esz & 3], zt_name + 1, sz_suf[esz & 3], pg & 7, base_name);
    }
}

static void aarch64_emit_sve_st1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out) {
    static const char *const st_ops[] = {"st1b", "st1h", "st1w", "st1d"};
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zt_name = BE(c)->core.get_vec_reg_name(zt);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset != 0) {
        fprintf(out, "\t%s\t{z%s%s}, p%d, [%s, #%d, mul vl]\n",
                st_ops[esz & 3], zt_name + 1, sz_suf[esz & 3], pg & 7, base_name, offset);
    } else {
        fprintf(out, "\t%s\t{z%s%s}, p%d, [%s]\n",
                st_ops[esz & 3], zt_name + 1, sz_suf[esz & 3], pg & 7, base_name);
    }
}

static void aarch64_emit_sve_add_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    if (is_fp) {
        fprintf(out, "\tfadd\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    } else {
        fprintf(out, "\tadd\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    }
}

static void aarch64_emit_sve_sub_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    if (is_fp) {
        fprintf(out, "\tfsub\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    } else {
        fprintf(out, "\tsub\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    }
}

static void aarch64_emit_sve_mul_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    if (is_fp) {
        fprintf(out, "\tfmul\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    } else {
        fprintf(out, "\tmul\tz%s%s, p%d/m, z%s%s, z%s%s\n",
                zd_name + 1, sz_suf[esz & 3], pg & 0xF,
                zd_name + 1, sz_suf[esz & 3],
                zm_name + 1, sz_suf[esz & 3]);
    }
}

static void aarch64_emit_sve_div_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
    (void)is_fp;
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    fprintf(out, "\tfdiv\tz%s%s, p%d/m, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], pg & 0xF,
            zd_name + 1, sz_suf[esz & 3],
            zm_name + 1, sz_suf[esz & 3]);
}

static void aarch64_emit_sve_and_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out) {
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tand\tz%s.d, z%s.d, z%s.d\n", zd_name + 1, zn_name + 1, zm_name + 1);
}

static void aarch64_emit_sve_orr_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out) {
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\torr\tz%s.d, z%s.d, z%s.d\n", zd_name + 1, zn_name + 1, zm_name + 1);
}

static void aarch64_emit_sve_eor_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out) {
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\teor\tz%s.d, z%s.d, z%s.d\n", zd_name + 1, zn_name + 1, zm_name + 1);
}

static void aarch64_emit_sve_cmp_asm(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    const char *suf = sz_suf[esz & 3];
    if (is_fp) {
        const char *op = (cond == 1) ? "fcmgt" : "fcmeq";
        fprintf(out, "\t%s\tp%d%s, p%d/z, z%s%s, z%s%s\n",
                op, pd & 0xF, suf, pg & 7, zn_name + 1, suf, zm_name + 1, suf);
    } else {
        const char *op = (cond == 1) ? "cmpgt" : "cmpeq";
        fprintf(out, "\t%s\tp%d%s, p%d/z, z%s%s, z%s%s\n",
                op, pd & 0xF, suf, pg & 7, zn_name + 1, suf, zm_name + 1, suf);
    }
}

static void aarch64_emit_sve_addv_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    if (is_fp) {
        char reg_char = (esz == 3) ? 'd' : 's';
        fprintf(out, "\tfaddv\t%c%s, p%d, z%s%s\n",
                reg_char, zd_name + 1, pg & 7, zn_name + 1, sz_suf[esz & 3]);
        if (esz != 3) {
            fprintf(out, "\tfcvt\td%s, s%s\n", zd_name + 1, zd_name + 1);
        }
    } else {
        fprintf(out, "\tuaddv\td%s, p%d, z%s%s\n",
                zd_name + 1, pg & 7, zn_name + 1, sz_suf[esz & 3]);
    }
}

static void aarch64_emit_sve_qadd_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tsqadd\tz%s%s, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

static void aarch64_emit_sve_qsub_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tsqsub\tz%s%s, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

/* =========================================================================
 * GNU __int128 (Sprint 109): 128-bit ops, AArch64 text forms. Mirrors the raw
 * emitters in aarch64.c. NOTE: in AArch64 assembly the plain `add`/`sub`
 * mnemonics assemble with S=0 (NO flags) - the carry/borrow chains must use
 * the flag-setting `adds`/`subs` (gcc emits e.g. `adds`+`adc` for a 128-bit
 * add and `negs`+`sbc` for negation). mul128 uses the x9/x10
 * intra-procedural scratch pair (never a GPR128 half, never a 64-bit value
 * register).
 * ========================================================================= */
static void aarch64_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tadds\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tadc\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
static void aarch64_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tsubs\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tsbc\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
static void aarch64_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t1_n = BE(c)->core.get_hw_reg_name(BE(c)->scratch_reg1);
    const char *t2_n = BE(c)->core.get_hw_reg_name(BE(c)->scratch_reg2);
    fprintf(out, "\tmul\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tumulh\t%s, %s, %s\n", dhi_n, alo_n, blo_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", t1_n, alo_n, bhi_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t1_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", t2_n, ahi_n, blo_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t2_n);
}
static void aarch64_emit_mul128_spilled_asm(ZeroCCCompiler *c,
                                            int32_t d_lo, int32_t d_hi,
                                            int32_t a_lo, int32_t a_hi,
                                            int32_t b_lo, int32_t b_hi, FILE *out) {
    /* Spilled MUL128 (Sprint 109): all operands in frame slots. Uses only the
     * reserved 128-bit scratch pair registers (never hold a live value). */
    int plo = BE(c)->g128_scratch_lo[0], phi = BE(c)->g128_scratch_hi[0];
    int b1 = BE(c)->g128_scratch_lo[1];
    int base = zero_cc_frame_base_reg(c);
    const char *plo_n = BE(c)->core.get_hw_reg_name(plo), *phi_n = BE(c)->core.get_hw_reg_name(phi);
    const char *b1_n = BE(c)->core.get_hw_reg_name(b1);
    /* P0 = a_lo * b_lo: umulh first (the mul below overwrites plo=a_lo) */
    aarch64_emit_load_asm(c, plo, base, a_lo, out);
    aarch64_emit_load_asm(c, b1, base, b_lo, out);
    fprintf(out, "\tumulh\t%s, %s, %s\n", phi_n, plo_n, b1_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", plo_n, plo_n, b1_n);
    aarch64_emit_store_asm(c, plo, base, d_lo, out);
    aarch64_emit_store_asm(c, phi, base, d_hi, out);
    /* P1 = a_lo * b_hi; dhi += P1.lo */
    aarch64_emit_load_asm(c, plo, base, a_lo, out);
    aarch64_emit_load_asm(c, b1, base, b_hi, out);
    fprintf(out, "\tmul\t%s, %s, %s\n", plo_n, plo_n, b1_n);
    aarch64_emit_load_asm(c, b1, base, d_hi, out);
    fprintf(out, "\tadd\t%s, %s, %s\n", b1_n, b1_n, plo_n);
    aarch64_emit_store_asm(c, b1, base, d_hi, out);
    /* P2 = a_hi * b_lo; dhi += P2.lo */
    aarch64_emit_load_asm(c, plo, base, a_hi, out);
    aarch64_emit_load_asm(c, b1, base, b_lo, out);
    fprintf(out, "\tmul\t%s, %s, %s\n", plo_n, plo_n, b1_n);
    aarch64_emit_load_asm(c, b1, base, d_hi, out);
    fprintf(out, "\tadd\t%s, %s, %s\n", b1_n, b1_n, plo_n);
    aarch64_emit_store_asm(c, b1, base, d_hi, out);
}
static void aarch64_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tand\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tand\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
static void aarch64_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\torr\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\torr\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
static void aarch64_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\teor\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\teor\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
static void aarch64_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    fprintf(out, "\tmvn\t%s, %s\n", dlo_n, slo_n);
    fprintf(out, "\tmvn\t%s, %s\n", dhi_n, shi_n);
}
static void aarch64_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    /* -x = 0 - x. The low half must SET the C flag (borrow) for the high sbc:
     * `negs` is the flag-setting form (plain `sub dlo, xzr, slo` would not set
     * C, leaving the sbc to read a stale carry). */
    fprintf(out, "\tnegs\t%s, %s\n", dlo_n, slo_n);
    fprintf(out, "\tsbc\t%s, xzr, %s\n", dhi_n, shi_n);
}
static void aarch64_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmov\t%s, %s\n", dlo_n, slo_n);
    if (dhi != shi) fprintf(out, "\tmov\t%s, %s\n", dhi_n, shi_n);
}
static void aarch64_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out) {
    if (BE(c)->core.emit_mov_imm_asm) BE(c)->core.emit_mov_imm_asm(c, dlo, imm, out);
    fprintf(out, "\tmov\t%s, #0\n", BE(c)->core.get_hw_reg_name(dhi));
}
static void aarch64_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out) {
    /* Aliasing: if dlo == base, load the hi half first (see aarch64_emit_load128). */
    if (BE(c)->core.emit_load_asm) {
        if (dlo == base) {
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 8, out);
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
        } else {
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 8, out);
        }
    }
}
static void aarch64_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out) {
    if (BE(c)->core.emit_store_asm) {
        BE(c)->core.emit_store_asm(c, slo, base, offset, out);
        BE(c)->core.emit_store_asm(c, shi, base, offset + 8, out);
    }
}
static void aarch64_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    fprintf(out, "\tmov\t%s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(src));
    fprintf(out, "\tmov\t%s, #0\n", BE(c)->core.get_hw_reg_name(dhi));
}
static void aarch64_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    fprintf(out, "\tmov\t%s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(src));
    fprintf(out, "\tasr\t%s, %s, #63\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(src));
}
static void aarch64_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out) {
    if (dst != slo)
        fprintf(out, "\tmov\t%s, %s\n", BE(c)->core.get_hw_reg_name(dst), BE(c)->core.get_hw_reg_name(slo));
}

static const char *aarch64_asm_operand_reg_name(int phys_reg, int width) {
    static const char *const w_names[32] = {
        "w0", "w1", "w2", "w3", "w4", "w5", "w6", "w7",
        "w8", "w9", "w10", "w11", "w12", "w13", "w14", "w15",
        "w16", "w17", "w18", "w19", "w20", "w21", "w22", "w23",
        "w24", "w25", "w26", "w27", "w28", "w29", "w30", "wzr"
    };
    static const char *const x_names[32] = {
        "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
        "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
        "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23",
        "x24", "x25", "x26", "x27", "x28", "x29", "x30", "sp"
    };
    if (phys_reg < 0 || phys_reg >= 32) return (width <= 32) ? "w0" : "x0";
    return (width <= 32) ? w_names[phys_reg] : x_names[phys_reg];
}

static void aarch64_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out) {
    const Instr *instr = ir_get(c, idx);
    if (!instr) return;
    IRAsmArgs aa_view;
    const IRAsmArgs *aa = ir_asm_args_collect(c, idx, &aa_view);
    if (!aa || !aa->template_str) return;

    int first_out = -1;
    for (int o = 0; o < aa->op_count; o++) {
        if (aa->ops[o].kind == ZC_ASM_OP_OUT_R || aa->ops[o].kind == ZC_ASM_OP_INOUT_R ||
            aa->ops[o].kind == ZC_ASM_OP_OUT_M) {
            first_out = o;
            break;
        }
    }
    for (int o = 0; o < aa->op_count; o++) {
        const IRAsmOperand *op = &aa->ops[o];
        if (op->digit < 0 || first_out < 0) continue;
        int out_pos = first_out + op->digit;
        if (out_pos < 0 || out_pos >= aa->op_count) continue;
        const IRAsmOperand *oop = &aa->ops[out_pos];
        int width = oop->width ? oop->width : 64;
        int out_phys = regalloc_get_reg_for_temp(&c->regalloc, oop->temp);
        int in_phys = regalloc_get_reg_for_temp(&c->regalloc, op->temp);
        const char *in_n = aarch64_asm_operand_reg_name(in_phys, width);
        const char *out_n = aarch64_asm_operand_reg_name(out_phys, width);
        if (strcmp(in_n, out_n) != 0) {
            fprintf(out, "\tmov\t%s, %s\n", out_n, in_n);
        }
    }

    fprintf(out, "#APP\n\t/* GNU asm */\n\t");
    const char *p = aa->template_str;
    while (*p) {
        if (*p == '%' && p[1]) {
            p++;
            if (*p == '%') {
                fputc('%', out);
                p++;
                continue;
            }
            if (*p == 'l') {
                if (p[1] == '[') {
                    p += 2;
                    char lname[64];
                    int llen = 0;
                    while (*p && *p != ']' && llen < 63) lname[llen++] = *p++;
                    lname[llen] = '\0';
                    if (*p == ']') p++;
                    int target_lbl = -1;
                    for (int li = 0; li < aa->goto_label_count; li++) {
                        if (strcmp(aa->goto_label_names[li], lname) == 0) {
                            target_lbl = (int)aa->goto_labels[li];
                            break;
                        }
                    }
                    if (target_lbl >= 0) {
                        fprintf(out, ".L%zu_%u", (size_t)c->lowering.current_func_idx, (unsigned)target_lbl);
                    } else {
                        fprintf(out, "%%bad_label");
                    }
                    continue;
                } else if (p[1] >= '0' && p[1] <= '9') {
                    int n = p[1] - '0';
                    p += 2;
                    int target_lbl = -1;
                    if (n >= aa->op_count && (n - aa->op_count) < aa->goto_label_count) {
                        target_lbl = (int)aa->goto_labels[n - aa->op_count];
                    } else if (n < aa->goto_label_count) {
                        target_lbl = (int)aa->goto_labels[n];
                    }
                    if (target_lbl >= 0) {
                        fprintf(out, ".L%zu_%u", (size_t)c->lowering.current_func_idx, (unsigned)target_lbl);
                    } else {
                        fprintf(out, "%%bad_label");
                    }
                    continue;
                }
            }
            int width_override = 0;
            if (*p == 'w') { width_override = 32; p++; }
            else if (*p == 'x') { width_override = 64; p++; }

            int op_idx = -1;
            if (*p >= '0' && *p <= '9') {
                op_idx = *p - '0';
                p++;
            }

            if (op_idx >= 0 && op_idx < aa->op_count) {
                const IRAsmOperand *op = &aa->ops[op_idx];
                int target_op = (op->digit >= 0 && first_out >= 0) ? (first_out + op->digit) : op_idx;
                const IRAsmOperand *top = &aa->ops[target_op];
                if (top->kind == ZC_ASM_OP_OUT_M || top->kind == ZC_ASM_OP_IN_M) {
                    int phys = regalloc_get_reg_for_temp(&c->regalloc, top->temp);
                    fprintf(out, "[%s]", aarch64_asm_operand_reg_name(phys, 64));
                } else {
                    int w = width_override ? width_override : (top->width ? top->width : 64);
                    int phys = regalloc_get_reg_for_temp(&c->regalloc, top->temp);
                    fprintf(out, "%s", aarch64_asm_operand_reg_name(phys, w));
                }
            } else {
                fputc('%', out);
                if (width_override == 32) fputc('w', out);
                else if (width_override == 64) fputc('x', out);
            }
            continue;
        }
        if (*p == '\n') {
            fprintf(out, "\n\t");
            p++;
            continue;
        }
        fputc(*p, out);
        p++;
    }
    fprintf(out, "\n#NO_APP\n");
}

static void aarch64_emit_load_sized_asm(ZeroCCCompiler *c, int phys_dst, int phys_addr, int size_bytes, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        fprintf(out, "\tldrb\tw%s, [%s]\n", dst_name + 1, addr_name);
    } else if (size_bytes == 2) {
        fprintf(out, "\tldrh\tw%s, [%s]\n", dst_name + 1, addr_name);
    } else if (size_bytes == 4) {
        fprintf(out, "\tldr\tw%s, [%s]\n", dst_name + 1, addr_name);
    } else {
        fprintf(out, "\tldr\t%s, [%s]\n", dst_name, addr_name);
    }
}

static void aarch64_emit_store_sized_asm(ZeroCCCompiler *c, int phys_val, int phys_addr, int size_bytes, FILE *out) {
    const char *val_name = BE(c)->core.get_hw_reg_name(phys_val);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        fprintf(out, "\tstrb\tw%s, [%s]\n", val_name + 1, addr_name);
    } else if (size_bytes == 2) {
        fprintf(out, "\tstrh\tw%s, [%s]\n", val_name + 1, addr_name);
    } else if (size_bytes == 4) {
        fprintf(out, "\tstr\tw%s, [%s]\n", val_name + 1, addr_name);
    } else {
        fprintf(out, "\tstr\t%s, [%s]\n", val_name, addr_name);
    }
}

static void aarch64_emit_test_zero_asm(ZeroCCCompiler *c, int phys_reg, FILE *out) {
    const char *name = BE(c)->core.get_hw_reg_name(phys_reg);
    fprintf(out, "\tcmp\t%s, #0\n", name);
}

static void aarch64_emit_cmp_regs_asm(ZeroCCCompiler *c, int phys_reg1, int phys_reg2, FILE *out) {
    const char *r1 = BE(c)->core.get_hw_reg_name(phys_reg1);
    const char *r2 = BE(c)->core.get_hw_reg_name(phys_reg2);
    fprintf(out, "\tcmp\t%s, %s\n", r1, r2);
}

/* Initialize AArch64 assembly emission functions in backend */
void aarch64_init_asm_emission(ZeroCCISABackend *be) {
    be->core.emit_inline_asm_asm = aarch64_emit_inline_asm_asm;
    be->core.emit_prologue_asm = aarch64_emit_prologue_asm;
    be->core.emit_epilogue_asm = aarch64_emit_epilogue_asm;
    be->core.emit_stack_guard_init_asm = aarch64_emit_stack_guard_init_asm;
    be->core.emit_stack_guard_check_asm = aarch64_emit_stack_guard_check_asm;
    be->core.get_hw_reg_name = aarch64_get_hw_reg_name;
    be->core.get_vec_reg_name = aarch64_get_vec_reg_name;
    be->core.emit_load_sized_asm = aarch64_emit_load_sized_asm;
    be->core.emit_store_sized_asm = aarch64_emit_store_sized_asm;
    be->core.emit_test_zero_asm = aarch64_emit_test_zero_asm;
    be->core.emit_cmp_regs_asm = aarch64_emit_cmp_regs_asm;

    be->core.emit_mov_imm_asm = aarch64_emit_mov_imm_asm;
    be->core.emit_mov_reg_asm = aarch64_emit_mov_reg_asm;
    be->core.emit_load_asm = aarch64_emit_load_asm;
    be->core.emit_store_asm = aarch64_emit_store_asm;
    be->core.emit_add_asm = aarch64_emit_add_asm;
    be->core.emit_sub_asm = aarch64_emit_sub_asm;
    be->core.emit_mul_asm = aarch64_emit_mul_asm;
    be->core.emit_div_asm = aarch64_emit_div_asm;
    be->core.emit_mod_asm = aarch64_emit_mod_asm;
    be->core.emit_and_asm = aarch64_emit_and_asm;
    be->core.emit_or_asm = aarch64_emit_or_asm;
    be->core.emit_xor_asm = aarch64_emit_xor_asm;
    be->core.emit_ovf_trap_asm = aarch64_emit_ovf_trap_asm;
    be->core.emit_asan_check_asm = aarch64_emit_asan_check_asm;
    be->core.emit_shl_asm = aarch64_emit_shl_asm;
    be->core.emit_shr_asm = aarch64_emit_shr_asm;
    be->core.emit_sar_asm = aarch64_emit_sar_asm;
    be->core.emit_extend_asm = aarch64_emit_extend_asm;
    be->core.emit_cmp_asm = aarch64_emit_cmp_asm;
    be->core.emit_cond_set_asm = aarch64_emit_cond_set_asm;
    be->core.emit_neg_asm = aarch64_emit_neg_asm;
    be->core.emit_add_imm_asm = aarch64_emit_add_imm_asm;
    be->core.emit_sub_imm_asm = aarch64_emit_sub_imm_asm;
    be->core.emit_inc_asm = aarch64_emit_inc_asm;
    be->core.emit_dec_asm = aarch64_emit_dec_asm;
    be->core.emit_not_asm = aarch64_emit_not_asm;
    be->int128->emit_add128_asm = aarch64_emit_add128_asm;
    be->int128->emit_sub128_asm = aarch64_emit_sub128_asm;
    be->int128->emit_mul128_asm = aarch64_emit_mul128_asm;
    be->int128->emit_mul128_spilled_asm = aarch64_emit_mul128_spilled_asm;
    be->int128->emit_and128_asm = aarch64_emit_and128_asm;
    be->int128->emit_or128_asm = aarch64_emit_or128_asm;
    be->int128->emit_xor128_asm = aarch64_emit_xor128_asm;
    be->int128->emit_not128_asm = aarch64_emit_not128_asm;
    be->int128->emit_neg128_asm = aarch64_emit_neg128_asm;
    be->simd128->emit_mov128_asm = aarch64_emit_mov128_asm;
    be->simd128->emit_mov128_imm_asm = aarch64_emit_mov128_imm_asm;
    be->int128->emit_load128_asm = aarch64_emit_load128_asm;
    be->int128->emit_store128_asm = aarch64_emit_store128_asm;
    be->simd128->emit_zext64_128_asm = aarch64_emit_zext64_128_asm;
    be->simd128->emit_sext64_128_asm = aarch64_emit_sext64_128_asm;
    be->int128->emit_trunc128_64_asm = aarch64_emit_trunc128_64_asm;
    be->core.emit_lea_asm = aarch64_emit_lea_asm;
    be->core.emit_deref_asm = aarch64_emit_deref_asm;
    be->core.emit_call_asm = aarch64_emit_call_asm;
    be->core.emit_syscall_asm = aarch64_emit_syscall_asm;
    be->core.emit_clone_asm = aarch64_emit_clone_asm;
    be->core.emit_ret_asm = aarch64_emit_ret_asm;
    be->core.emit_label_asm = aarch64_emit_label_asm;
    be->core.emit_jmp_asm = aarch64_emit_jmp_asm;
    be->core.emit_jeq_asm = aarch64_emit_jeq_asm;
    be->core.emit_jne_asm = aarch64_emit_jne_asm;
    be->core.emit_jlt_asm = aarch64_emit_jlt_asm;
    be->core.emit_jle_asm = aarch64_emit_jle_asm;
    be->core.emit_jgt_asm = aarch64_emit_jgt_asm;
    be->core.emit_jge_asm = aarch64_emit_jge_asm;
    be->core.emit_load_fp_asm = aarch64_emit_load_fp_asm;
    be->core.emit_store_fp_asm = aarch64_emit_store_fp_asm;
    be->core.emit_fp_add_asm = aarch64_emit_fp_add_asm;
    be->core.emit_fp_sub_asm = aarch64_emit_fp_sub_asm;
    be->core.emit_fp_mul_asm = aarch64_emit_fp_mul_asm;
    be->core.emit_fp_div_asm = aarch64_emit_fp_div_asm;
    be->core.emit_fp_cmp_asm = aarch64_emit_fp_cmp_asm;
    be->core.emit_fp_mov_asm = aarch64_emit_fp_mov_asm;
    be->core.emit_fp_cvtsf_asm = aarch64_emit_fp_cvtsf_asm;
    be->core.emit_fp_cvtsi_asm = aarch64_emit_fp_cvtsi_asm;
    be->core.emit_fp_cvth2d_asm = aarch64_emit_fp_cvth2d_asm;
    be->core.emit_fp_cvtd2h_asm = aarch64_emit_fp_cvtd2h_asm;
    be->core.emit_vla_alloc_asm = aarch64_emit_vla_alloc_asm;
    be->core.emit_param_save_int_asm = aarch64_emit_param_save_int_asm;
    be->core.emit_param_save_fp_asm = aarch64_emit_param_save_fp_asm;
    be->core.emit_variadic_spill_asm = aarch64_emit_variadic_spill_asm;

    /* Vector instruction emission (NEON) */
    be->simd128->emit_vload_asm = aarch64_emit_vload_asm;
    be->simd128->emit_vstore_asm = aarch64_emit_vstore_asm;
    be->simd128->emit_vaddss_asm = aarch64_emit_vaddss_asm;
    be->simd128->emit_vsubss_asm = aarch64_emit_vsubss_asm;
    be->simd128->emit_vmulss_asm = aarch64_emit_vmulss_asm;
    be->simd128->emit_vdivss_asm = aarch64_emit_vdivss_asm;
    be->simd128->emit_vaddps_asm = aarch64_emit_vaddps_asm;
    be->simd128->emit_vsubps_asm = aarch64_emit_vsubps_asm;
    be->simd128->emit_vmulps_asm = aarch64_emit_vmulps_asm;
    be->simd128->emit_vdivps_asm = aarch64_emit_vdivps_asm;
    be->simd128->emit_vaddsd_asm = aarch64_emit_vaddsd_asm;
    be->simd128->emit_vsubsd_asm = aarch64_emit_vsubsd_asm;
    be->simd128->emit_vmulsd_asm = aarch64_emit_vmulsd_asm;
    be->simd128->emit_vdivsd_asm = aarch64_emit_vdivsd_asm;
    be->simd128->emit_vaddpd_asm = aarch64_emit_vaddpd_asm;
    be->simd128->emit_vsubpd_asm = aarch64_emit_vsubpd_asm;
    be->simd128->emit_vmulpd_asm = aarch64_emit_vmulpd_asm;
    be->simd128->emit_vdivpd_asm = aarch64_emit_vdivpd_asm;
    be->simd128->emit_vpaddb_asm = aarch64_emit_vpaddb_asm;
    be->simd128->emit_vpsubb_asm = aarch64_emit_vpsubb_asm;
    be->simd128->emit_vpaddw_asm = aarch64_emit_vpaddw_asm;
    be->simd128->emit_vpsubw_asm = aarch64_emit_vpsubw_asm;
    be->simd128->emit_vpmullw_asm = aarch64_emit_vpmullw_asm;
    be->simd128->emit_vpaddd_asm = aarch64_emit_vpaddd_asm;
    be->simd128->emit_vpsubd_asm = aarch64_emit_vpsubd_asm;
    be->simd128->emit_vpmulld_asm = aarch64_emit_vpmulld_asm;
    be->simd128->emit_vmovss_asm = aarch64_emit_vmovss_asm;
    be->simd128->emit_vmovsd_asm = aarch64_emit_vmovsd_asm;
    be->simd128->emit_vmovaps_asm = aarch64_emit_vmovaps_asm;
    be->simd128->emit_vmovapd_asm = aarch64_emit_vmovapd_asm;
    be->simd128->emit_vandps_asm = aarch64_emit_vandps_asm;
    be->simd128->emit_vorps_asm = aarch64_emit_vorps_asm;
    be->simd128->emit_vxorps_asm = aarch64_emit_vxorps_asm;
    be->rvv->emit_vshufps_asm = aarch64_emit_vshufps_asm;
    be->rvv->emit_vcvt_si2ss_asm = aarch64_emit_vcvt_si2ss_asm;
    be->rvv->emit_vcvt_ss2si_asm = aarch64_emit_vcvt_ss2si_asm;
    be->simd128->emit_cvtss2sd_asm = aarch64_emit_cvtss2sd_asm;
    be->simd128->emit_cvtsd2ss_asm = aarch64_emit_cvtsd2ss_asm;
    be->simd128->emit_vcmpss_asm = aarch64_emit_vcmpss_asm;
    be->simd128->emit_vcmpsd_asm = aarch64_emit_vcmpsd_asm;
    be->simd128->emit_v128_hadd_asm = aarch64_emit_v128_hadd_asm;
    be->simd128->emit_v128_hmin_asm = aarch64_emit_v128_hmin_asm;
    be->simd128->emit_v128_hmax_asm = aarch64_emit_v128_hmax_asm;
    be->simd128->emit_v128_load_strided_asm = aarch64_emit_v128_load_strided_asm;
    be->simd128->emit_v128_store_strided_asm = aarch64_emit_v128_store_strided_asm;
    be->simd128->emit_v128_gather_asm = aarch64_emit_v128_gather_asm;
    be->simd128->emit_v128_scatter_asm = aarch64_emit_v128_scatter_asm;
    be->simd128->emit_v128_cmp_asm = aarch64_emit_v128_cmp_asm;
    be->simd128->emit_v128_select_asm = aarch64_emit_v128_select_asm;

    /* SVE */
    be->sve->emit_sve_ptrue_asm = aarch64_emit_sve_ptrue_asm;
    be->sve->emit_sve_pfalse_asm = aarch64_emit_sve_pfalse_asm;
    be->sve->emit_sve_pstr_asm = aarch64_emit_sve_pstr_asm;
    be->sve->emit_sve_pldr_asm = aarch64_emit_sve_pldr_asm;
    be->sve->emit_sve_whilelt_asm = aarch64_emit_sve_whilelt_asm;
    be->sve->emit_sve_cnt_asm = aarch64_emit_sve_cnt_asm;
    be->sve->emit_sve_ld1_asm = aarch64_emit_sve_ld1_asm;
    be->sve->emit_sve_st1_asm = aarch64_emit_sve_st1_asm;
    be->sve->emit_sve_add_asm = aarch64_emit_sve_add_asm;
    be->sve->emit_sve_sub_asm = aarch64_emit_sve_sub_asm;
    be->sve->emit_sve_mul_asm = aarch64_emit_sve_mul_asm;
    be->sve->emit_sve_div_asm = aarch64_emit_sve_div_asm;
    be->sve->emit_sve_and_asm = aarch64_emit_sve_and_asm;
    be->sve->emit_sve_orr_asm = aarch64_emit_sve_orr_asm;
    be->sve->emit_sve_eor_asm = aarch64_emit_sve_eor_asm;
    be->sve->emit_sve_cmp_asm = aarch64_emit_sve_cmp_asm;
    be->sve->emit_sve_addv_asm = aarch64_emit_sve_addv_asm;
    be->sve->emit_sve_qadd_asm = aarch64_emit_sve_qadd_asm;
    be->sve->emit_sve_qsub_asm = aarch64_emit_sve_qsub_asm;
}
