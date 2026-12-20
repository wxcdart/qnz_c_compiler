/* AArch64 text emitters for call, syscall, clone, ASan check, overflow trap and inline asm, split out of aarch64_asm.c */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/asm_named_slot.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* CALL - Full AArch64 AAPCS64 compliance (including x8 sret and indirect blr calls) */
void aarch64_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out) {
    static const char *int_arg_regs[] = {"x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7"};
    static const char *fp_arg_regs[] = {"d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7"};

    int int_arg_idx = 0;
    int fp_arg_idx = 0;
    int indirect_temp = -1;
    int sret_temp = -1;
    int int_src_regs[8];
    int fp_arg_temps[8];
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
            /* FP args go in d0..d7 per AAPCS64; collected here and moved
             * in parallel below (sequential fmov clobbers sources that
             * already sit in d0..d7). Beyond d7: stack args. */
            (void)reg_name;
            fp_arg_temps[fp_arg_idx++] = temp;
        } else if (arg_is_fp == 0 && (!stack_pos || stack_pos[i] >= 255)) {
            /* Explicit stack slots can precede later GP arguments (HFA
             * overflow). A stack chunk must not also consume an x register. */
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
    for (int pos = 0; pos < IR_CALL_MAX_ARGS; ++pos) stack_pos_list[pos] = -1;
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
                if (i < 0) continue;  /* alignment padding has no source */
                int arg_is_fp = is_fp ? is_fp[i] : 0;
                if (arg_is_fp == 1) {
                    int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                    if (sp >= 0) {
                        /* Spilled FP stack arg: copy the spill slot's bits
                         * via x9 (phys_reg is meaningless for a spill). */
                        int32_t off = spill_base_offset + (sp + 1) * 8;
                        BE(c)->core.emit_load_asm(c, 9 /* x9 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, stack_alloc), out);
                        fprintf(out, "\tstr\tx9, [sp, #%d]\n", pos * 8);
                    } else {
                        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                        fprintf(out, "\tstr\td%d, [sp, #%d]\n",
                                (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs) ? phys_reg : 0, pos * 8);
                    }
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

    /* Parallel move of FP arguments via stack, same idiom as int below. */
    if (fp_arg_idx > 0) {
        int alloc_bytes = ((fp_arg_idx * 8) + 15) & ~15;
        fprintf(out, "\tsub\tsp, sp, #%d\n", alloc_bytes);
        for (int a = 0; a < fp_arg_idx; a++) {
            if (regalloc_get_spill_slot_for_temp(&c->regalloc, fp_arg_temps[a]) < 0) {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, fp_arg_temps[a]);
                const char *rn = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                     ? BE(c)->regs->fp_regs[phys_reg]
                                     : BE(c)->core.get_vec_reg_name(phys_reg);
                fprintf(out, "\tstr\td%s, [sp, #%d]\n", rn + 1, a * 8);
            }
        }
        for (int a = 0; a < fp_arg_idx; a++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, fp_arg_temps[a]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                int fp_arg_reg = backend_get_fp_arg_reg(BE(c), a);
                if (BE(c)->core.emit_load_fp_asm && fp_arg_reg >= 0) {
                    BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c),
                                                 zero_cc_frame_disp_at(c, -off, stack_alloc + alloc_bytes), out);
                }
            } else {
                fprintf(out, "\tldr\t%s, [sp, #%d]\n", fp_arg_regs[a], a * 8);
            }
        }
        fprintf(out, "\tadd\tsp, sp, #%d\n", alloc_bytes);
    }

    /* Vector / 128-bit binary128 args (AAPCS64: whole 16B value in q0..q7). */
    {
        const IRCallMeta *meta = (const IRCallMeta *)c->asm_st.cur_call_meta;
        if (meta) {
            int vcnt = meta->fp_count;
            for (int f = 0; f < vcnt && f < 8; f++) {
                if (meta->fp_kinds[f] != ZC_FPSLOT_V128) continue;
                int vreg = backend_get_fp_arg_reg(BE(c), f);
                if (vreg < 0) vreg = f;
                aarch64_emit_vload_asm(c, vreg, zero_cc_frame_base_reg(c),
                                       zero_cc_frame_disp_at(c, -meta->fp_offsets[f], stack_alloc), out);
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

/* OS syscall (GAS text form). Same ABI and clobber logic as
 * aarch64_emit_syscall in aarch64.c: number in x8, args 1-6 in x0-x5,
 * result in x0 (= VREG_0). The kernel clobbers x0-x17 (x18 preserved), so
 * the clobbered registers that may hold caller values (x1-x8, x11-x15;
 * x8 carries the stub's exit_group number across main) are saved in a
 * 16-byte-aligned stack region before `svc #0` and restored after. The
 * region keeps SP 16-byte aligned as the kernel requires. Spill reloads
 * use x9 (scratch_reg1), the same idiom as aarch64_emit_call_asm. */
void aarch64_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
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
void aarch64_emit_clone_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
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

void aarch64_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out) {
    const char *reg = BE(c)->core.get_hw_reg_name(phys);
    uint32_t check_id = c->asm_st.san_check_seq++;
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
void aarch64_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b,
                                      int width, int op, FILE *out) {
    uint16_t lbl = c->ir.ovf_label++;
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
        if (c->opts.sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #0\n", rn);
        fprintf(out, "\tb.gt\t%s\n", L);
        if (c->opts.sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #1\n", rn);
        fprintf(out, "\tb.ls\t%s\n", L);
        if (c->opts.sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        /* Trap when the count is < 0 or >= the operand bit width (width*8;
         * `width` is in bytes). */
        char L2[32];
        uint16_t lbl2 = c->ir.ovf_label++;
        snprintf(L2, sizeof L2, ".Lovf_%u", (unsigned)lbl2);
        const char *rn = BE(c)->core.get_hw_reg_name(res);
        fprintf(out, "\tcmp\t%s, #0\n", rn);
        fprintf(out, "\tb.ge\t%s\n", L);              /* count >= 0: no trap */
        if (c->opts.sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        fprintf(out, "\tcmp\t%s, #%d\n", rn, width * 8);
        fprintf(out, "\tb.lt\t%s\n", L2);             /* count < width bits: no trap */
        if (c->opts.sanitize_report)
            aarch64asm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L2, out);
        return;
    }
    if (width < 8) {
        BE(c)->core.emit_extend_asm(c, 16, res, 4, 1, out);   /* sxtw x16, wres */
        BE(c)->core.emit_cmp_asm(c, res, 16, out);            /* cmp res, x16 */
        BE(c)->core.emit_jeq_asm(c, L, out);                 /* b.eq L: skip brk if fits */
        if (c->opts.sanitize_report)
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
        if (c->opts.sanitize_report)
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
    if (c->opts.sanitize_report)
        aarch64asm_emit_san_report_block(c, res, width, op, out);
    BE(c)->core.emit_trap_asm(c, out);                    /* brk #0 */
    BE(c)->core.emit_label_asm(c, L, out);                /* L: */
}

void aarch64_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out) {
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
            int op_idx = zc_asm_decode_named_slot(&p, &width_override);
            if (op_idx < 0) {
                if (*p == 'w') { width_override = 32; p++; }
                else if (*p == 'x') { width_override = 64; p++; }
                if (*p >= '0' && *p <= '9') op_idx = *p++ - '0';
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
