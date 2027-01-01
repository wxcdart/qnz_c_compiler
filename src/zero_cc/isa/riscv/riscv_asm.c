/*
 * RISC-V Assembly Emitter
 * ISA-specific assembly emission for GNU Assembler (GAS) syntax
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv_internal.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/lowering_state.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"

/* Hardware register names for RISC-V (indexed by hardware number) */
static const char *riscv_hw_reg_names[] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

/* Get register name by hardware number */
const char *riscv_get_hw_reg_name(int phys_reg) {
    if (phys_reg >= 0 && phys_reg < 32) {
        return riscv_hw_reg_names[phys_reg];
    }
    return "a0";  /* Default */
}

/* Get vector register name by index */
static const char *riscv_get_vec_reg_name(int vec_reg_idx) {
    static const char *const riscv_vec_names[] = {
        "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
        "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15",
        "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
        "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"
    };
    if (vec_reg_idx < 0 || vec_reg_idx >= 32) {
        return "v0";  /* Default to v0 for invalid */
    }
    return riscv_vec_names[vec_reg_idx];
}

/* Prologue: allocate frame with s0 (fp) at top of local frame so negative offsets -off(s0) lie above sp */
static void riscv_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (c->lowering.is_frameless && !is_isr) return;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;

    if (is_isr) {
        const char *st_op = zc_target_is_32bit(c) ? "sw" : "sd";
        int slot_sz = zc_target_slot_size(c);
        static const char *caller_regs[] = {
            "t0", "t1", "t2", "a0", "a1", "a2", "a3", "a4",
            "a5", "a6", "a7", "t3", "t4", "t5", "t6"
        };
        fprintf(out, "\taddi\tsp, sp, -%d\n", 16 * slot_sz);
        for (int r = 0; r < 15; r++) {
            fprintf(out, "\t%s\t%s, %d(sp)\n", st_op, caller_regs[r], r * slot_sz);
        }
        if (c->lowering.is_frameless) return;
    }

    size_t aligned_sz = (stack_size + 15) & ~((size_t)15);
    int header = zc_target_caller_arg_offset(c);
    size_t total_alloc = aligned_sz + (size_t)header;

    if (c->lowering.frame_align > 16) {
        /* Realignment anchors saved registers to SP and the epilogue to s0. */
        const char *st_op = zc_target_is_32bit(c) ? "sw" : "sd";
        size_t N = (size_t)c->lowering.frame_align;
        size_t frame = (size_t)c->lowering.frame_delta;
        fprintf(out, "\taddi\tsp, sp, -%d\n", header);
        fprintf(out, "\t%s\tra, %d(sp)\n", st_op, zc_target_slot_size(c));
        fprintf(out, "\t%s\ts0, 0(sp)\n", st_op);
        fprintf(out, "\taddi\ts0, sp, 0\n");
        if (N < 4096) {
            fprintf(out, "\tandi\tsp, sp, -%zu\n", N);
        } else {
            /* N == 4096: ~(N-1) needs bits above the 12-bit andi immediate.
             * Use a register mask (t0 is free at function entry). */
            fprintf(out, "\tli\tt0, -%zu\n", N);
            fprintf(out, "\tand\tsp, sp, t0\n");
        }
        if (frame <= 2047) {
            fprintf(out, "\taddi\tsp, sp, -%zu\n", frame);
        } else {
            fprintf(out, "\tli\tt0, %zu\n", frame);
            fprintf(out, "\tsub\tsp, sp, t0\n");
        }

        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (reg == 8) continue; /* s0 already saved above */
            if (!((mask >> reg) & 1u)) continue;
            const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            int disp = (int)(frame - (size_t)offset);
            if (disp >= -2048 && disp <= 2047) {
                fprintf(out, "\t%s\t%s, %d(sp)\n", st_op, reg_name, disp);
            } else {
                fprintf(out, "\tli\tt0, %d\n", disp);
                fprintf(out, "\tadd\tt0, sp, t0\n");
                fprintf(out, "\t%s\t%s, 0(t0)\n", st_op, reg_name);
            }
        }
        /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling. */
        if (c->lowering.sp_snap_off > 0) {
            fprintf(out, "\t%s\tsp, %d(sp)\n", st_op,
                    (int)(frame - (size_t)c->lowering.sp_snap_off));
        }
        if (cur_fn && cur_fn->has_variadic_chain)
            BE(c)->core.emit_store_asm(c, 7 /* t2 */, zero_cc_frame_base_reg(c),
                                      zero_cc_frame_disp(c, -cur_fn->variadic_chain_off), out);
        return;
    }

    if (c->lowering.omit_frame_pointer) {
        /* FP omission preserves the s0 slot and frame geometry. */
        const char *s = (c->tgt.isa == ISA_RISCV32) ? "sw" : "sd";
        fprintf(out, "\taddi\tsp, sp, -%zu\n", total_alloc);
        fprintf(out, "\t%s\tra, %zu(sp)\n", s, aligned_sz + 8);

        /* Save callee-saved registers s1..s11 at (aligned_sz-offset)(sp) */
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (!((mask >> reg) & 1u)) continue;
            const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            fprintf(out, "\t%s\t%s, %d(sp)\n", s, reg_name,
                    (int)(aligned_sz - (size_t)offset));
        }
        /* Sprint 99: SP snapshot + entry-s0 snapshot (s0 is untouched in
         * OFP mode, so it still holds the caller's value). */
        if (c->lowering.sp_snap_off > 0) {
            fprintf(out, "\t%s\tsp, %d(sp)\n", s,
                    (int)(aligned_sz - (size_t)c->lowering.sp_snap_off));
            if (c->lowering.fp_snap_off > 0) {
                fprintf(out, "\t%s\ts0, %d(sp)\n", s,
                        (int)(aligned_sz - (size_t)c->lowering.fp_snap_off));
            }
        }
        if (cur_fn && cur_fn->has_variadic_chain)
            BE(c)->core.emit_store_asm(c, 7 /* t2 */, zero_cc_frame_base_reg(c),
                                      zero_cc_frame_disp(c, -cur_fn->variadic_chain_off), out);
        return;
    }

    const char *st_op = (c->tgt.isa == ISA_RISCV32) ? "sw" : "sd";
    if (total_alloc > 2047 || aligned_sz > 2047) {
        /* A large frame needs a computed save-slot address. */
        fprintf(out, "\tli\tt0, %zu\n", total_alloc);
        fprintf(out, "\tsub\tsp, sp, t0\n");
        fprintf(out, "\tli\tt1, %zu\n", aligned_sz);
        fprintf(out, "\tadd\tt0, sp, t1\n");
        fprintf(out, "\t%s\tra, %d(t0)\n", st_op, zc_target_slot_size(c));
        fprintf(out, "\t%s\ts0, 0(t0)\n", st_op);
        fprintf(out, "\tmv\ts0, t0\n");
    } else {
        fprintf(out, "\taddi\tsp, sp, -%zu\n", total_alloc);
        fprintf(out, "\t%s\tra, %zu(sp)\n", st_op, aligned_sz + (size_t)zc_target_slot_size(c));
        fprintf(out, "\t%s\ts0, %zu(sp)\n", st_op, aligned_sz);
        fprintf(out, "\taddi\ts0, sp, %zu\n", aligned_sz);
    }

    /* Save callee-saved registers s1..s11 at -offset(s0) (only allocated ones) */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (reg == 8) continue; /* s0 already saved above */
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        if (c->tgt.isa == ISA_RISCV32) {
            fprintf(out, "\tsw\t%s, -%d(s0)\n", reg_name, offset);
        } else {
            fprintf(out, "\tsd\t%s, -%d(s0)\n", reg_name, offset);
        }
    }
    /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling. */
    if (c->lowering.sp_snap_off > 0) {
        if (c->tgt.isa == ISA_RISCV32) {
            fprintf(out, "\tsw\tsp, -%d(s0)\n", (int)c->lowering.sp_snap_off);
        } else {
            fprintf(out, "\tsd\tsp, -%d(s0)\n", (int)c->lowering.sp_snap_off);
        }
    }
    if (cur_fn && cur_fn->has_variadic_chain)
        BE(c)->core.emit_store_asm(c, 7 /* t2 */, zero_cc_frame_base_reg(c),
                                  zero_cc_frame_disp(c, -cur_fn->variadic_chain_off), out);
}

static void riscv_emit_stack_guard_init_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = c->lowering.omit_frame_pointer ? "sp" : "s0";
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    const char *ld_op = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
    const char *sd_op = (c->tgt.isa == ISA_RISCV32) ? "sw" : "sd";
    fprintf(out, "\tlla\tt5, __stack_chk_guard\n");
    fprintf(out, "\t%s\tt5, 0(t5)\n", ld_op);
    fprintf(out, "\t%s\tt5, %d(%s)\n", sd_op, (int)disp, base_name);
    fprintf(out, "\tmv\tt5, zero\n");
}

