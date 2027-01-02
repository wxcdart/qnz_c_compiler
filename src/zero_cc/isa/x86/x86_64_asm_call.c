/* x86-64 text (GAS) call emitter, split out of x86_64_asm.c */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/call_conv.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"
bool zc_call_wants_vzeroupper(ZeroCCCompiler *c, const IRCallMeta *meta);

/* OS syscall (GAS text form). See x86_emit_syscall in x86_64.c for the
 * SysV register mapping (eax=number, rdi/rsi/rdx/r10/r8/r9=args 1-6) and
 * the parallel-move rationale (an argument temp may share a register with
 * another argument's syscall slot). Spill reloads use r11, same idiom as
 * x86_emit_call_asm. */
void x86_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const char *sysv_syscall_reg_names[7] = {"rax", "rdi", "rsi", "rdx", "r10", "r8", "r9"};
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 7) ? arg_count : 7;
    int32_t extra_sp = 0;
    /* Pass 1: resolve + push sources needing a move. */
    for (int a = 0; a < n; a++) {
        int temp = arg_temps[a];
        const char *src_name;
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            fprintf(out, "\tmovq\t%d(%%%s),%%r11\n",
                    (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                    BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
            src_name = "r11";
        } else {
            src_name = BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp));
        }
        if (strcmp(src_name, sysv_syscall_reg_names[a]) != 0) {
            fprintf(out, "\tpushq\t%%%s\n", src_name);
            extra_sp += 8;
        }
    }
    /* Pass 2: pop into the syscall registers (reverse order - LIFO). */
    for (int a = n - 1; a >= 0; a--) {
        int temp = arg_temps[a];
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        const char *src_name;
        if (sp >= 0) {
            src_name = "r11";
        } else {
            src_name = BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp));
        }
        if (strcmp(src_name, sysv_syscall_reg_names[a]) != 0) {
            fprintf(out, "\tpopq\t%%%s\n", sysv_syscall_reg_names[a]);
        }
    }
    fprintf(out, "\tsyscall\n");
}