static void riscv_emit_stack_guard_check_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = c->lowering.omit_frame_pointer ? "sp" : "s0";
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    const char *ld_op = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
    size_t fn_idx = c->lowering.current_func_idx;
    fprintf(out, "\t%s\tt5, %d(%s)\n", ld_op, (int)disp, base_name);
    fprintf(out, "\tlla\tt6, __stack_chk_guard\n");
    fprintf(out, "\t%s\tt6, 0(t6)\n", ld_op);
    fprintf(out, "\tbeq\tt5, t6, .LSP_ok_%zu\n", fn_idx);
    fprintf(out, "\tcall\t__stack_chk_fail\n");
    fprintf(out, ".LSP_ok_%zu:\n", fn_idx);
}

static void riscv_emit_return_asm(ZeroCCCompiler *c, ZeroCCFunction *cur_fn, FILE *out) {
    bool is_isr = cur_fn && cur_fn->is_interrupt;
    if (is_isr) {
        const char *ld_op = zc_target_is_32bit(c) ? "lw" : "ld";
        int slot_sz = zc_target_slot_size(c);
        static const char *caller_regs[] = {
            "t0", "t1", "t2", "a0", "a1", "a2", "a3", "a4",
            "a5", "a6", "a7", "t3", "t4", "t5", "t6"
        };
        for (int r = 0; r < 15; r++) {
            fprintf(out, "\t%s\t%s, %d(sp)\n", ld_op, caller_regs[r], r * slot_sz);
        }
        fprintf(out, "\taddi\tsp, sp, %d\n", 16 * slot_sz);
        if (cur_fn->interrupt_mode == 2) {
            fprintf(out, "\turet\n");
        } else if (cur_fn->interrupt_mode == 3) {
            fprintf(out, "\tsret\n");
        } else {
            fprintf(out, "\tmret\n");
        }
        return;
    }
    fprintf(out, "\tret\n");
}

/* Epilogue: restore callee-saved, restore ra/s0, deallocate frame, ret */
static void riscv_emit_epilogue_asm(ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    if (c->lowering.is_frameless) {
        riscv_emit_return_asm(c, cur_fn, out);
        return;
    }

    if (c->lowering.omit_frame_pointer && c->lowering.frame_align <= 16) {
        /* Option 4: no s0. aligned_sz = frame_delta. */
        size_t aligned_sz = (size_t)c->lowering.frame_delta;
        const char *l = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";

        /* Restore callee-saved registers (only allocated ones) */
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (!((mask >> reg) & 1u)) continue;
            const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            fprintf(out, "\t%s\t%s, %d(sp)\n", l, reg_name,
                    (int)(aligned_sz - (size_t)offset));
        }

        fprintf(out, "\t%s\tra, %zu(sp)\n", l, aligned_sz + 8);
        fprintf(out, "\taddi\tsp, sp, %zu\n", aligned_sz + 16);
        riscv_emit_return_asm(c, cur_fn, out);
        return;
    }

    /* Restore callee-saved registers s1..s11 (only allocated ones);
     * _Alignas realign mode: SP-anchored at frame-offset(sp). */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (reg == 8) continue;
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        const char *ld_op2 = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
        if (c->lowering.frame_align > 16) {
            int disp = (int)c->lowering.frame_delta - offset;
            if (disp >= -2048 && disp <= 2047) {
                fprintf(out, "\t%s\t%s, %d(sp)\n", ld_op2, reg_name, disp);
            } else {
                fprintf(out, "\tli\tt0, %d\n", disp);
                fprintf(out, "\tadd\tt0, sp, t0\n");
                fprintf(out, "\t%s\t%s, 0(t0)\n", ld_op2, reg_name);
            }
        } else if (c->tgt.isa == ISA_RISCV32) {
            fprintf(out, "\tlw\t%s, -%d(s0)\n", reg_name, offset);
        } else {
            fprintf(out, "\tld\t%s, -%d(s0)\n", reg_name, offset);
        }
    }

    const char *ld_op = zc_target_is_32bit(c) ? "lw" : "ld";
    fprintf(out, "\taddi\tsp, s0, 0\n");
    fprintf(out, "\t%s\tra, %d(sp)\n", ld_op, zc_target_slot_size(c));
    fprintf(out, "\t%s\ts0, 0(sp)\n", ld_op);
    int header = zc_target_caller_arg_offset(c);
    fprintf(out, "\taddi\tsp, sp, %d\n", header);
    riscv_emit_return_asm(c, cur_fn, out);
}

/* MOV_IMM: li dst, imm */
static void riscv_emit_mov_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tli\t%s, %ld\n", dst_name, (long)imm);
}

/* MOV_REG: mv dst, src */
static void riscv_emit_mov_reg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmv\t%s, %s\n", dst_name, src_name);
}

/* LOAD: ld/lw dst, offset(base) */
void riscv_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *op = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
    if (offset >= -2048 && offset <= 2047) {
        fprintf(out, "\t%s\t%s, %d(%s)\n", op, dst_name, offset, base_name);
    } else {
        /* S/I-type immediates are 12-bit; large frames need a register base.
         * t5 (x30) is the reserved address scratch (Sprint 109): t0/t1 may
         * hold a live 64-bit spill reload at this point. */
        int scratch = (dst != 30 && base != 30) ? 30 : ((dst != 5 && base != 5) ? 5 : 6);
        const char *sc_name = BE(c)->core.get_hw_reg_name(scratch);
        fprintf(out, "\tli\t%s, %d\n", sc_name, (int)offset);
        fprintf(out, "\tadd\t%s, %s, %s\n", sc_name, base_name, sc_name);
        fprintf(out, "\t%s\t%s, 0(%s)\n", op, dst_name, sc_name);
    }
}

/* STORE: sd/sw src, offset(base) */
void riscv_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *op = (c->tgt.isa == ISA_RISCV32) ? "sw" : "sd";
    if (offset >= -2048 && offset <= 2047) {
        fprintf(out, "\t%s\t%s, %d(%s)\n", op, src_name, offset, base_name);
    } else {
        /* S/I-type immediates are 12-bit; large frames need a register base
         * (t5 = reserved address scratch; see riscv_emit_load_asm). */
        int scratch = (src != 30 && base != 30) ? 30 : ((src != 5 && base != 5) ? 5 : 6);
        const char *sc_name = BE(c)->core.get_hw_reg_name(scratch);
        fprintf(out, "\tli\t%s, %d\n", sc_name, (int)offset);
        fprintf(out, "\tadd\t%s, %s, %s\n", sc_name, base_name, sc_name);
        fprintf(out, "\t%s\t%s, 0(%s)\n", op, src_name, sc_name);
    }
}

/* ADD: add dst, src1, src2 */
static void riscv_emit_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tadd\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* SUB: sub dst, src1, src2 */
static void riscv_emit_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tsub\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* MUL: mul dst, src1, src2 */
static void riscv_emit_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tmul\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* DIV: div/divu dst, src1, src2 */
static void riscv_emit_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    const char *op = c->lowering.div_is_unsigned ? "divu" : "div";
    fprintf(out, "\t%s\t%s, %s, %s\n", op, dst_name, src1_name, src2_name);
}

/* MOD: rem/remu dst, src1, src2 */
static void riscv_emit_mod_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    const char *op = c->lowering.div_is_unsigned ? "remu" : "rem";
    fprintf(out, "\t%s\t%s, %s, %s\n", op, dst_name, src1_name, src2_name);
}

/* AND: and dst, src1, src2 */
static void riscv_emit_and_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tand\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* OR: or dst, src1, src2 */
static void riscv_emit_or_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tor\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* XOR: xor dst, src1, src2 */
static void riscv_emit_xor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\txor\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* SLL: sll dst, src, shift */
static void riscv_emit_shl_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tsll\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* SRL: srl dst, src, shift */
static void riscv_emit_shr_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tsrl\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* SRA: sra dst, src, shift */
static void riscv_emit_sar_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);
    fprintf(out, "\tsra\t%s, %s, %s\n", dst_name, src_name, shift_name);
}