/* CALL - Full x86-64 ABI compliance */
void x86_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out) {
    if (zc_call_wants_vzeroupper(c, (const IRCallMeta *)c->asm_st.cur_call_meta))
        fprintf(out, "\tvzeroupper\n");
    /* x86-64 System V ABI argument registers */
    static const char *int_arg_regs[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    static const char *fp_arg_regs[] = {"xmm0", "xmm1", "xmm2", "xmm3",
                                         "xmm4", "xmm5", "xmm6", "xmm7"};
    static const char *win64_int_regs[] = {"rcx", "rdx", "r8", "r9"};
    bool is_ms_call = c->lowering.current_call_is_ms_abi;

    int int_arg_idx = 0;
    int fp_arg_idx = 0;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;

    /* Check if this is an indirect call (func_name == NULL) */
    const char *indirect_reg_name = NULL;
    for (int i = 0; i < arg_count; i++) {
        if (is_fp && is_fp[i] == 2) {
            int temp = arg_temps[i];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                fprintf(out, "\tmovq\t%d(%%%s),%%r11\n", (int)zero_cc_frame_disp(c, -off),
                        BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                indirect_reg_name = "r11";
            } else {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
                indirect_reg_name = BE(c)->core.get_hw_reg_name(phys_reg);
                /* Save to r11 so argument register moves don't clobber the callee pointer */
                fprintf(out, "\tmovq\t%%%s,%%r11\n", indirect_reg_name);
            }
        }
    }

    int ms_fp_slots[4];
    int ms_fp_temps[4];
    int ms_fp_count = 0;

    /* Handle FP args first (register phase only: the first 8 FP args in
     * stream order; FP args beyond that are stack args, pushed below).
     * Collect register-to-register moves and resolve cycles via xmm15 before
     * loading spilled slots so sequential moves never clobber a source reg
     * (e.g. double _Complex real/imag in xmm1/xmm0 -> xmm0/xmm1). */
    int fp_dst_idx[8];
    int fp_src_reg[8];
    int fp_spill_sp[8];
    int fp_move_cnt = 0;
    for (int i = 0; i < arg_count; i++) {
        int temp = arg_temps[i];
        int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        int arg_is_fp = is_fp ? is_fp[i] : 0;
        int arg_pos = stack_pos ? stack_pos[i] : 255;
        if (is_ms_call) {
            if (arg_is_fp == 1 && arg_pos >= 240 && arg_pos < 244 && ms_fp_count < 4) {
                ms_fp_temps[ms_fp_count] = temp;
                ms_fp_slots[ms_fp_count] = arg_pos - 240;
                ms_fp_count++;
            }
        } else {
            if (arg_is_fp == 1 && arg_pos >= 255 && fp_arg_idx < zc_call_conv(c, false)->fp_arg_reg_count && fp_move_cnt < 8) {
                fp_dst_idx[fp_move_cnt] = fp_arg_idx;
                fp_spill_sp[fp_move_cnt] = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
                fp_src_reg[fp_move_cnt] = phys_reg;
                fp_move_cnt++;
                fp_arg_idx++;
            }
        }
    }

    /* Collect integer argument temps and emit safe parallel move via push/pop */
    int n_int_args = 0;
    int int_arg_temps[IR_CALL_MAX_ARGS];
    int total_int_count = 0;
    int ms_int_slots[4];
    int ms_int_temps[4];
    int ms_int_count = 0;
    (void)int_arg_idx;

    for (int i = 0; i < arg_count; i++) {
        int arg_is_fp = is_fp ? is_fp[i] : 0;
        int arg_pos = stack_pos ? stack_pos[i] : 255;
        if (arg_is_fp == 0) {
            if (is_ms_call) {
                if (arg_pos >= 240 && arg_pos < 244 && ms_int_count < 4) {
                    ms_int_temps[ms_int_count] = arg_temps[i];
                    ms_int_slots[ms_int_count] = arg_pos - 240;
                    ms_int_count++;
                }
            } else {
                /* Sprint 158: only REGISTER int args (stack_pos 255) go to the
                 * push/pop register phase - System V memory-arg chunks
                 * (pos < 255) are pushed by the stack-arg loop below. */
                if (arg_pos < 255) continue;
                int temp = arg_temps[i];
                int_arg_temps[total_int_count++] = temp;
                if (n_int_args < 6) {
                    n_int_args++;
                }
            }
        }
    }

    /* Stack args (from stack_pos): integer args beyond the GP registers
     * AND FP args beyond the FP registers, in original argument order.
     * Push in descending stack_pos order, 16-byte aligned. FP stack args
     * are pushed via movsd+subq (the value sits in the temp's XMM reg). */
    int n_stack = 0;
    int stack_pos_list[IR_CALL_MAX_ARGS];   /* slot k holds the side-table index of arg k */
    unsigned char stack_pos_set[IR_CALL_MAX_ARGS]; /* slot k was assigned (alignment pads are not) */
    memset(stack_pos_set, 0, sizeof(stack_pos_set));
    int arg_limit = is_ms_call ? 240 : 255;
    for (int i = 0; i < arg_count && i < IR_CALL_MAX_ARGS; i++) {
        int arg_pos = stack_pos ? stack_pos[i] : 255;
        if (arg_pos < arg_limit && arg_pos < IR_CALL_MAX_ARGS) {
            stack_pos_list[arg_pos] = i;
            stack_pos_set[arg_pos] = 1;
            if (arg_pos + 1 > n_stack) n_stack = arg_pos + 1;
        }
    }
    /* Sprint 158 (x86-64): range memory-arg - the lowering recorded the
     * >32-chunk >16B struct value's caller-stack span and source frame
     * buffer in the ir_ctx (this call's sequence index). The span can
     * far exceed the per-slot table, so it is pushed without table
     * entries (frame load + push per chunk). */
    int range_count = 0, range_pos = 0;
    int32_t range_off = 0;
    {
        const IRCallMeta *meta = (const IRCallMeta *)c->asm_st.cur_call_meta;
        if (meta) {
            range_count = meta->range_count;
            range_pos = meta->range_pos;
            range_off = meta->range_off;
        }
    }
    if (range_count > 0 && range_pos + range_count > n_stack)
        n_stack = range_pos + range_count;
    /* Legacy layout (no stack_pos info): int args beyond 6, in order. */
    int legacy_n_stack = 0;
    if (!stack_pos && total_int_count > 6) {
        legacy_n_stack = total_int_count - 6;
    }
    /* Pad the outgoing area to the frame's alignment (see the MC path). */
    int out_align = (c->lowering.frame_align > 16) ? (int)c->lowering.frame_align : 16;
    int stack_pad = ((n_stack * 8 + out_align - 1) & ~(out_align - 1)) - n_stack * 8;
    int32_t extra_sp = 0;
    if (stack_pos) {
        if (stack_pad) {
            fprintf(out, "\tsubq\t$%d, %%rsp\n", stack_pad);
            extra_sp += stack_pad;
        }
        for (int pos = n_stack - 1; pos >= 0; pos--) {
            if (range_count > 0 && pos >= range_pos &&
                pos < range_pos + range_count) {
                /* Sprint 158: chunk (pos - range_pos) of the block-copied
                 * range buffer lives at frame -(range_off + 8*ch). */
                int ch = pos - range_pos;
                /* Buffer chunk ch sits at frame -range_off + 8*ch (the
                 * frame grows down from -range_off). */
                fprintf(out, "\tmovq\t%d(%%%s),%%r11\n",
                        (int)zero_cc_frame_disp_at(c, -range_off + 8 * ch, extra_sp),
                        BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                fprintf(out, "\tpushq\t%%r11\n");
                extra_sp += 8;
                continue;
            }
            if (pos >= IR_CALL_MAX_ARGS) continue; /* range-only span slot */
            if (!stack_pos_set[pos]) {
                /* Alignment padding slot (a wide stack argument keeps its
                 * type alignment): claim the 8 bytes, no value. Mirrors the
                 * MC path's unassigned-slot adjust. */
                fprintf(out, "\tsubq\t$8, %%rsp\n");
                extra_sp += 8;
                continue;
            }
            int i = stack_pos_list[pos];
            int arg_is_fp = is_fp ? is_fp[i] : 0;
            if (arg_is_fp == 1) {
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    fprintf(out, "\tmovsd\t%d(%%%s), %%xmm15\n",
                            (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                            BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                    fprintf(out, "\tmovsd\t%%xmm15, -8(%%rsp)\n");
                } else {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                    const char *reg_name = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                               ? BE(c)->regs->fp_regs[phys_reg]
                                               : BE(c)->core.get_vec_reg_name(phys_reg);
                    fprintf(out, "\tmovsd\t%%%s, -8(%%rsp)\n", reg_name);
                }
                fprintf(out, "\tsubq\t$8, %%rsp\n");
            } else {
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[i]);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    fprintf(out, "\tmovq\t%d(%%%s),%%r10\n",
                            (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                            BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                    fprintf(out, "\tpushq\t%%r10\n");
                } else {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[i]);
                    fprintf(out, "\tpushq\t%%%s\n", BE(c)->core.get_hw_reg_name(phys_reg));
                }
            }
            extra_sp += 8;
        }
    } else {
        /* Legacy: push int args 6..total in reverse (old behaviour) */
        n_stack = legacy_n_stack;
        stack_pad = ((n_stack * 8 + out_align - 1) & ~(out_align - 1)) - n_stack * 8;
        if (n_stack > 0) {
            if (stack_pad) {
                fprintf(out, "\tsubq\t$%d, %%rsp\n", stack_pad);
                extra_sp += stack_pad;
            }
            for (int a = total_int_count - 1; a >= 6; a--) {
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_arg_temps[a]);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    fprintf(out, "\tmovq\t%d(%%%s),%%r10\n",
                            (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                            BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                    fprintf(out, "\tpushq\t%%r10\n");
                } else {
                    int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, int_arg_temps[a]);
                    fprintf(out, "\tpushq\t%%%s\n", BE(c)->core.get_hw_reg_name(phys_reg));
                }
                extra_sp += 8;
            }
        }
    }

    const IRCallMeta *fp_meta = (const IRCallMeta *)c->asm_st.cur_call_meta;
    if (!is_ms_call && fp_meta && fp_meta->fp_count > 0) {
        bool skip_stack = (arg_count > 0);
        int next_reg = 0, ai = 0;
        for (int f = 0; f < fp_meta->fp_count; f++) {
            int32_t off = fp_meta->fp_offsets[f];
            int vkind = fp_meta->fp_kinds[f];
            int reg_index = f;
            if (skip_stack) {
                while (ai < arg_count && (!is_fp || is_fp[ai] != 1)) ai++;
                if (ai < arg_count && stack_pos && stack_pos[ai++] < 255) continue;
                reg_index = next_reg++;
                if (reg_index >= 8) break;
            }
            int fp_arg_reg = zc_call_fp_reg(c, false, reg_index);
            if (fp_arg_reg < 0) fp_arg_reg = reg_index;
            int32_t disp = zero_cc_frame_disp_at(c, -off, extra_sp);
            int fbase = zero_cc_frame_base_reg(c);
            if (vkind == ZC_FPSLOT_V512 && BE(c)->avx512 && BE(c)->avx512->emit_v512_load_asm) {
                BE(c)->avx512->emit_v512_load_asm(c, fp_arg_reg, fbase, disp, out);
            } else if (vkind == ZC_FPSLOT_V256 && BE(c)->simd256 && BE(c)->simd256->emit_v256_load_asm) {
                BE(c)->simd256->emit_v256_load_asm(c, fp_arg_reg, fbase, disp, out);
            } else if (vkind == ZC_FPSLOT_V128 && BE(c)->simd128 && BE(c)->simd128->emit_vload_asm) {
                BE(c)->simd128->emit_vload_asm(c, fp_arg_reg, fbase, disp, out);
            } else if (BE(c)->core.emit_load_fp_asm) {
                BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, fbase, disp, out);
            }
        }
    } else if (!is_ms_call && fp_move_cnt > 0) {
        /* Fallback when OP_CALL_FPSLOT metadata is absent: parallel XMM moves + spill loads. */
        /* 1. Parallel register-to-register FP moves (cycle-safe via xmm15). */
        int pending[8];
        int p_src[8];
        int p_dst[8];
        for (int k = 0; k < fp_move_cnt; k++) {
            int dreg = zc_call_fp_reg(c, false, fp_dst_idx[k]);
            p_dst[k] = dreg;
            p_src[k] = fp_src_reg[k];
            pending[k] = (fp_spill_sp[k] < 0 && p_src[k] >= 0 && dreg >= 0 && p_src[k] != dreg) ? 1 : 0;
        }
        for (;;) {
            int rem = 0;
            int ready = -1;
            for (int k = 0; k < fp_move_cnt; k++) {
                if (!pending[k]) continue;
                rem++;
                bool clobbers = false;
                for (int j = 0; j < fp_move_cnt; j++) {
                    if (pending[j] && j != k && p_src[j] == p_dst[k]) {
                        clobbers = true;
                        break;
                    }
                }
                if (!clobbers) { ready = k; break; }
            }
            if (rem == 0) break;
            if (ready >= 0) {
                const char *sname = (p_src[ready] < BE(c)->regs->num_fp_regs)
                                        ? BE(c)->regs->fp_regs[p_src[ready]]
                                        : BE(c)->core.get_vec_reg_name(p_src[ready]);
                fprintf(out, "\tmovsd\t%%%s, %%%s\n", sname, fp_arg_regs[fp_dst_idx[ready]]);
                pending[ready] = 0;
            } else {
                /* Break cycle using xmm15 */
                int cyc = -1;
                for (int k = 0; k < fp_move_cnt; k++) {
                    if (pending[k]) { cyc = k; break; }
                }
                int saved = p_dst[cyc];
                fprintf(out, "\tmovsd\t%%%s, %%xmm15\n", fp_arg_regs[fp_dst_idx[cyc]]);
                const char *sname = (p_src[cyc] < BE(c)->regs->num_fp_regs)
                                        ? BE(c)->regs->fp_regs[p_src[cyc]]
                                        : BE(c)->core.get_vec_reg_name(p_src[cyc]);
                fprintf(out, "\tmovsd\t%%%s, %%%s\n", sname, fp_arg_regs[fp_dst_idx[cyc]]);
                pending[cyc] = 0;
                for (int j = 0; j < fp_move_cnt; j++) {
                    if (pending[j] && p_src[j] == saved) p_src[j] = 15;
                }
            }
        }
        /* 2. Spilled FP loads (cannot clobber any remaining reg-to-reg source). */
        for (int k = 0; k < fp_move_cnt; k++) {
            if (fp_spill_sp[k] >= 0) {
                int fp_arg_reg = zc_call_fp_reg(c, false, fp_dst_idx[k]);
                int32_t off = spill_base_offset + (fp_spill_sp[k] + 1) * 8;
                if (BE(c)->core.emit_load_fp_asm && fp_arg_reg >= 0) {
                    BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp), out);
                }
            }
        }
        /* 3. Vector args (SysV: whole __m128 in one XMM register): the
         * lowering recorded the 16-byte frame slot in OP_CALL_FPSLOT;
         * the 8-byte scalar move above only set the low half. */
        {
            const IRCallMeta *meta = (const IRCallMeta *)c->asm_st.cur_call_meta;
            if (meta && BE(c)->simd128->emit_vload_asm) {
                int vcnt = meta->fp_count;
                for (int f = 0; f < vcnt && f < 8; f++) {
                    int32_t off = meta->fp_offsets[f];
                    int vkind = meta->fp_kinds[f];
                    if (vkind != ZC_FPSLOT_V128 && vkind != ZC_FPSLOT_V256 && vkind != ZC_FPSLOT_V512) continue;
                    int vreg = zc_call_fp_reg(c, false, f);
                    if (vreg < 0) vreg = f;
                    if (vkind == ZC_FPSLOT_V512) {
                        if (BE(c)->avx512->emit_v512_load_asm)
                            BE(c)->avx512->emit_v512_load_asm(c, vreg, zero_cc_frame_base_reg(c),
                                                      zero_cc_frame_disp_at(c, -off, extra_sp), out);
                        continue;
                    }
                    if (vkind == ZC_FPSLOT_V256) {
                        if (BE(c)->simd256->emit_v256_load_asm)
                            BE(c)->simd256->emit_v256_load_asm(c, vreg, zero_cc_frame_base_reg(c),
                                                      zero_cc_frame_disp_at(c, -off, extra_sp), out);
                        continue;
                    }
                    BE(c)->simd128->emit_vload_asm(c, vreg, zero_cc_frame_base_reg(c),
                                          zero_cc_frame_disp_at(c, -off, extra_sp), out);
                }
            }
        }
    }

    if (is_ms_call) {
        for (int i = 0; i < ms_int_count; i++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, ms_int_temps[i]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                fprintf(out, "\tmovq\t%d(%%%s),%%r10\n",
                        (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                        BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                fprintf(out, "\tpushq\t%%r10\n");
            } else {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, ms_int_temps[i]);
                fprintf(out, "\tpushq\t%%%s\n", BE(c)->core.get_hw_reg_name(phys_reg));
            }
            extra_sp += 8;
        }
        for (int i = ms_int_count - 1; i >= 0; i--) {
            fprintf(out, "\tpopq\t%%%s\n", win64_int_regs[ms_int_slots[i]]);
            extra_sp -= 8;
        }
    } else {
        /* Push all src integer registers to stack (reloading spilled temps via %r10) */
        for (int i = 0; i < n_int_args; i++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, int_arg_temps[i]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                fprintf(out, "\tmovq\t%d(%%%s),%%r10\n",
                        (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                        BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                fprintf(out, "\tpushq\t%%r10\n");
            } else {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, int_arg_temps[i]);
                fprintf(out, "\tpushq\t%%%s\n", BE(c)->core.get_hw_reg_name(phys_reg));
            }
            extra_sp += 8;
        }
        /* Pop in reverse into destination ABI registers */
        for (int i = n_int_args - 1; i >= 0; i--) {
            fprintf(out, "\tpopq\t%%%s\n", int_arg_regs[i]);
            extra_sp -= 8;
        }
    }

    if (is_ms_call && ms_fp_count > 0) {
        for (int i = 0; i < ms_fp_count; i++) {
            int temp = ms_fp_temps[i];
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                fprintf(out, "\tmovsd\t%d(%%%s), %%xmm15\n",
                        (int)zero_cc_frame_disp_at(c, -off, extra_sp),
                        BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)));
                fprintf(out, "\tsubq\t$8, %%rsp\n");
                fprintf(out, "\tmovsd\t%%xmm15, (%%rsp)\n");
            } else {
                int phys_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
                const char *reg_name = (phys_reg >= 0 && phys_reg < BE(c)->regs->num_fp_regs)
                                           ? BE(c)->regs->fp_regs[phys_reg]
                                           : BE(c)->core.get_vec_reg_name(phys_reg);
                fprintf(out, "\tsubq\t$8, %%rsp\n");
                fprintf(out, "\tmovsd\t%%%s, (%%rsp)\n", reg_name);
            }
            extra_sp += 8;
        }
        for (int i = ms_fp_count - 1; i >= 0; i--) {
            fprintf(out, "\tmovsd\t(%%rsp), %%xmm%d\n", ms_fp_slots[i]);
            fprintf(out, "\taddq\t$8, %%rsp\n");
            extra_sp -= 8;
        }
    }

    if (is_ms_call) {
        fprintf(out, "\tsubq\t$32, %%rsp\n");
    }

    if (indirect_reg_name) {
        /* System V AMD64 ABI: for calls passing FP register arguments,
         * %al must hold the number of SSE registers used so that glibc's
         * variadic callees (printf et al.) save the XMM arg registers into
         * their frame for va_arg. Mirrors x86_emit_variadic_al_setup on the
         * MC (AOT) path; without it the -S output loses FP args to
         * variadic callees (pre-existing: even `printf("%f", sin(1.0))`
         * printed 0.000000). */
        if (!is_ms_call && fp_arg_idx > 0) {
            fprintf(out, "\tmovb\t$%d, %%al\n", fp_arg_idx);
        }
        fprintf(out, "\tcall\t*%%r11\n");
    } else {
        bool need_variadic_al = !is_ms_call;
        if (func_name) {
            const ZeroCCFunction *callee_fn = zero_cc_find_function_by_symbol(c, func_name);
            if (callee_fn && callee_fn->has_prototype && !callee_fn->is_variadic) {
                need_variadic_al = false;
            }
        }
        if (need_variadic_al && fp_arg_idx > 0) {
            fprintf(out, "\tmovb\t$%d, %%al\n", fp_arg_idx);
        }
        if (c->lowering.current_call_is_sibling) {
            if (!c->lowering.is_frameless) {
                const int *callee_saved = BE(c)->conv->callee_saved_gpr;
                int count = BE(c)->conv->callee_saved_gpr_count;
                uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
                const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
                for (int cs = 0; cs < count; cs++) {
                    int reg = callee_saved[cs];
                    if (!((mask >> reg) & 1u)) continue;
                    const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
                    int offset = BE(c)->conv->callee_save_slot_offsets[cs];
                    fprintf(out, "\tmovq\t%d(%%%s), %%%s\n", (int)zero_cc_frame_disp(c, -offset), base_name, reg_name);
                }
                if (c->lowering.omit_frame_pointer) {
                    if (c->lowering.frame_align > 16) {
                        fprintf(out, "\tleave\n");
                    } else {
                        size_t X = (size_t)c->lowering.frame_delta + 8;
                        if (X > 0) {
                            fprintf(out, "\taddq\t$%zu, %%rsp\n", X);
                        }
                    }
                } else {
                    fprintf(out, "\tleave\n");
                }
            }
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS && func_name && func_name[0]) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = 0;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
                r->is_call = true;
                r->is_tls = false;
            }
            fprintf(out, "\tjmp\t%s%s\n", c->tgt.is_darwin ? "_" : "", func_name);
            return;
        }
        fprintf(out, "\tcall\t%s%s\n", c->tgt.is_darwin ? "_" : "", func_name);
    }

    /* Clean up stack arguments after call */
    if (is_ms_call) {
        int total_cleanup = 32 + (n_stack > 0 ? (n_stack * 8 + stack_pad) : 0);
        fprintf(out, "\taddq\t$%d, %%rsp\n", total_cleanup);
    } else if (n_stack > 0) {
        int total_cleanup = n_stack * 8 + stack_pad;
        fprintf(out, "\taddq\t$%d, %%rsp\n", total_cleanup);
    }
}