/* SEXT/ZEXT: in-place, via slli+srai (sext) or andi / slli+srli (zext). */
static void riscv_emit_extend_asm(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark"; 8+ = zero-extend
         * flag): at most a move is needed. */
        if (dst != src)
            fprintf(out, "\tmv\t%s, %s\n", dst_name, src_name);
        return;
    }
    int shamt = (width == 1) ? 56 : (width == 2) ? 48 : 32;
    if (c->tgt.isa == ISA_RISCV32) {
        if (sign) {
            int shamt = (width == 1) ? 24 : (width == 2) ? 16 : 0;
            if (shamt > 0) {
                fprintf(out, "\tslli\t%s, %s, %d\n", dst_name, src_name, shamt);
                fprintf(out, "\tsrai\t%s, %s, %d\n", dst_name, dst_name, shamt);
            } else if (dst != src) {
                fprintf(out, "\tmv\t%s, %s\n", dst_name, src_name);
            }
        } else if (width == 1) {
            fprintf(out, "\tandi\t%s, %s, 0xff\n", dst_name, src_name);
        } else if (width == 2) {
            fprintf(out, "\tslli\t%s, %s, 16\n", dst_name, src_name);
            fprintf(out, "\tsrli\t%s, %s, 16\n", dst_name, dst_name);
        } else if (dst != src) {
            fprintf(out, "\tmv\t%s, %s\n", dst_name, src_name);
        }
        return;
    }
    if (sign) {
        fprintf(out, "\tslli\t%s, %s, %d\n", dst_name, src_name, shamt);
        fprintf(out, "\tsrai\t%s, %s, %d\n", dst_name, dst_name, shamt);
    } else if (width == 1) {
        fprintf(out, "\tandi\t%s, %s, 0xff\n", dst_name, src_name);
    } else if (width == 2) {
        /* andi's 12-bit signed immediate cannot hold 0xffff; use the
         * shift pair (as the RV32 branch above and the MC emitter do). */
        fprintf(out, "\tslli\t%s, %s, %d\n", dst_name, src_name, shamt);
        fprintf(out, "\tsrli\t%s, %s, %d\n", dst_name, dst_name, shamt);
    } else {
        fprintf(out, "\tslli\t%s, %s, 32\n", dst_name, src_name);
        fprintf(out, "\tsrli\t%s, %s, 32\n", dst_name, dst_name);
    }
}

/* CMP: no instruction needed; operands recorded in c->lowering.cmp_src1/2 (mirrors MC). */

static void riscv_emit_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    (void)src1; (void)src2; (void)out;
    c->lowering.cmp_is_64 = 0;  /* a 32-bit compare (Sprint 170) */
}


/* Sprint 538 (S-D part 2): immediate-form ALU text twin. */
static void riscv_emit_alu_imm_asm(ZeroCCCompiler *c, uint16_t op, int dst,
                                   int src1, int64_t imm, FILE *out) {
    const char *d = BE(c)->core.get_hw_reg_name(dst);
    const char *s = BE(c)->core.get_hw_reg_name(src1);
    const char *mnem;
    int64_t v = imm;
    switch (op) {
    case OP_ADD: mnem = "addi"; break;
    case OP_SUB: mnem = "addi"; v = -imm; break;
    case OP_AND: mnem = "andi"; break;
    case OP_OR:  mnem = "ori"; break;
    case OP_XOR: mnem = "xori"; break;
    case OP_SHL: mnem = "slli"; break;
    case OP_SHR: mnem = "srli"; break;
    case OP_SAR: mnem = "srai"; break;
    default: return;
    }
    fprintf(out, "\t%s\t%s, %s, %lld\n", mnem, d, s, (long long)v);
}

/* Materialize the exact FP predicate at its consumer, like raw emission. */
static void riscv_emit_fp_pred_asm(ZeroCCCompiler *c, const char *dst_name,
                                  int cond, FILE *out) {
    const char *s1 = BE(c)->regs->fp_regs[c->lowering.cmp_src1], *s2 = BE(c)->regs->fp_regs[c->lowering.cmp_src2];
    switch (cond) {
        case CC_LT: fprintf(out, "\tflt.d\t%s, %s, %s\n", dst_name, s1, s2); break;
        case CC_LE: fprintf(out, "\tfle.d\t%s, %s, %s\n", dst_name, s1, s2); break;
        case CC_GT: fprintf(out, "\tflt.d\t%s, %s, %s\n", dst_name, s2, s1); break;
        case CC_GE: fprintf(out, "\tfle.d\t%s, %s, %s\n", dst_name, s2, s1); break;
        case CC_EQ: fprintf(out, "\tfeq.d\t%s, %s, %s\n", dst_name, s1, s2); break;
        case 12: { const char *t = strcmp(dst_name, "t0") ? "t0" : "t1";  /* unordered */
            fprintf(out, "\tfeq.d\t%s, %s, %s\n\tfeq.d\t%s, %s, %s\n", dst_name, s1, s1, t, s2, s2);
            fprintf(out, "\tand\t%s, %s, %s\n\txori\t%s, %s, 1\n", dst_name, dst_name, t, dst_name, dst_name); } break;
        default:
            fprintf(out, "\tfeq.d\t%s, %s, %s\n", dst_name, s1, s2);
            fprintf(out, "\txori\t%s, %s, 1\n", dst_name, dst_name);
            break;
    }
}

/* COND_SET: materialize predicate into dst (mirrors riscv64_emit_cond_set). */
static void riscv_emit_cond_set_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (c->lowering.cmp_is_64) {
        riscv_emit_64_pred_asm(c, dst, cond, out);  /* Sprint 170 (rv32 i64) */
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, dst_name, cond, out);
        return;
    }
    const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
    const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
    switch (cond) {
        case 0: /* CC_LT: s1 < s2 */
            fprintf(out, "\tslt\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            break;
        case 1: /* CC_LE: !(s2 < s1) */
            fprintf(out, "\tslt\t%s, %s, %s\n", dst_name, s2_name, s1_name);
            fprintf(out, "\txori\t%s, %s, 1\n", dst_name, dst_name);
            break;
        case 2: /* CC_GT: s2 < s1 */
            fprintf(out, "\tslt\t%s, %s, %s\n", dst_name, s2_name, s1_name);
            break;
        case 3: /* CC_GE: !(s1 < s2) */
            fprintf(out, "\tslt\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            fprintf(out, "\txori\t%s, %s, 1\n", dst_name, dst_name);
            break;
        case 4: /* CC_EQ: s1 == s2 */
            fprintf(out, "\tsub\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            fprintf(out, "\tseqz\t%s, %s\n", dst_name, dst_name);
            break;
        case 6: /* CC_ULT: (uint)s1 < (uint)s2 */
            fprintf(out, "\tsltu\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            break;
        case 7: /* CC_ULE: !((uint)s2 < (uint)s1) */
            fprintf(out, "\tsltu\t%s, %s, %s\n", dst_name, s2_name, s1_name);
            fprintf(out, "\txori\t%s, %s, 1\n", dst_name, dst_name);
            break;
        case 8: /* CC_UGT: (uint)s2 < (uint)s1 */
            fprintf(out, "\tsltu\t%s, %s, %s\n", dst_name, s2_name, s1_name);
            break;
        case 9: /* CC_UGE: !((uint)s1 < (uint)s2) */
            fprintf(out, "\tsltu\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            fprintf(out, "\txori\t%s, %s, 1\n", dst_name, dst_name);
            break;
        case 5: /* CC_NE: s1 != s2 */
        default:
            fprintf(out, "\tsub\t%s, %s, %s\n", dst_name, s1_name, s2_name);
            fprintf(out, "\tsnez\t%s, %s\n", dst_name, dst_name);
            break;
    }
}

/* NEG: sub dst, zero, src */
static void riscv_emit_neg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tsub\t%s, zero, %s\n", dst_name, src_name);
}

/* ADD_IMM: addi dst, dst, imm (Sprint 40: was missing from -S) */
static void riscv_emit_add_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddi\t%s, %s, %ld\n", dst_name, dst_name, (long)imm);
}

/* SUB_IMM: addi dst, dst, -imm */
static void riscv_emit_sub_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddi\t%s, %s, %ld\n", dst_name, dst_name, (long)(-imm));
}

/* INC: addi dst, dst, 1 */
static void riscv_emit_inc_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddi\t%s, %s, 1\n", dst_name, dst_name);
}

/* DEC: addi dst, dst, -1 */
static void riscv_emit_dec_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddi\t%s, %s, -1\n", dst_name, dst_name);
}

/* NOT: xori dst, src, -1 (copy src first when distinct) */
static void riscv_emit_not_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (dst != src) {
        const char *src_name = BE(c)->core.get_hw_reg_name(src);
        fprintf(out, "\tmv\t%s, %s\n", dst_name, src_name);
    }
    fprintf(out, "\txori\t%s, %s, -1\n", dst_name, dst_name);
}

/* LEA: addi dst, base, offset */
static void riscv_emit_lea_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset >= -2048 && offset <= 2047) {
        fprintf(out, "\taddi\t%s, %s, %d\n", dst_name, base_name, offset);
    } else {
        /* addi's 12-bit immediate caps offsets at +/-2047 (t5 = reserved
         * address scratch; t0 may hold a live spill reload). */
        int scratch = (dst != 30 && base != 30) ? 30 : ((dst != 5 && base != 5) ? 5 : 6);
        const char *sc_name = BE(c)->core.get_hw_reg_name(scratch);
        fprintf(out, "\tli\t%s, %d\n", sc_name, offset);
        fprintf(out, "\tadd\t%s, %s, %s\n", dst_name, base_name, sc_name);
    }
}

/* DEREF: ld/lw dst, 0(src) */
static void riscv_emit_deref_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *op = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
    fprintf(out, "\t%s\t%s, 0(%s)\n", op, dst_name, src_name);
}

/* PARAM_SAVE_INT: save incoming integer parameter a0..a7 to -offset(s0) (or SP+delta) */
static void riscv_emit_param_save_int_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out) {
    if (reg_idx < 0 || reg_idx >= 8) return;
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    const char *s = (c->tgt.isa == ISA_RISCV32) ? "sw" : "sd";
    int32_t disp = zero_cc_frame_disp(c, -offset);
    if (disp >= -2048 && disp <= 2047) {
        fprintf(out, "\t%s\ta%d, %d(%s)\n", s, reg_idx, (int)disp, base_name);
    } else {
        /* S-type immediate is 12-bit; large frames need a register base */
        fprintf(out, "\tli\tt0, %d\n", (int)disp);
        fprintf(out, "\tadd\tt0, %s, t0\n", base_name);
        fprintf(out, "\t%s\ta%d, 0(t0)\n", s, reg_idx);
    }
}

/* PARAM_SAVE_FP: save incoming FP parameter fa0..fa7 to -offset(s0) (or SP+delta) */
static void riscv_emit_param_save_fp_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out) {
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int32_t disp = zero_cc_frame_disp(c, -offset);
    if (is_single == 5) {
        /* _Float16 parameter: fmv the FP register's bits to t0 and
         * store only the low 16 (the binary16 pattern). */
        fprintf(out, "\t%s\tt0, fa%d\n", (c->tgt.isa == ISA_RISCV32) ? "fmv.x.w" : "fmv.x.d", reg_idx);
        if (disp >= -2048 && disp <= 2047) {
            fprintf(out, "\tsh\tt0, %d(%s)\n", (int)disp, base_name);
        } else {
            fprintf(out, "\tli\tt1, %d\n", (int)disp);
            fprintf(out, "\tadd\tt1, %s, t1\n", base_name);
            fprintf(out, "\tsh\tt0, 0(t1)\n");
        }
        return;
    }
    if (is_single) {
        /* Sprint 115m: raw low-32 store - the incoming register's low 32
         * bits ARE the ABI float pattern (no fcvt.s.d narrow). */
        if (disp >= -2048 && disp <= 2047) {
            fprintf(out, "\tfsw\tfa%d, %d(%s)\n", reg_idx, (int)disp, base_name);
        } else {
            fprintf(out, "\tli\tt0, %d\n", (int)disp);
            fprintf(out, "\tadd\tt0, %s, t0\n", base_name);
            fprintf(out, "\tfsw\tfa%d, 0(t0)\n", reg_idx);
        }
    } else {
        /* Double params are 8 bytes on rv32 too (raw twin always fsd). */
        const char *s = "fsd";
        if (disp >= -2048 && disp <= 2047) {
            fprintf(out, "\t%s\tfa%d, %d(%s)\n", s, reg_idx, (int)disp, base_name);
        } else {
            fprintf(out, "\tli\tt0, %d\n", (int)disp);
            fprintf(out, "\tadd\tt0, %s, t0\n", base_name);
            fprintf(out, "\t%s\tfa%d, 0(t0)\n", s, reg_idx);
        }
    }
}

static void riscv_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out) {
    static const char *int_arg_regs[] = {"a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"};
    static const char *fp_arg_regs[] = {"fa0", "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7"};

    int int_arg_idx = 0;
    int fp_arg_idx = 0;
    int indirect_temp = -1;
    int chain_temp = -1;
    int int_src_regs[9], int_reg_temps[9];
    int fp_arg_temps[8];
    int int_arg_temps[IR_CALL_MAX_ARGS];
    int total_int_count = 0;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;

    for (int i = 0; i < arg_count; i++) {
        int temp = arg_temps[i];
        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        int arg_is_fp = is_fp ? is_fp[i] : 0;

        if (arg_is_fp == 2) {
            indirect_temp = temp;
        } else if (arg_is_fp == ZC_CALL_ARG_CHAIN) {
            chain_temp = temp;
        } else if (arg_is_fp == 1 && (stack_pos ? stack_pos[i] : 255) >= 255 && fp_arg_idx < 8) {
            fp_arg_temps[fp_arg_idx++] = temp;
        } else if (arg_is_fp == 0) {
            int_arg_temps[total_int_count++] = temp;
            if ((!stack_pos || stack_pos[i] >= 255) && int_arg_idx < 8) { /* 732: stack words aren't reg args */
                int_reg_temps[int_arg_idx] = temp; int_src_regs[int_arg_idx++] = phys_reg;
            }
        }
    }
    if (!func_name && indirect_temp >= 0) {
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, indirect_temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            BE(c)->core.emit_load_asm(c, 6 /* t1 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
        } else {
            int r_callee = regalloc_get_reg_for_temp(&c->regalloc, indirect_temp);
            fprintf(out, "\tmv\tt1, %s\n", BE(c)->core.get_hw_reg_name(r_callee));
        }
    }

    /* Stack args (from stack_pos): integer args beyond a0..a7 AND FP args
     * beyond fa0..fa7, in original argument order. Allocate 16-byte aligned,
     * slot k at k(sp). FP slots use the 64-bit fsd store (float args read
     * back as their low 32 bits by the callee's flw). */
    int n_stack = 0;
    int stack_pos_list[IR_CALL_MAX_ARGS] = {0};
    for (int i = 0; i < arg_count && i < IR_CALL_MAX_ARGS; i++) {
        int arg_pos = stack_pos ? stack_pos[i] : 255;
        if (arg_pos < 255 && arg_pos < IR_CALL_MAX_ARGS) {
            stack_pos_list[arg_pos] = i;
            if (arg_pos + 1 > n_stack) n_stack = arg_pos + 1;
        }
    }
    int legacy_n_stack = (!stack_pos && total_int_count > 8) ? total_int_count - 8 : 0;
    int stack_alloc = 0;
    int ptr_slot = zc_target_slot_size(c);
    const char *st_ptr = zc_target_is_32bit(c) ? "sw" : "sd";
    const char *ld_ptr = zc_target_is_32bit(c) ? "lw" : "ld";
    if (stack_pos) {
        stack_alloc = ((n_stack * ptr_slot) + 15) & ~15;
        if (n_stack > 0) {
            fprintf(out, "\taddi\tsp, sp, -%d\n", stack_alloc);
            for (int pos = 0; pos < n_stack; pos++) {
                int i = stack_pos_list[pos];
                int arg_is_fp = is_fp ? is_fp[i] : 0;
                if (arg_is_fp == 1) {
                    int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                    if (sp >= 0) {
                        /* Copy the full spilled FP value through t0. */
                        int32_t off = spill_base_offset + (sp + 1) * 8;
                        BE(c)->core.emit_load_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                        fprintf(out, "\t%s\tt0, %d(sp)\n", st_ptr, pos * 8);
                        if (zc_target_is_32bit(c)) {
                            BE(c)->core.emit_load_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off + 4, stack_alloc), out);
                            fprintf(out, "\tsw\tt0, %d(sp)\n", pos * 8 + 4);
                        }
                    } else {
                        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                        const char *vname = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                                 ? BE(c)->regs->fp_regs[phys_reg]
                                                 : BE(c)->core.get_vec_reg_name(phys_reg);
                        fprintf(out, "\tfsd\t%s, %d(sp)\n", vname, pos * 8);
                    }
                } else {
                    int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                    if (sp >= 0) {
                        int32_t off = spill_base_offset + (sp + 1) * 8;
                        BE(c)->core.emit_load_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                        fprintf(out, "\t%s\tt0, %d(sp)\n", st_ptr, pos * ptr_slot);
                    } else {
                        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                        fprintf(out, "\t%s\t%s, %d(sp)\n", st_ptr, BE(c)->core.get_hw_reg_name(phys_reg), pos * ptr_slot);
                    }
                }
            }
        }
    } else {
        n_stack = legacy_n_stack;
        stack_alloc = ((n_stack * ptr_slot) + 15) & ~15;
        if (n_stack > 0) {
            fprintf(out, "\taddi\tsp, sp, -%d\n", stack_alloc);
            for (int a = 8; a < total_int_count; a++) {
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_arg_temps[a]);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    BE(c)->core.emit_load_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                    fprintf(out, "\t%s\tt0, %d(sp)\n", st_ptr, (a - 8) * ptr_slot);
                } else {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, int_arg_temps[a]);
                    fprintf(out, "\t%s\t%s, %d(sp)\n", st_ptr, BE(c)->core.get_hw_reg_name(phys_reg), (a - 8) * ptr_slot);
                }
            }
        }
    }

    /* Parallel move of FP arguments via stack, same idiom as int below. */
    if (fp_arg_idx > 0) {
        int alloc_bytes = ((fp_arg_idx * 8) + 15) & ~15;
        fprintf(out, "\taddi\tsp, sp, -%d\n", alloc_bytes);
        for (int a = 0; a < fp_arg_idx; a++) {
            if (regalloc_get_spill_slot_for_temp(&c->regalloc, fp_arg_temps[a]) < 0) {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, fp_arg_temps[a]);
                const char *rn = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                     ? BE(c)->regs->fp_regs[phys_reg]
                                     : BE(c)->core.get_vec_reg_name(phys_reg);
                fprintf(out, "\tfsd\t%s, %d(sp)\n", rn, a * 8);
            }
        }
        for (int a = 0; a < fp_arg_idx; a++) {
            /* Float args reload with flw so fa is NaN-boxed (hard-float ABI). */
            const IRCallMeta *call_meta = (const IRCallMeta *)c->asm_st.cur_call_meta;
            bool f32_arg = call_meta && a < call_meta->fp_count && call_meta->fp_kinds[a] == ZC_FPSLOT_F32;
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, fp_arg_temps[a]);
            if (call_meta && a < call_meta->fp_count && call_meta->fp_kinds[a] == 0 &&
                call_meta->fp_offsets[a] > 0 && BE(c)->core.emit_load_fp_asm) {
                /* Sprint 760: kind-0 helper args live in the slot, not the temp. */
                int fp_arg_reg = backend_get_fp_arg_reg(BE(c), a);
                if (fp_arg_reg >= 0) BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c),
                    zero_cc_frame_disp_at(c, -call_meta->fp_offsets[a], stack_alloc + alloc_bytes), out);
            } else if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                int fp_arg_reg = backend_get_fp_arg_reg(BE(c), a);
                if (f32_arg && fp_arg_reg >= 0) {
                    int32_t dsp = zero_cc_frame_disp_at(c, -off, stack_alloc + alloc_bytes);
                    if (dsp >= -2048 && dsp <= 2047) {
                        fprintf(out, "\tflw\t%s, %d(%s)\n", fp_arg_regs[a], (int)dsp,
                                BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                    } else {
                        fprintf(out, "\tli\tt5, %d\n", (int)dsp);
                        fprintf(out, "\tadd\tt5, %s, t5\n", BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                        fprintf(out, "\tflw\t%s, 0(t5)\n", fp_arg_regs[a]);
                    }
                } else if (BE(c)->core.emit_load_fp_asm && fp_arg_reg >= 0) {
                    BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c),
                                                 zero_cc_frame_disp_at(c, -off, stack_alloc + alloc_bytes), out);
                }
            } else if (f32_arg) {
                fprintf(out, "\tflw\t%s, %d(sp)\n", fp_arg_regs[a], a * 8);
            } else {
                fprintf(out, "\tfld\t%s, %d(sp)\n", fp_arg_regs[a], a * 8);
            }
        }
        fprintf(out, "\taddi\tsp, sp, %d\n", alloc_bytes);
    }

    /* Parallel move of integer arguments via stack so a0..a7 don't clobber each other */
    int chain_idx = -1;
    if (chain_temp >= 0) {
        chain_idx = int_arg_idx;
        int_reg_temps[int_arg_idx] = chain_temp;
        int_src_regs[int_arg_idx++] = regalloc_get_reg_for_temp(&c->regalloc, chain_temp);
    }
    if (int_arg_idx > 0) {
        int alloc_bytes = ((int_arg_idx * ptr_slot) + 15) & ~15;
        fprintf(out, "\taddi\tsp, sp, -%d\n", alloc_bytes);
        for (int a = 0; a < int_arg_idx; a++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_reg_temps[a]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc + alloc_bytes), out);
                fprintf(out, "\t%s\tt0, %d(sp)\n", st_ptr, a * ptr_slot);
            } else {
                fprintf(out, "\t%s\t%s, %d(sp)\n", st_ptr, BE(c)->core.get_hw_reg_name(int_src_regs[a]), a * ptr_slot);
            }
        }
        for (int a = 0; a < int_arg_idx; a++) {
            fprintf(out, "\t%s\t%s, %d(sp)\n", ld_ptr, (a == chain_idx ? "t2" : int_arg_regs[a]), a * ptr_slot);
        }
        fprintf(out, "\taddi\tsp, sp, %d\n", alloc_bytes);
    }

    if (!func_name && indirect_temp >= 0) {
        fprintf(out, "\tjalr\tra, 0(t1)\n");
    } else if (func_name) {
        fprintf(out, "\tcall\t%s\n", func_name);
    }

    if (n_stack > 0) {
        fprintf(out, "\taddi\tsp, sp, %d\n", stack_alloc);
    }
}

/* RET: ret (jalr zero, ra) or mret/sret/uret */
static void riscv_emit_ret_asm(ZeroCCCompiler *c, FILE *out) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    riscv_emit_return_asm(c, cur_fn, out);
}

/* OS syscall (GAS text form). Same ABI and clobber logic as
 * riscv_emit_syscall in riscv.c: number in a7, args 1-6 in a0-a5, result
 * in a0 (= VREG_0). ecall clobbers the caller-saved set, so the
 * allocatable clobbered registers that may hold live values (t2, a1-a7,
 * t3-t6) are saved in a 16-byte-aligned stack region before `ecall` and
 * restored after. Store/load width follows the target (sd/ld vs sw/lw).
 * Spill reloads use t1 (scratch_reg2), the same idiom as call_asm. */
static void riscv_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const int linux_syscall_regs[7] = {17, 10, 11, 12, 13, 14, 15}; /* a7, a0-a5 */
    static const int clobbered_live_regs[] = {7, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
    static const int n_save = 12;
    int slot = zc_target_slot_size(c);
    const char *st = zc_target_is_32bit(c) ? "sw" : "sd";
    const char *ld = zc_target_is_32bit(c) ? "lw" : "ld";
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 7) ? arg_count : 7;

    /* Save the live values the kernel would clobber. */
    fprintf(out, "\taddi\tsp, sp, -%d\n", n_save * slot);
    for (int r = 0; r < n_save; r++) {
        fprintf(out, "\t%s\t%s, %d(sp)\n", st,
                BE(c)->core.get_hw_reg_name(clobbered_live_regs[r]), r * slot);
    }
    int32_t extra_sp = n_save * slot;

    /* Parallel move of the syscall arguments. */
    if (n > 0) {
        int alloc_bytes = ((n * slot) + 15) & ~15;
        fprintf(out, "\taddi\tsp, sp, -%d\n", alloc_bytes);
        for (int a = 0; a < n; a++) {
            int temp = arg_temps[a];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 6 /* t1 */, zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp_at(c, -off, extra_sp + alloc_bytes), out);
                fprintf(out, "\t%s\tt1, %d(sp)\n", st, a * slot);
            } else {
                fprintf(out, "\t%s\t%s, %d(sp)\n", st,
                        BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp)), a * slot);
            }
        }
        for (int a = n - 1; a >= 0; a--) {
            /* Read back into the syscall register (LIFO). */
            fprintf(out, "\t%s\t%s, %d(sp)\n", ld,
                    BE(c)->core.get_hw_reg_name(linux_syscall_regs[a]), a * slot);
        }
        fprintf(out, "\taddi\tsp, sp, %d\n", alloc_bytes);
    }

    fprintf(out, "\tecall\n");

    /* Restore the saved registers (reverse order) and free the region. */
    for (int r = n_save - 1; r >= 0; r--) {
        fprintf(out, "\t%s\t%s, %d(sp)\n", ld,
                BE(c)->core.get_hw_reg_name(clobbered_live_regs[r]), r * slot);
    }
    fprintf(out, "\taddi\tsp, sp, %d\n", n_save * slot);
}

/* OS clone (SYS_clone = 220). Arguments: flags, child_sp, ptid, tls, ctid */
static void riscv_emit_clone_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const int clone_regs[5] = {10, 11, 12, 13, 14}; /* a0-a4 */
    int is_rv32 = (BE(c)->isa == ISA_RISCV32);
    int slot = is_rv32 ? 4 : 8;
    const char *st = is_rv32 ? "sw" : "sd";
    const char *ld = is_rv32 ? "lw" : "ld";
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 5) ? arg_count : 5;
    if (n > 0) {
        int alloc_bytes = ((n * slot) + 15) & ~15;
        fprintf(out, "\taddi\tsp, sp, -%d\n", alloc_bytes);
        for (int a = 0; a < n; a++) {
            int temp = arg_temps[a];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                BE(c)->core.emit_load_asm(c, 6 /* t1 */, zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp_at(c, -off, alloc_bytes), out);
                fprintf(out, "\t%s\tt1, %d(sp)\n", st, a * slot);
            } else {
                fprintf(out, "\t%s\t%s, %d(sp)\n", st,
                        BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp)), a * slot);
            }
        }
        for (int a = n - 1; a >= 0; a--) {
            fprintf(out, "\t%s\t%s, %d(sp)\n", ld,
                    BE(c)->core.get_hw_reg_name(clone_regs[a]), a * slot);
        }
        fprintf(out, "\taddi\tsp, sp, %d\n", alloc_bytes);
    }
    fprintf(out, "\tli\ta7, 220\n");
    fprintf(out, "\tecall\n");
    fprintf(out, "\tbnez\ta0, 1f\n");
    fprintf(out, "\tmv\ts0, zero\n");
    if (is_rv32) {
        fprintf(out, "\tlw\ta1, 0(sp)\n");
        fprintf(out, "\tlw\ta0, 4(sp)\n");
    } else {
        fprintf(out, "\tld\ta1, 0(sp)\n");
        fprintf(out, "\tld\ta0, 8(sp)\n");
    }
    fprintf(out, "\taddi\tsp, sp, 16\n");
    fprintf(out, "\tjalr\ta1\n");
    fprintf(out, "\tli\ta7, 93\n");
    fprintf(out, "\tecall\n");
    fprintf(out, "\tebreak\n");
    fprintf(out, "1:\n");
}

/* LABEL: label: */
static void riscv_emit_label_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "%s:\n", label);
}

/* JMP: j label */
static void riscv_emit_jmp_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tj\t%s\n", label);
}

/* JEQ: beq s1, s2, label */
static void riscv_emit_jeq_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 4 /* EQ */, out);
        fprintf(out, "\tbeq\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_EQ, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tbeq\t%s, %s, %s\n", s1_name, s2_name, label);
    }
}

/* JNE: bne s1, s2, label */
static void riscv_emit_jne_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 5 /* NE */, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_NE, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tbne\t%s, %s, %s\n", s1_name, s2_name, label);
    }
}

/* JLT: blt s1, s2, label */
static void riscv_emit_jlt_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 0 /* LT */, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_LT, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tblt\t%s, %s, %s\n", s1_name, s2_name, label);
    }
}

/* JLE: bge s2, s1, label (ble s1, s2) */
static void riscv_emit_jle_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 1 /* LE */, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_LE, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tbge\t%s, %s, %s\n", s2_name, s1_name, label);
    }
}

/* JGT: blt s2, s1, label (bgt s1, s2) */
static void riscv_emit_jgt_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 2 /* GT */, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_GT, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tblt\t%s, %s, %s\n", s2_name, s1_name, label);
    }
}

/* JGE: bge s1, s2, label */
static void riscv_emit_jge_asm(ZeroCCCompiler *c, const char *label, FILE *out) {
    if (c->lowering.cmp_is_64) {  /* Sprint 170 (rv32 i64) */
        riscv_emit_64_pred_asm(c, 5 /* t0 */, 3 /* GE */, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
        return;
    }
    if (c->lowering.cmp_is_fp) {
        riscv_emit_fp_pred_asm(c, "t0", CC_GE, out);
        fprintf(out, "\tbne\tt0, zero, %s\n", label);
    } else {
        const char *s1_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src1);
        const char *s2_name = BE(c)->core.get_hw_reg_name(c->lowering.cmp_src2);
        fprintf(out, "\tbge\t%s, %s, %s\n", s1_name, s2_name, label);
    }
}

/* FP LOAD: fld fa, offset(base) */
static void riscv_emit_load_fp_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset >= -2048 && offset <= 2047) {
        fprintf(out, "\tfld\t%s, %d(%s)\n", dst_name, offset, base_name);
    } else {
        fprintf(out, "\tli\tt5, %d\n", (int)offset);
        fprintf(out, "\tadd\tt5, %s, t5\n", base_name);
        fprintf(out, "\tfld\t%s, 0(t5)\n", dst_name);
    }
}

/* FP STORE: fsd fa, offset(base) */
static void riscv_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->regs->fp_regs[src];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset >= -2048 && offset <= 2047) {
        fprintf(out, "\tfsd\t%s, %d(%s)\n", src_name, offset, base_name);
    } else {
        fprintf(out, "\tli\tt5, %d\n", (int)offset);
        fprintf(out, "\tadd\tt5, %s, t5\n", base_name);
        fprintf(out, "\tfsd\t%s, 0(t5)\n", src_name);
    }
}

/* FP ADD: fadd.s/d dst, src1, src2 */
static void riscv_emit_fp_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfadd.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* FP SUB: fsub.s/d dst, src1, src2 */
static void riscv_emit_fp_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfsub.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* FP MUL: fmul.s/d dst, src1, src2 */
static void riscv_emit_fp_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfmul.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* FP DIV: fdiv.s/d dst, src1, src2 */
static void riscv_emit_fp_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    fprintf(out, "\tfdiv.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* FP MOV: fmv.s/d dst, src */
static void riscv_emit_fp_mov_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src_name = BE(c)->regs->fp_regs[src];
    fprintf(out, "\tfmv.d\t%s, %s\n", dst_name, src_name);
}

/* FP CMP: the dispatch records operands; no instruction until consumed. */
static void riscv_emit_fp_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    (void)c; (void)src1; (void)src2; (void)out;
}

/* RV64 saves only unconsumed GPs and materializes the start pointer. */
static void riscv_emit_variadic_spill_asm(ZeroCCCompiler *c, int first, int32_t base_offset, FILE *out) {
    if (c->tgt.isa == ISA_RISCV32) {
        int fp = BE(c)->fp_reg;
        int entry = zc_target_caller_arg_offset(c);
        int gp_base = entry - ZC_RV32_VA_SAVE;
        for (int off = first; off < entry; off += ZC_VA32_WORD) {
            int arg = (off - gp_base) / ZC_VA32_WORD;
            riscv_emit_store_asm(c, BE(c)->conv->int_arg_regs[arg], fp, off, out);
        }
        BE(c)->core.emit_lea_asm(c, 5 /* t0 */, fp, first, out);
        riscv_emit_store_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -base_offset), out);
        return;
    }
    int fp = BE(c)->fp_reg;
    for (int disp = first; disp < ZC_RV64_VA_ENTRY; disp += ZC_RV64_VA_WORD) {
        int i = (disp - ZC_RV64_VA_GP_BASE) / ZC_RV64_VA_WORD;
        riscv_emit_store_asm(c, BE(c)->conv->int_arg_regs[i], fp, disp, out);
    }
    BE(c)->core.emit_lea_asm(c, 5 /* t0 */, fp, first, out);
    riscv_emit_store_asm(c, 5 /* t0 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -base_offset), out);
}

/* FP CVTSF: fcvt.d.w / fcvt.d.l fd, rs (int -> double) */
static void riscv_emit_fp_cvtsf_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *dst_name = (fp_dst >= 0 && fp_dst < 32) ? BE(c)->regs->fp_regs[fp_dst] : "fa0";
    const char *src_name = BE(c)->core.get_hw_reg_name(int_src);
    fprintf(out, "\t%s\t%s, %s\n", c->tgt.isa == ISA_RISCV32 ? "fcvt.d.w" : "fcvt.d.l", dst_name, src_name);
}

/* FP CVTSI: fcvt.l.d (RV64) / fcvt.w.d (RV32) rd, fs, rtz; IR contract is a 64-bit int */
static void riscv_emit_fp_cvtsi_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(int_dst);
    const char *src_name = (fp_src >= 0 && fp_src < 32) ? BE(c)->regs->fp_regs[fp_src] : "fa0";
    fprintf(out, "\t%s\t%s, %s, rtz\n", c->tgt.isa == ISA_RISCV32 ? "fcvt.w.d" : "fcvt.l.d", dst_name, src_name);
}

/* VLA_ALLOC: sub dst, sp, size */
static void riscv_emit_vla_alloc_asm(ZeroCCCompiler *c, int dst, int size, FILE *out) {
    riscv_emit_vla_anchor_asm(c, out);
    fprintf(out, "\tsub\tsp, sp, %s\n", BE(c)->core.get_hw_reg_name(size));
    fprintf(out, "\tmv\t%s, sp\n", BE(c)->core.get_hw_reg_name(dst));
}

static void riscv_emit_load_sized_asm(ZeroCCCompiler *c, int phys_dst, int phys_addr, int size_bytes, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        fprintf(out, "\tlbu\t%s, 0(%s)\n", dst_name, addr_name);
    } else if (size_bytes == 2) {
        fprintf(out, "\tlhu\t%s, 0(%s)\n", dst_name, addr_name);
    } else if (size_bytes == 4) {
        fprintf(out, "\tlw\t%s, 0(%s)\n", dst_name, addr_name);
    } else {
        fprintf(out, "\tld\t%s, 0(%s)\n", dst_name, addr_name);
    }
}

static void riscv_emit_store_sized_asm(ZeroCCCompiler *c, int phys_val, int phys_addr, int size_bytes, FILE *out) {
    const char *val_name = BE(c)->core.get_hw_reg_name(phys_val);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        fprintf(out, "\tsb\t%s, 0(%s)\n", val_name, addr_name);
    } else if (size_bytes == 2) {
        fprintf(out, "\tsh\t%s, 0(%s)\n", val_name, addr_name);
    } else if (size_bytes == 4) {
        fprintf(out, "\tsw\t%s, 0(%s)\n", val_name, addr_name);
    } else if (c->tgt.isa == ISA_RISCV32) {
        fprintf(out, "\tsw\t%s, 0(%s)\n", val_name, addr_name);
    } else {
        fprintf(out, "\tsd\t%s, 0(%s)\n", val_name, addr_name);
    }
}

static void riscv_emit_test_zero_asm(ZeroCCCompiler *c, int phys_reg, FILE *out) {
    (void)c; (void)phys_reg; (void)out;
}

static void riscv_emit_cmp_regs_asm(ZeroCCCompiler *c, int phys_reg1, int phys_reg2, FILE *out) {
    (void)c; (void)phys_reg1; (void)phys_reg2; (void)out;
}

/* Initialize RISC-V assembly emission functions in backend */
void riscv64_init_asm_emission(ZeroCCISABackend *be) {
    be->core.emit_inline_asm_asm = riscv_emit_inline_asm_asm;
    be->core.emit_prologue_asm = riscv_emit_prologue_asm;
    be->core.emit_epilogue_asm = riscv_emit_epilogue_asm;
    be->core.emit_stack_guard_init_asm = riscv_emit_stack_guard_init_asm;
    be->core.emit_stack_guard_check_asm = riscv_emit_stack_guard_check_asm;
    be->core.get_hw_reg_name = riscv_get_hw_reg_name;
    be->core.get_vec_reg_name = riscv_get_vec_reg_name;
    be->core.emit_load_sized_asm = riscv_emit_load_sized_asm;
    be->core.emit_store_sized_asm = riscv_emit_store_sized_asm;
    be->core.emit_test_zero_asm = riscv_emit_test_zero_asm;
    be->core.emit_cmp_regs_asm = riscv_emit_cmp_regs_asm;

    be->core.emit_mov_imm_asm = riscv_emit_mov_imm_asm;
    be->core.emit_mov_reg_asm = riscv_emit_mov_reg_asm;
    be->core.emit_load_asm = riscv_emit_load_asm;
    be->core.emit_store_asm = riscv_emit_store_asm;
    be->core.emit_add_asm = riscv_emit_add_asm;
    be->core.emit_alu_imm_asm = riscv_emit_alu_imm_asm;
    be->core.emit_sub_asm = riscv_emit_sub_asm;
    be->core.emit_mul_asm = riscv_emit_mul_asm;
    be->core.emit_div_asm = riscv_emit_div_asm;
    be->core.emit_mod_asm = riscv_emit_mod_asm;
    be->core.emit_and_asm = riscv_emit_and_asm;
    be->core.emit_or_asm = riscv_emit_or_asm;
    be->core.emit_xor_asm = riscv_emit_xor_asm;
    be->core.emit_ovf_trap_asm = riscv64_emit_ovf_trap_asm;
    be->core.emit_asan_check_asm = riscv64_emit_asan_check_asm;
    be->core.emit_shl_asm = riscv_emit_shl_asm;
    be->core.emit_shr_asm = riscv_emit_shr_asm;
    be->core.emit_sar_asm = riscv_emit_sar_asm;
    be->core.emit_extend_asm = riscv_emit_extend_asm;
    be->core.emit_cmp_asm = riscv_emit_cmp_asm;
    be->core.emit_cond_set_asm = riscv_emit_cond_set_asm;
    be->core.emit_neg_asm = riscv_emit_neg_asm;
    be->core.emit_add_imm_asm = riscv_emit_add_imm_asm;
    be->core.emit_sub_imm_asm = riscv_emit_sub_imm_asm;
    be->core.emit_inc_asm = riscv_emit_inc_asm;
    be->core.emit_dec_asm = riscv_emit_dec_asm;
    be->core.emit_not_asm = riscv_emit_not_asm;
    be->int128->emit_add128_asm = riscv_emit_add128_asm;
    be->int128->emit_sub128_asm = riscv_emit_sub128_asm;
    be->int128->emit_mul128_asm = riscv_emit_mul128_asm;
    be->int128->emit_mul128_spilled_asm = riscv_emit_mul128_spilled_asm;
    be->int128->emit_and128_asm = riscv_emit_and128_asm;
    be->int128->emit_or128_asm = riscv_emit_or128_asm;
    be->int128->emit_xor128_asm = riscv_emit_xor128_asm;
    be->int128->emit_not128_asm = riscv_emit_not128_asm;
    be->int128->emit_neg128_asm = riscv_emit_neg128_asm;
    be->simd128->emit_mov128_asm = riscv_emit_mov128_asm;
    be->simd128->emit_mov128_imm_asm = riscv_emit_mov128_imm_asm;
    be->int128->emit_load128_asm = riscv_emit_load128_asm;
    be->int128->emit_store128_asm = riscv_emit_store128_asm;
    be->simd128->emit_zext64_128_asm = riscv_emit_zext64_128_asm;
    be->simd128->emit_sext64_128_asm = riscv_emit_sext64_128_asm;
    be->int128->emit_trunc128_64_asm = riscv_emit_trunc128_64_asm;
    /* Sprint 170 (rv32 i64): 64-bit pair asm emitters. Installed on both
     * RISC-V tables (harmless on rv64 - the lowering never emits *64 ops
     * there and cmp_is_64 is never set). */
    be->int128->emit_add64_asm = riscv_emit_add64_asm;
    be->int128->emit_sub64_asm = riscv_emit_sub64_asm;
    be->int128->emit_mul64_asm = riscv_emit_mul64_asm;
    be->int128->emit_and64_asm = riscv_emit_and64_asm;
    be->int128->emit_or64_asm = riscv_emit_or64_asm;
    be->int128->emit_xor64_asm = riscv_emit_xor64_asm;
    be->int128->emit_not64_asm = riscv_emit_not64_asm;
    be->int128->emit_neg64_asm = riscv_emit_neg64_asm;
    be->int128->emit_shl64_asm = riscv_emit_shl64_asm;
    be->int128->emit_shr64_asm = riscv_emit_shr64_asm;
    be->int128->emit_sar64_asm = riscv_emit_sar64_asm;
    be->int128->emit_cmp64_asm = riscv_emit_cmp64_asm;
    be->int128->emit_mov64_asm = riscv_emit_mov64_asm;
    be->int128->emit_load64_asm = riscv_emit_load64_asm;
    be->int128->emit_store64_asm = riscv_emit_store64_asm;
    be->int128->emit_zext32_64_asm = riscv_emit_zext32_64_asm;
    be->int128->emit_sext32_64_asm = riscv_emit_sext32_64_asm;
    be->int128->emit_trunc64_32_asm = riscv_emit_trunc64_32_asm;
    be->int128->emit_mov64_imm_asm = riscv_emit_mov64_imm_asm;
    /* Sprint 173 (rv32 i64 Phase 3): 64-bit div/rem via libgcc __*di3 -
     * rv32 only (rv64 divides natively and never emits the *64 div ops). */
    if (be->isa == ISA_RISCV32) {
        be->int128->emit_div64_asm = riscv32_emit_div64_asm;
        be->int128->emit_mod64_asm = riscv32_emit_mod64_asm;
        be->int128->emit_udiv64_asm = riscv32_emit_udiv64_asm;
        be->int128->emit_umod64_asm = riscv32_emit_umod64_asm;
        be->int128->emit_ovf_trap64_asm = riscv32_emit_ovf_trap64_asm;
    }
    be->core.emit_lea_asm = riscv_emit_lea_asm;
    be->core.emit_deref_asm = riscv_emit_deref_asm;
    be->core.emit_call_asm = riscv_emit_call_asm;
    be->core.emit_ret_asm = riscv_emit_ret_asm;
    be->core.emit_syscall_asm = riscv_emit_syscall_asm;
    be->core.emit_clone_asm = riscv_emit_clone_asm;
    be->core.emit_label_asm = riscv_emit_label_asm;
    be->core.emit_jmp_asm = riscv_emit_jmp_asm;
    be->core.emit_jeq_asm = riscv_emit_jeq_asm;
    be->core.emit_jne_asm = riscv_emit_jne_asm;
    be->core.emit_jlt_asm = riscv_emit_jlt_asm;
    be->core.emit_jle_asm = riscv_emit_jle_asm;
    be->core.emit_jgt_asm = riscv_emit_jgt_asm;
    be->core.emit_jge_asm = riscv_emit_jge_asm;
    be->core.emit_load_fp_asm = riscv_emit_load_fp_asm;
    be->core.emit_store_fp_asm = riscv_emit_store_fp_asm;
    be->core.emit_fp_add_asm = riscv_emit_fp_add_asm;
    be->core.emit_fp_sub_asm = riscv_emit_fp_sub_asm;
    be->core.emit_fp_mul_asm = riscv_emit_fp_mul_asm;
    be->core.emit_fp_div_asm = riscv_emit_fp_div_asm;
    be->core.emit_fp_cmp_asm = riscv_emit_fp_cmp_asm;
    be->core.emit_fp_mov_asm = riscv_emit_fp_mov_asm;
    be->core.emit_fp_cvtsf_asm = riscv_emit_fp_cvtsf_asm;
    be->core.emit_fp_cvtsi_asm = riscv_emit_fp_cvtsi_asm;
    be->core.emit_vla_alloc_asm = riscv_emit_vla_alloc_asm;
    be->core.emit_param_save_int_asm = riscv_emit_param_save_int_asm;
    be->core.emit_param_save_fp_asm = riscv_emit_param_save_fp_asm;
    be->core.emit_variadic_spill_asm = riscv_emit_variadic_spill_asm;

    /* Vector instruction emission (RVV) */
    be->simd128->emit_vload_asm = riscv_emit_vload_asm;
    be->simd128->emit_vstore_asm = riscv_emit_vstore_asm;
    be->simd128->emit_vaddss_asm = riscv_emit_vaddss_asm;
    be->simd128->emit_vsubss_asm = riscv_emit_vsubss_asm;
    be->simd128->emit_vmulss_asm = riscv_emit_vmulss_asm;
    be->simd128->emit_vdivss_asm = riscv_emit_vdivss_asm;
    be->simd128->emit_vaddps_asm = riscv_emit_vaddps_asm;
    be->simd128->emit_vsubps_asm = riscv_emit_vsubps_asm;
    be->simd128->emit_vmulps_asm = riscv_emit_vmulps_asm;
    be->simd128->emit_vdivps_asm = riscv_emit_vdivps_asm;
    be->simd128->emit_vaddsd_asm = riscv_emit_vaddsd_asm;
    be->simd128->emit_vsubsd_asm = riscv_emit_vsubsd_asm;
    be->simd128->emit_vmulsd_asm = riscv_emit_vmulsd_asm;
    be->simd128->emit_vdivsd_asm = riscv_emit_vdivsd_asm;
    be->simd128->emit_vaddpd_asm = riscv_emit_vaddpd_asm;
    be->simd128->emit_vsubpd_asm = riscv_emit_vsubpd_asm;
    be->simd128->emit_vmulpd_asm = riscv_emit_vmulpd_asm;
    be->simd128->emit_vdivpd_asm = riscv_emit_vdivpd_asm;
    be->simd128->emit_vpaddb_asm = riscv_emit_vpaddb_asm;
    be->simd128->emit_vpsubb_asm = riscv_emit_vpsubb_asm;
    be->simd128->emit_vpaddw_asm = riscv_emit_vpaddw_asm;
    be->simd128->emit_vpsubw_asm = riscv_emit_vpsubw_asm;
    be->simd128->emit_vpmullw_asm = riscv_emit_vpmullw_asm;
    be->simd128->emit_vpaddd_asm = riscv_emit_vpaddd_asm;
    be->simd128->emit_vpsubd_asm = riscv_emit_vpsubd_asm;
    be->simd128->emit_vpmulld_asm = riscv_emit_vpmulld_asm;
    be->simd128->emit_vmovss_asm = riscv_emit_vmovss_asm;
    be->simd128->emit_vmovsd_asm = riscv_emit_vmovsd_asm;
    be->simd128->emit_vmovaps_asm = riscv_emit_vmovaps_asm;
    be->simd128->emit_vmovapd_asm = riscv_emit_vmovapd_asm;
    be->simd128->emit_vandps_asm = riscv_emit_vandps_asm;
    be->simd128->emit_vorps_asm = riscv_emit_vorps_asm;
    be->simd128->emit_vxorps_asm = riscv_emit_vxorps_asm;
    be->rvv->emit_vshufps_asm = riscv_emit_vshufps_asm;
    be->rvv->emit_vcvt_si2ss_asm = riscv_emit_vcvt_si2ss_asm;
    be->rvv->emit_vcvt_ss2si_asm = riscv_emit_vcvt_ss2si_asm;
    be->simd128->emit_cvtss2sd_asm = riscv_emit_cvtss2sd_asm;
    be->simd128->emit_cvtsd2ss_asm = riscv_emit_cvtsd2ss_asm;
    be->simd128->emit_vcmpss_asm = riscv_emit_vcmpss_asm;
    be->simd128->emit_vcmpsd_asm = riscv_emit_vcmpsd_asm;

    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    be->rvv->emit_rvv_vsetvli_asm = riscv_emit_rvv_vsetvli_asm;
    be->rvv->emit_rvv_vle_asm = riscv_emit_rvv_vle_asm; be->rvv->emit_rvv_vse_asm = riscv_emit_rvv_vse_asm;
    be->rvv->emit_rvv_vle_widen_asm = riscv_emit_rvv_vle_widen_asm; be->rvv->emit_rvv_vse_narrow_asm = riscv_emit_rvv_vse_narrow_asm;
    be->rvv->emit_rvv_vadd_asm = riscv_emit_rvv_vadd_asm;
    be->rvv->emit_rvv_vsub_asm = riscv_emit_rvv_vsub_asm;
    be->rvv->emit_rvv_vmul_asm = riscv_emit_rvv_vmul_asm; be->rvv->emit_rvv_vdiv_asm = riscv_emit_rvv_vdiv_asm; be->rvv->emit_rvv_vrem_asm = riscv_emit_rvv_vrem_asm;
    be->rvv->emit_rvv_vand_asm = riscv_emit_rvv_vand_asm;
    be->rvv->emit_rvv_vor_asm = riscv_emit_rvv_vor_asm;
    be->rvv->emit_rvv_vxor_asm = riscv_emit_rvv_vxor_asm;
    be->rvv->emit_rvv_vcmp_asm = riscv_emit_rvv_vcmp_asm;
    be->rvv->emit_rvv_vredsum_asm = riscv_emit_rvv_vredsum_asm;
    be->rvv->emit_rvv_vmv_v_x_asm = riscv_emit_rvv_vmv_v_x_asm;
    be->rvv->emit_rvv_vfmv_v_f_asm = riscv_emit_rvv_vfmv_v_f_asm;
    be->rvv->emit_rvv_vmv_x_s_asm = riscv_emit_rvv_vmv_x_s_asm;
    be->rvv->emit_rvv_vfmv_f_s_asm = riscv_emit_rvv_vfmv_f_s_asm;
    be->rvv->emit_rvv_vlse_asm = riscv_emit_rvv_vlse_asm;
    be->rvv->emit_rvv_vsse_asm = riscv_emit_rvv_vsse_asm;
    be->rvv->emit_rvv_vluxei_asm = riscv_emit_rvv_vluxei_asm;
    be->rvv->emit_rvv_vsuxei_asm = riscv_emit_rvv_vsuxei_asm;
    be->simd128->emit_v128_hadd_asm = riscv_emit_v128_hadd_asm;
    be->simd128->emit_v128_load_strided_asm = riscv_emit_v128_load_strided_asm;
    be->simd128->emit_v128_store_strided_asm = riscv_emit_v128_store_strided_asm; be->simd128->emit_v128_load_widen_asm = riscv_emit_v128_load_widen_asm; be->simd128->emit_v128_store_narrow_asm = riscv_emit_v128_store_narrow_asm;
    be->simd128->emit_v128_gather_asm = riscv_emit_v128_gather_asm;
    be->simd128->emit_v128_scatter_asm = riscv_emit_v128_scatter_asm;
    be->simd128->emit_v128_cmp_asm = riscv_emit_v128_cmp_asm;
    be->simd128->emit_v128_mulhi_asm = riscv_emit_v128_mulhi_asm; be->simd128->emit_v128_shr_imm_asm = riscv_emit_v128_shr_imm_asm;
    be->simd128->emit_v128_select_asm = riscv_emit_v128_select_asm;
}
