/*
 * x86-64 Assembly Emitter
 * ISA-specific assembly emission for GNU Assembler (GAS) syntax
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"

/* Hardware register names for x86-64 (indexed by hardware number) */
static const char *x86_hw_reg_names[] = {
    "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
    "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
};

/* Get register name by hardware number */
static const char *x86_get_hw_reg_name(int phys_reg) {
    if (phys_reg >= 0 && phys_reg < 16) {
        return x86_hw_reg_names[phys_reg];
    }
    return "rax";  /* Default */
}

/* Get vector register name by index */
static const char *x86_get_vec_reg_name(int vec_reg_idx) {
    static const char *const x86_vec_names[] = {
        "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
        "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"
    };
    if (vec_reg_idx < 0 || vec_reg_idx >= 16) {
        return "xmm0";  /* Default to xmm0 for invalid */
    }
    return x86_vec_names[vec_reg_idx];
}

/* Get 256-bit YMM vector register name by index (AVX/AVX2) */
static const char *x86_get_ymm_reg_name(int vec_reg_idx) {
    static const char *const x86_ymm_names[] = {
        "ymm0", "ymm1", "ymm2", "ymm3", "ymm4", "ymm5", "ymm6", "ymm7",
        "ymm8", "ymm9", "ymm10", "ymm11", "ymm12", "ymm13", "ymm14", "ymm15"
    };
    if (vec_reg_idx < 0 || vec_reg_idx >= 16) {
        return "ymm0";
    }
    return x86_ymm_names[vec_reg_idx];
}

/* Get 512-bit ZMM vector register name by index (AVX-512) */
static const char *x86_get_zmm_reg_name(int vec_reg_idx) {
    static const char *const x86_zmm_names[] = {
        "zmm0", "zmm1", "zmm2", "zmm3", "zmm4", "zmm5", "zmm6", "zmm7",
        "zmm8", "zmm9", "zmm10", "zmm11", "zmm12", "zmm13", "zmm14", "zmm15",
        "zmm16", "zmm17", "zmm18", "zmm19", "zmm20", "zmm21", "zmm22", "zmm23",
        "zmm24", "zmm25", "zmm26", "zmm27", "zmm28", "zmm29", "zmm30", "zmm31"
    };
    if (vec_reg_idx < 0 || vec_reg_idx >= 32) {
        return "zmm0";
    }
    return x86_zmm_names[vec_reg_idx];
}

/* Prologue: push rbp, mov rbp, rsp, sub rsp, save callee-saved */
static void x86_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) {
    if (c->lowering.is_frameless) return;
    FILE *out = c->asm_out;

    if (c->lowering.omit_frame_pointer) {
        /* Option 4: no frame pointer. X = frame_delta + 8 (see the MC
         * prologue for the per-case X values); _Alignas(N) realign mode
         * prefixes `push rbp; mov rbp, rsp; and $-N, %rsp` and uses
         * X = frame_delta (the N-rounded frame). */
        if (c->lowering.frame_align > 16) {
            fprintf(out, "\tpushq\t%%rbp\n");
            fprintf(out, "\tmovq\t%%rsp, %%rbp\n");
            fprintf(out, "\tandq\t$-%d, %%rsp\n", (int)c->lowering.frame_align);
        }
        size_t X = (c->lowering.frame_align > 16)
            ? (size_t)c->lowering.frame_delta
            : (size_t)c->lowering.frame_delta + 8;
        (void)stack_size;
        /* Stack probing for frames > 4KB (Linux guard page). RAX is scratch. */
        if (X > 4096) {
            size_t top_page = (X - 1) / 4096;
            for (size_t k = top_page; k >= 1; k--) {
                fprintf(out, "\tmovq\t%%rsp, %%rax\n");
                fprintf(out, "\tsubq\t$%zu, %%rax\n", k * 4096);
                fprintf(out, "\tcmpb\t$0, (%%rax)\n");
            }
        }
        if (X > 0) {
            fprintf(out, "\tsubq\t$%zu, %%rsp\n", X);
        }

        /* Save callee-saved registers from SP (only those allocated) */
        const int *callee_saved = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));

        for (int i = 0; i < count; i++) {
            int reg = callee_saved[i];
            if (!((mask >> reg) & 1u)) continue;
            const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
            int offset = BE(c)->conv->callee_save_slot_offsets[i];
            fprintf(out, "\tmovq\t%%%s, %d(%%%s)\n", reg_name,
                    (int)zero_cc_frame_disp(c, -offset), base_name);
        }

        /* Sprint 99: SP snapshot (pair marshalling) + entry-rbp snapshot
         * (rbp is still the caller's value in OFP mode). */
        if (c->lowering.sp_snap_off > 0) {
            fprintf(out, "\tmovq\t%%rsp, %d(%%%s)\n",
                    (int)zero_cc_frame_disp(c, -c->lowering.sp_snap_off), base_name);
            if (c->lowering.fp_snap_off > 0) {
                fprintf(out, "\tmovq\t%%rbp, %d(%%%s)\n",
                        (int)zero_cc_frame_disp(c, -c->lowering.fp_snap_off), base_name);
            }
        }
        return;
    }

    fprintf(out, "\tpushq\t%%rbp\n");
    fprintf(out, "\tmovq\t%%rsp, %%rbp\n");
    /* Stack probing for frames > 4KB (Linux guard page): touch every page,
     * deepest first, before lowering RSP. RAX is scratch (caller-saved). */
    if (stack_size > 4096) {
        size_t top_page = (stack_size - 1) / 4096;
        for (size_t k = top_page; k >= 1; k--) {
            fprintf(out, "\tmovq\t%%rsp, %%rax\n");
            fprintf(out, "\tsubq\t$%zu, %%rax\n", k * 4096);
            fprintf(out, "\tcmpb\t$0, (%%rax)\n");
        }
    }
    if (stack_size > 0) {
        fprintf(out, "\tsubq\t$%zu, %%rsp\n", stack_size);
    }

    /* Save callee-saved registers (only those allocated by register allocator) */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        fprintf(out, "\tmovq\t%%%s, -%d(%%rbp)\n", reg_name, offset);
    }

    /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling (FP mode:
     * raw rbp-relative offsets). */
    if (c->lowering.sp_snap_off > 0) {
        fprintf(out, "\tmovq\t%%rsp, -%d(%%rbp)\n", (int)c->lowering.sp_snap_off);
    }
}

static void x86_emit_stack_guard_init_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    fprintf(out, "\tmovq\t%%fs:40, %%r11\n");
    fprintf(out, "\tmovq\t%%r11, %d(%%%s)\n", (int)disp, base_name);
    fprintf(out, "\txorq\t%%r11, %%r11\n");
}

static void x86_emit_stack_guard_check_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out) {
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    size_t fn_idx = c->lowering.current_func_idx;
    fprintf(out, "\tmovq\t%d(%%%s), %%r11\n", (int)disp, base_name);
    fprintf(out, "\tsubq\t%%fs:40, %%r11\n");
    fprintf(out, "\tje\t.LSP_ok_%zu\n", fn_idx);
    fprintf(out, "\tcall\t__stack_chk_fail\n");
    fprintf(out, ".LSP_ok_%zu:\n", fn_idx);
}

/* Epilogue: restore callee-saved, leave, ret */
static void x86_emit_epilogue_asm(ZeroCCCompiler *c) {
    FILE *out = c->asm_out;
    /* vzeroupper would clear the upper lanes of a YMM/ZMM return value
     * (SysV: __m256 returns in ymm0, __m512 in zmm0), so skip it then. */
    bool wide_ret = false;
    if (c->function_count > 0 && c->lowering.current_func_idx < c->function_count) {
        const ZeroCCType *rt = &c->functions[c->lowering.current_func_idx].return_type;
        wide_ret = zero_cc_abi_vec256_in_ymm_cur(c, rt) || zero_cc_abi_vec512_in_zmm_cur(c, rt);
    }
    if (c->lowering.fn_dirty_upper && !wide_ret) {
        fprintf(out, "\tvzeroupper\n");
    }
    if (c->lowering.is_frameless) {
        fprintf(out, "\tret\n");
        return;
    }

    /* Restore callee-saved registers (only those allocated by register allocator) */
    const int *callee_saved = BE(c)->conv->callee_saved_gpr;
    int count = BE(c)->conv->callee_saved_gpr_count;
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));

    for (int i = 0; i < count; i++) {
        int reg = callee_saved[i];
        if (!((mask >> reg) & 1u)) continue;
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        int offset = BE(c)->conv->callee_save_slot_offsets[i];
        fprintf(out, "\tmovq\t%d(%%%s), %%%s\n", (int)zero_cc_frame_disp(c, -offset), base_name, reg_name);
    }

    if (c->lowering.omit_frame_pointer) {
        if (c->lowering.frame_align > 16) {
            /* _Alignas realign: leave restores entry state exactly. */
            fprintf(out, "\tleave\n");
        } else {
            size_t X = (size_t)c->lowering.frame_delta + 8;
            if (X > 0) {
                fprintf(out, "\taddq\t$%zu, %%rsp\n", X);
            }
        }
        fprintf(out, "\tret\n");
    } else {
        fprintf(out, "\tleave\n");
        fprintf(out, "\tret\n");
    }
}

/* MOV_IMM: mov $imm, dst */
static void x86_emit_mov_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tmovq\t$%ld,%%%s\n", (long)imm, dst_name);
}

/* MOV_REG: mov src, dst */
static void x86_emit_mov_reg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
}

/* OS syscall (GAS text form). See x86_emit_syscall in x86_64.c for the
 * SysV register mapping (eax=number, rdi/rsi/rdx/r10/r8/r9=args 1-6) and
 * the parallel-move rationale (an argument temp may share a register with
 * another argument's syscall slot). Spill reloads use r11, same idiom as
 * x86_emit_call_asm. */
static void x86_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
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

/* OS clone (SYS_clone = 56). Arguments: flags, child_sp, ptid, tls, ctid */
static void x86_emit_clone_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out) {
    static const char *clone_reg_names[5] = {"rdi", "rsi", "rdx", "r8", "r10"};
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 5) ? arg_count : 5;
    int32_t extra_sp = 0;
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
        if (strcmp(src_name, clone_reg_names[a]) != 0) {
            fprintf(out, "\tpushq\t%%%s\n", src_name);
            extra_sp += 8;
        }
    }
    for (int a = n - 1; a >= 0; a--) {
        int temp = arg_temps[a];
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        const char *src_name;
        if (sp >= 0) {
            src_name = "r11";
        } else {
            src_name = BE(c)->core.get_hw_reg_name(regalloc_get_reg_for_temp(&c->regalloc, temp));
        }
        if (strcmp(src_name, clone_reg_names[a]) != 0) {
            fprintf(out, "\tpopq\t%%%s\n", clone_reg_names[a]);
        }
    }
    fprintf(out, "\tmovq\t$56, %%rax\n");
    fprintf(out, "\tsyscall\n");
    fprintf(out, "\ttestq\t%%rax, %%rax\n");
    fprintf(out, "\tjnz\t1f\n");
    fprintf(out, "\txorl\t%%ebp, %%ebp\n");
    fprintf(out, "\tpopq\t%%rax\n");
    fprintf(out, "\tpopq\t%%rdi\n");
    fprintf(out, "\tcall\t*%%rax\n");
    fprintf(out, "\tmovq\t%%rax, %%rdi\n");
    fprintf(out, "\tmovl\t$60, %%eax\n");
    fprintf(out, "\tsyscall\n");
    fprintf(out, "\thlt\n");
    fprintf(out, "1:\n");
}

/* LOAD: mov offset(base), dst */
static void x86_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", offset, base_name, dst_name);
}

/* STORE: mov src, offset(base) */
static void x86_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", src_name, offset, base_name);
}

/* ADD: Handle src2 == dst or src1 == dst */
static void x86_emit_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst == src2) {
        fprintf(out, "\taddq\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        if (dst != src1) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
        }
        fprintf(out, "\taddq\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* SUB: Handle src2 == dst or src1 == dst */
static void x86_emit_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst == src2) {
        fprintf(out, "\tsubq\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        if (dst != src1) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
        }
        fprintf(out, "\tsubq\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* MUL: two-operand imulq src, dst (avoids clobbering rax/rdx) */
static void x86_emit_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst == src2) {
        fprintf(out, "\timulq\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        if (dst != src1) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
        }
        fprintf(out, "\timulq\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* DIV: x86-64 uses rax:rdx for division */
static void x86_emit_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (src2 == 0 || src2 == 2) {
        fprintf(out, "\tmovq\t%%%s,%%r11\n", src2_name);
        src2_name = "r11";
    }
    if (src1 != 0) {  /* RAX */
        fprintf(out, "\tmovq\t%%%s,%%rax\n", src1_name);
    }
    if (c->lowering.div_is_unsigned) {
        fprintf(out, "\txorl\t%%edx, %%edx\n");
        fprintf(out, "\tdivq\t%%%s\n", src2_name);
    } else {
        fprintf(out, "\tcqo\n");
        fprintf(out, "\tidivq\t%%%s\n", src2_name);
    }
    if (dst != 0) {
        fprintf(out, "\tmovq\t%%rax,%%%s\n", dst_name);
    }
}

/* MOD: x86-64 uses rax:rdx for division, remainder is in rdx */
static void x86_emit_mod_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (src2 == 0 || src2 == 2) {
        fprintf(out, "\tmovq\t%%%s,%%r11\n", src2_name);
        src2_name = "r11";
    }
    if (src1 != 0) {  /* RAX */
        fprintf(out, "\tmovq\t%%%s,%%rax\n", src1_name);
    }
    if (c->lowering.div_is_unsigned) {
        fprintf(out, "\txorl\t%%edx, %%edx\n");
        fprintf(out, "\tdivq\t%%%s\n", src2_name);
    } else {
        fprintf(out, "\tcqo\n");
        fprintf(out, "\tidivq\t%%%s\n", src2_name);
    }
    if (dst != 2) {  /* RDX */
        fprintf(out, "\tmovq\t%%rdx,%%%s\n", dst_name);
    }
}

/* AND */
static void x86_emit_and_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\tandq\t%%%s,%%%s\n", src2_name, dst_name);
}

/* OR */
static void x86_emit_or_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\torq\t%%%s,%%%s\n", src2_name, dst_name);
}

/* XOR */
static void x86_emit_xor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\txorq\t%%%s,%%%s\n", src2_name, dst_name);
}

/* SHL */
static void x86_emit_shl_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);

    /* Handle RCX conflict (shift uses CL) */
    if (dst == 4) {  /* RCX */
        fprintf(out, "\tmovq\t%%%s,%%r10\n", src_name);
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tshlq\t%%cl,%%r10\n");
        fprintf(out, "\tmovq\t%%r10,%%%s\n", dst_name);
    } else {
        if (dst != src) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
        }
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tshlq\t%%cl,%%%s\n", dst_name);
    }
}

/* SHR */
static void x86_emit_shr_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);

    if (dst == 4) {  /* RCX */
        fprintf(out, "\tmovq\t%%%s,%%r10\n", src_name);
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tshrq\t%%cl,%%r10\n");
        fprintf(out, "\tmovq\t%%r10,%%%s\n", dst_name);
    } else {
        if (dst != src) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
        }
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tshrq\t%%cl,%%%s\n", dst_name);
    }
}

/* SAR */
static void x86_emit_sar_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    const char *shift_name = BE(c)->core.get_hw_reg_name(shift);

    if (dst == 4) {  /* RCX */
        fprintf(out, "\tmovq\t%%%s,%%r10\n", src_name);
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tsarq\t%%cl,%%r10\n");
        fprintf(out, "\tmovq\t%%r10,%%%s\n", dst_name);
    } else {
        if (dst != src) {
            fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
        }
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", shift_name);
        fprintf(out, "\tsarq\t%%cl,%%%s\n", dst_name);
    }
}

/* SEXT/ZEXT (in-place width extension, dst == src physical register).
 * Mirrors the binary emitter's encodings (see x86_emit_extend). */
static const char *x86_reg8_name(int r) {
    static const char *names[] = {"al","cl","dl","bl","spl","bpl","sil","dil",
                                  "r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b"};
    return (r >= 0 && r < 16) ? names[r] : "al";
}
static const char *x86_reg16_name(int r) {
    static const char *names[] = {"ax","cx","dx","bx","sp","bp","si","di",
                                  "r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w"};
    return (r >= 0 && r < 16) ? names[r] : "ax";
}
static const char *x86_reg32_name(int r) {
    static const char *names[] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi",
                                  "r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    return (r >= 0 && r < 16) ? names[r] : "eax";
}

/* Width extension. src is the value register, dst the destination;
 * they coincide only for in-place extensions. */
static void x86_emit_extend_asm(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark" per the Instr.width
         * encoding; 8+ = zero-extend flag): at most a move is needed. */
        if (dst != src)
            fprintf(out, "\tmovq\t%%%s,%%%s\n", BE(c)->core.get_hw_reg_name(src), dst_name);
        return;
    }
    if (width == 4) {
        if (sign) fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(src), dst_name);
        else fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(src), x86_reg32_name(dst));
        return;
    }
    if (width == 1) {
        if (sign) {
            fprintf(out, "\tmovsbl\t%%%s,%%%s\n", x86_reg8_name(src), x86_reg32_name(dst));
            fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), dst_name);
        } else {
            /* No 64-bit-destination form of movzbl is accepted by GAS; use a
             * 32-bit destination (which zeroes the upper half). */
            fprintf(out, "\tmovzbl\t%%%s,%%%s\n", x86_reg8_name(src), x86_reg32_name(dst));
            fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst));
        }
        return;
    }
    /* width 2 */
    if (!sign) {
        /* No 64-bit-destination form exists for movzwl; use two 32-bit ops
         * (the 32-bit write clears the upper half). */
        fprintf(out, "\tmovzwl\t%%%s,%%%s\n", x86_reg16_name(src), x86_reg32_name(dst));
        fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst));
        return;
    }
    fprintf(out, "\tmovswl\t%%%s,%%%s\n", x86_reg16_name(src), x86_reg32_name(dst));
    fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), dst_name);
}

/* CMP */
static void x86_emit_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tcmpq\t%%%s,%%%s\n", src2_name, src1_name);
}

/* COND_SET: setcc into the low byte of the destination register itself,
 * then zero-extend. Using a fixed scratch (e.g. %al) corrupts any live
 * value held in the scratch register (e.g. a LICM-hoisted operand in RAX). */
static void x86_emit_cond_set_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *dst8_name = x86_reg8_name(dst);
    const char *cc[] = {"l", "le", "g", "ge", "e", "ne", "b", "be", "a", "ae"};
    if (cond == 10) { /* CC_FP_EQ: sete dst8; jnp 1f; movb $0, dst8; 1: movzbq */
        uint32_t lbl = c->ir_ovf_label++;
        fprintf(out, "\tsete\t%%%s\n", dst8_name);
        fprintf(out, "\tjnp\t.Lfp_eq_%u\n", lbl);
        fprintf(out, "\tmovb\t$0, %%%s\n", dst8_name);
        fprintf(out, ".Lfp_eq_%u:\n", lbl);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 11) { /* CC_FP_NE: setne dst8; jnp 1f; movb $1, dst8; 1: movzbq */
        uint32_t lbl = c->ir_ovf_label++;
        fprintf(out, "\tsetne\t%%%s\n", dst8_name);
        fprintf(out, "\tjnp\t.Lfp_ne_%u\n", lbl);
        fprintf(out, "\tmovb\t$1, %%%s\n", dst8_name);
        fprintf(out, ".Lfp_ne_%u:\n", lbl);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 12) { /* CC_FP_UNORD: setp dst8; movzbq */
        fprintf(out, "\tsetp\t%%%s\n", dst8_name);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 13) { /* CC_FP_ORD: setnp dst8; movzbq */
        fprintf(out, "\tsetnp\t%%%s\n", dst8_name);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond < 0 || cond > 9) return;
    fprintf(out, "\tset%s\t%%%s\n", cc[cond], dst8_name);
    fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
}

/* NEG */
static void x86_emit_neg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
    fprintf(out, "\tnegq\t%%%s\n", dst_name);
}

/* ADD_IMM: addq $imm, dst (Sprint 40: was missing from -S) */
static void x86_emit_add_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddq\t$%ld,%%%s\n", (long)imm, dst_name);
}

/* SUB_IMM: subq $imm, dst */
static void x86_emit_sub_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tsubq\t$%ld,%%%s\n", (long)imm, dst_name);
}

/* INC: incq dst */
static void x86_emit_inc_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tincq\t%%%s\n", dst_name);
}

/* DEC: decq dst */
static void x86_emit_dec_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tdecq\t%%%s\n", dst_name);
}

/* NOT: not dst (in-place bitwise NOT; copy src first when distinct,
 * mirroring the MC emitter) */
static void x86_emit_not_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (dst != src) {
        const char *src_name = BE(c)->core.get_hw_reg_name(src);
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
    }
    fprintf(out, "\tnotq\t%%%s\n", dst_name);
}

/* LEA */
static void x86_emit_lea_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tleaq\t%d(%%%s),%%%s\n", offset, base_name, dst_name);
}

/* DEREF */
static void x86_emit_deref_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t(%%%s),%%%s\n", src_name, dst_name);
}

bool zc_call_wants_vzeroupper(ZeroCCCompiler *c, int cidx);

/* CALL - Full x86-64 ABI compliance */
static void x86_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out) {
    if (c->asm_call_seq > 0 && zc_call_wants_vzeroupper(c, c->asm_call_seq - 1))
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
            if (arg_is_fp == 1 && arg_pos >= 255 && fp_arg_idx < BE(c)->conv->fp_arg_reg_count && fp_move_cnt < 8) {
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
    if (c->asm_call_seq > 0) {
        int cidx = c->asm_call_seq - 1;
        if (cidx < ZC_MAX_TRACKED_CALLS && cidx < c->lowering.ir_ctx.call_count) {
            range_count = c->lowering.ir_ctx.call_range_counts[cidx];
            range_pos = c->lowering.ir_ctx.call_range_pos[cidx];
            range_off = c->lowering.ir_ctx.call_range_offs[cidx];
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

    if (!is_ms_call && fp_move_cnt > 0) {
        /* 1. Parallel register-to-register FP moves (cycle-safe via xmm15). */
        int pending[8];
        int p_src[8];
        int p_dst[8];
        for (int k = 0; k < fp_move_cnt; k++) {
            int dreg = backend_get_fp_arg_reg(BE(c), fp_dst_idx[k]);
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
                int fp_arg_reg = backend_get_fp_arg_reg(BE(c), fp_dst_idx[k]);
                int32_t off = spill_base_offset + (fp_spill_sp[k] + 1) * 8;
                if (BE(c)->core.emit_load_fp_asm && fp_arg_reg >= 0) {
                    BE(c)->core.emit_load_fp_asm(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp), out);
                }
            }
        }
        /* 3. Vector args (SysV: whole __m128 in one XMM register): the
         * lowering recorded the 16-byte frame slot in the call side table;
         * the 8-byte scalar move above only set the low half. */
        if (c->asm_call_seq > 0 && c->asm_call_seq - 1 < ZC_MAX_TRACKED_CALLS &&
            c->asm_call_seq - 1 < c->lowering.ir_ctx.call_count && BE(c)->simd128->emit_vload_asm) {
            int vcidx = c->asm_call_seq - 1;
            int vcnt = c->lowering.ir_ctx.call_fp_spill_counts[vcidx];
            for (int f = 0; f < vcnt && f < 8; f++) {
                int32_t raw = c->lowering.ir_ctx.call_fp_spills[vcidx][f];
                int vkind = raw >> 24;
                if (vkind != ZC_FPSLOT_V128 && vkind != ZC_FPSLOT_V256 && vkind != ZC_FPSLOT_V512) continue;
                int vreg = backend_get_fp_arg_reg(BE(c), f);
                if (vreg < 0) vreg = f;
                if (vkind == ZC_FPSLOT_V512) {
                    if (BE(c)->avx512->emit_v512_load_asm)
                        BE(c)->avx512->emit_v512_load_asm(c, vreg, zero_cc_frame_base_reg(c),
                                                  zero_cc_frame_disp_at(c, -(raw & ZC_FPSLOT_OFF_MASK), extra_sp), out);
                    continue;
                }
                if (vkind == ZC_FPSLOT_V256) {
                    if (BE(c)->simd256->emit_v256_load_asm)
                        BE(c)->simd256->emit_v256_load_asm(c, vreg, zero_cc_frame_base_reg(c),
                                                  zero_cc_frame_disp_at(c, -(raw & ZC_FPSLOT_OFF_MASK), extra_sp), out);
                    continue;
                }
                BE(c)->simd128->emit_vload_asm(c, vreg, zero_cc_frame_base_reg(c),
                                      zero_cc_frame_disp_at(c, -(raw & ZC_FPSLOT_OFF_MASK), extra_sp), out);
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
            if (c->reloc_count < ZERO_CC_MAX_RELOCS && func_name && func_name[0]) {
                ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                r->text_patch_offset = 0;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
                r->is_call = true;
                r->is_tls = false;
            }
            fprintf(out, "\tjmp\t%s\n", func_name);
            return;
        }
        fprintf(out, "\tcall\t%s\n", func_name);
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

/* RET */
static void x86_emit_ret_asm(ZeroCCCompiler *, FILE *out) {
    fprintf(out, "\tret\n");
}

/* LABEL */
static void x86_emit_label_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "%s:\n", label);
}

/* JMP */
static void x86_emit_jmp_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjmp\t%s\n", label);
}

/* JEQ */
static void x86_emit_jeq_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tje\t%s\n", label);
}

/* JNE */
static void x86_emit_jne_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjne\t%s\n", label);
}

/* JLT */
static void x86_emit_jlt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjl\t%s\n", label);
}

/* JLE */
static void x86_emit_jle_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjle\t%s\n", label);
}

/* JGT */
static void x86_emit_jgt_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjg\t%s\n", label);
}

/* JGE */
static void x86_emit_jge_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "\tjge\t%s\n", label);
}

/* FP LOAD: movsd offset(%base), %xmm */
static void x86_emit_load_fp_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovsd\t%d(%%%s),%%%s\n", offset, base_name, dst_name);
}

/* FP STORE: movsd %xmm, offset(%base) */
static void x86_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->regs->fp_regs[src];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovsd\t%%%s,%d(%%%s)\n", src_name, offset, base_name);
}

/* FP ADD - x86's addsd is 2-operand (dst <- dst + src2); materialize src1
 * into dst first, with alias handling (dst may equal src1 or src2). */
static void x86_emit_fp_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    if (dst == src1) {
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        /* commutative: dst = src2 + src1 in place */
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* FP SUB - non-commutative; when dst aliases src2, stage src1 through the
 * FP scratch (xmm15, outside the allocatable pool). */
static void x86_emit_fp_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    const char *scratch = BE(c)->regs->fp_regs[15];
    if (dst == src1) {
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, scratch);
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", dst_name, scratch);
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", scratch, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* FP MUL (commutative, same pattern as ADD) */
static void x86_emit_fp_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    if (dst == src1) {
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* FP DIV (non-commutative, same pattern as SUB) */
static void x86_emit_fp_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    const char *scratch = BE(c)->regs->fp_regs[15];
    if (dst == src1) {
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, scratch);
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", dst_name, scratch);
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", scratch, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

/* FP compare: ucomisd src1, src2 (reg=src1, rm=src2 - matches the MC
 * emitter's operand order). The following OP_COND_SET reuses the standard
 * setcc path; ucomisd sets the same flags as cmp for ordered values. */
static void x86_emit_fp_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    fprintf(out, "\tucomisd\t%%%s,%%%s\n",
            BE(c)->regs->fp_regs[src2], BE(c)->regs->fp_regs[src1]);
}

/* FP MOV */
static void x86_emit_fp_mov_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src_name = BE(c)->regs->fp_regs[src];
    fprintf(out, "\tmovsd\t%%%s,%%%s\n", src_name, dst_name);
}

/* FP CVTSF: cvtsi2sd %reg, %xmm (int -> double) */
static void x86_emit_fp_cvtsf_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[fp_dst];
    const char *src_name = BE(c)->core.get_hw_reg_name(int_src);
    fprintf(out, "\tcvtsi2sd\t%%%s,%%%s\n", src_name, dst_name);
}

/* FP CVTSI: cvttsd2si %xmm, %reg (double -> int, truncate) */
static void x86_emit_fp_cvtsi_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(int_dst);
    const char *src_name = BE(c)->regs->fp_regs[fp_src];
    fprintf(out, "\tcvttsd2si\t%%%s,%%%s\n", src_name, dst_name);
}

/* VLA_ALLOC */
static void x86_emit_vla_alloc_asm(ZeroCCCompiler *c, int dst, int size, FILE *out) {
    static int vla_lbl_seq = 0;
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *size_name = BE(c)->core.get_hw_reg_name(size);
    int32_t sp_disp = c->lowering.vla.cur_sp_slot_disp;
    if (sp_disp != 0) {
        int seq = ++vla_lbl_seq;
        fprintf(out, "\tcmpq\t$0,%d(%%rbp)\n", (int)sp_disp);
        fprintf(out, "\tjne\t.Lvla_rst_%d\n", seq);
        fprintf(out, "\tmovq\t%%rsp,%d(%%rbp)\n", (int)sp_disp);
        fprintf(out, "\tjmp\t.Lvla_alc_%d\n", seq);
        fprintf(out, ".Lvla_rst_%d:\n", seq);
        fprintf(out, "\tmovq\t%d(%%rbp),%%rsp\n", (int)sp_disp);
        fprintf(out, ".Lvla_alc_%d:\n", seq);
    }
    fprintf(out, "\tsubq\t%%%s,%%rsp\n", size_name);
    fprintf(out, "\tmovq\t%%rsp,%%%s\n", dst_name);
}

/* PARAM_SAVE_INT: save incoming integer parameter to -offset(%%rbp) (or SP+delta) */
static void x86_emit_param_save_int_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out) {
    if (reg_idx >= 0 && reg_idx < BE(c)->conv->int_arg_reg_count) {
        int reg = BE(c)->conv->int_arg_regs[reg_idx];
        const char *reg_name = BE(c)->core.get_hw_reg_name(reg);
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", reg_name,
                (int)zero_cc_frame_disp(c, -offset), base_name);
    }
}

/* PARAM_SAVE_FP: save incoming FP parameter d0..d7 to -offset(%rbp) (or SP+delta) */
static void x86_emit_param_save_fp_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out) {
    if (reg_idx >= 0 && reg_idx < 8) {
        const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
        int32_t disp = zero_cc_frame_disp(c, -offset);
        if (is_single == 5) {
            /* _Float16 parameter (gcc xmm ABI): low 16 bits of the XMM
             * register (the binary16 pattern) into the 2-byte slot. */
            fprintf(out, "\tpextrw\t$0,%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 4) {
            fprintf(out, "\tvmovups\t%%zmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 3) {
            fprintf(out, "\tvmovups\t%%ymm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single == 2) {
            fprintf(out, "\tmovups\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else if (is_single) {
            /* Sprint 115m: raw low-32 store - the incoming register's low
             * 32 bits ARE the ABI float pattern (no cvtsd2ss narrow). */
            fprintf(out, "\tmovss\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        } else {
            fprintf(out, "\tmovsd\t%%xmm%d,%d(%%%s)\n", reg_idx, (int)disp, base_name);
        }
    }
}

/* VARIADIC_SPILL: spill remaining integer registers for va_start */
static void x86_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
static void x86_emit_variadic_spill_asm(ZeroCCCompiler *c, int param_count, int32_t base_offset, FILE *out) {
    (void)param_count;
    if (c->function_count > 0 && c->lowering.current_func_idx < c->function_count &&
        c->functions[c->lowering.current_func_idx].is_ms_abi) {
        static const char *ms_regs[4] = {"rcx", "rdx", "r8", "r9"};
        for (int i = 0; i < 4; i++) {
            fprintf(out, "\tmovq\t%%%s, %d(%%rbp)\n", ms_regs[i], 16 + i * 8);
        }
        return;
    }
    /* Mirror x86_emit_variadic_spill (MC path): spill ALL arg registers into
     * the 16-slot save area - integer regs first, then FP regs (lower 64
     * bits via movsd). va_start points the streams just past the named
     * params' slots, so the spill is unconditional. */
    static const char *arg_regs[6] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    int base = zero_cc_frame_base_reg(c);
    int gp_regs = BE(c)->conv->int_arg_reg_count;
    int fp_regs = BE(c)->conv->fp_arg_reg_count;
    for (int i = 0; i < gp_regs; i++) {
        fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", arg_regs[i],
                (int)zero_cc_frame_disp(c, -(base_offset + (int32_t)i * 8)), base_name);
    }
    for (int i = 0; i < fp_regs; i++) {
        if (BE(c)->core.emit_store_fp_asm) {
            BE(c)->core.emit_store_fp_asm(c, i, base, zero_cc_frame_disp(c, -(base_offset + (int32_t)(gp_regs + i) * 8)), out);
        }
    }
    if (!c->is_win64_abi && fp_regs == 8) {
        for (int i = 0; i < fp_regs; i++) {
            x86_emit_vstore_asm(c, i, base, zero_cc_frame_disp(c, -(base_offset + (gp_regs + fp_regs) * 8 + 16 * (8 - i))), out);
        }
    }
}

/* =========================================================================
 * Vector Instruction Emission (SSE2)
 * ========================================================================= */

/* Vector load (128-bit unaligned) - movups */
static void x86_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    fprintf(out, "\tmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), dst_name);
}

/* Vector store (128-bit unaligned) - movups */
static void x86_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovups\t%%%s,%d(%%%s)\n", src_name, offset, BE(c)->core.get_hw_reg_name(base));
}

/* Vector scalar add - addss */
static void x86_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\taddss\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar sub - subss */
static void x86_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubss\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar mul - mulss */
static void x86_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmulss\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar div - divss */
static void x86_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivss\t%%%s,%%%s\n", src2_name, dst_name);
}

static void x86_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
static void x86_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);

/* Vector packed single add - addps */
static void x86_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\taddps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed single sub - subps */
static void x86_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed single mul - mulps */
static void x86_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmulps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed single div - divps */
static void x86_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double add - addsd */
static void x86_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double sub - subsd */
static void x86_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double mul - mulsd */
static void x86_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double div - divsd */
static void x86_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double add - addpd */
static void x86_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\taddpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double sub - subpd */
static void x86_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double mul - mulpd */
static void x86_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmulpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double div - divpd */
static void x86_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector move scalar - movss */
static void x86_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector scalar double move - movsd */
static void x86_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovsd\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector move aligned packed single - movaps */
static void x86_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector move aligned packed double - movapd */
static void x86_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovapd\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector packed 8-bit int add - paddb */
static void x86_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpaddb\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 8-bit int sub - psubb */
static void x86_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        x86_emit_vmovaps_asm(c, 15, src2, out);
        x86_emit_vmovaps_asm(c, dst, src1, out);
        src2 = 15;
    } else if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpsubb\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 16-bit int add - paddw */
static void x86_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpaddw\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 16-bit int sub - psubw */
static void x86_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        x86_emit_vmovaps_asm(c, 15, src2, out);
        x86_emit_vmovaps_asm(c, dst, src1, out);
        src2 = 15;
    } else if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpsubw\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 16-bit int mul - pmullw */
static void x86_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpmullw\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 32-bit int add - paddd */
static void x86_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpaddd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 32-bit int sub - psubd */
static void x86_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpsubd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 32-bit int mul - pmulld */
static void x86_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpmulld\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector bitwise and - andps */
static void x86_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tandps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector bitwise or - orps */
static void x86_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\torps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector bitwise xor - xorps */
static void x86_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\txorps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector shuffle - shufps */
static void x86_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int, int src2, int imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tshufps\t$%d,%%%s,%%%s\n", imm, src2_name, dst_name);
}

/* Convert scalar int to scalar single - cvtsi2ss */
static void x86_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tcvtsi2ss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Convert scalar single to scalar int - cvtss2si */
static void x86_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtss2si\t%%%s,%%%s\n", src_name, dst_name);
}

/* Convert scalar single to scalar double - cvtss2sd */
static void x86_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", src_name, dst_name);
}

/* _Float16 <-> double via F16C (xmm15 scratch); mirrors x86_emit_fp_cvth2d/cvtd2h. */
static void x86_emit_fp_cvth2d_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(fp_dst);
    static const char *r32[16] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    fprintf(out, "\tmovd\t%%%s,%%xmm15\n\tvcvtph2ps\t%%xmm15,%%xmm15\n\tcvtss2sd\t%%xmm15,%%%s\n", r32[int_src & 15], d);
}
static void x86_emit_fp_cvtd2h_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *s = BE(c)->core.get_vec_reg_name(fp_src);
    static const char *r32[16] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    fprintf(out, "\tcvtsd2ss\t%%%s,%%xmm15\n\tvcvtps2ph\t$0,%%xmm15,%%xmm15\n\tmovd\t%%xmm15,%%%s\n", s, r32[int_dst & 15]);
}

/* Convert scalar double to scalar single - cvtsd2ss */
static void x86_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtsd2ss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector compare scalar single - cmpss */
static void x86_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tcmpss\t$%d,%%%s,%%%s\n", pred, src2_name, dst_name);
}

/* Vector scalar double comparison - cmpsd */
static void x86_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tcmpsd\t$%d,%%%s,%%%s\n", pred, src2_name, dst_name);
}

/* Horizontal SIMD Vector Reductions (Sprint 210) */
static void x86_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        if (esz == 3) {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\thaddpd\t%%%s,%%%s\n", dst_name, dst_name);
        } else {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\thaddps\t%%%s,%%%s\n", dst_name, dst_name);
            fprintf(out, "\thaddps\t%%%s,%%%s\n", dst_name, dst_name);
            fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", dst_name, dst_name);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tmovaps\t%%%s,%%xmm15\n", src_name);
        fprintf(out, "\tphaddd\t%%xmm15,%%xmm15\n");
        fprintf(out, "\tphaddd\t%%xmm15,%%xmm15\n");
        fprintf(out, "\tmovd\t%%xmm15,%%%s\n\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst), dst_name); /* 32-bit movd: a 64-bit dest would assemble as movq */
    }
}

static void x86_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        if (esz == 3) {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\tmovhlps\t%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tminsd\t%%xmm15,%%%s\n", dst_name);
        } else {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\tmovhlps\t%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tminps\t%%xmm15,%%%s\n", dst_name);
            fprintf(out, "\tshufps\t$1,%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tminss\t%%xmm15,%%%s\n", dst_name);
            fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", dst_name, dst_name);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tmovaps\t%%%s,%%xmm15\n", src_name);
        fprintf(out, "\tpshufd\t$0xee,%%xmm15,%%xmm14\n");
        fprintf(out, "\tpminsd\t%%xmm14,%%xmm15\n");
        fprintf(out, "\tpshufd\t$0x55,%%xmm15,%%xmm14\n");
        fprintf(out, "\tpminsd\t%%xmm14,%%xmm15\n");
        fprintf(out, "\tmovd\t%%xmm15,%%%s\n\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst), dst_name); /* 32-bit movd: a 64-bit dest would assemble as movq */
    }
}

static void x86_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (is_fp) {
        const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        if (esz == 3) {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\tmovhlps\t%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tmaxsd\t%%xmm15,%%%s\n", dst_name);
        } else {
            if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
            fprintf(out, "\tmovhlps\t%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tmaxps\t%%xmm15,%%%s\n", dst_name);
            fprintf(out, "\tshufps\t$1,%%%s,%%xmm15\n", dst_name);
            fprintf(out, "\tmaxss\t%%xmm15,%%%s\n", dst_name);
            fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", dst_name, dst_name);
        }
    } else {
        const char *src_name = BE(c)->core.get_vec_reg_name(src);
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tmovaps\t%%%s,%%xmm15\n", src_name);
        fprintf(out, "\tpshufd\t$0xee,%%xmm15,%%xmm14\n");
        fprintf(out, "\tpmaxsd\t%%xmm14,%%xmm15\n");
        fprintf(out, "\tpshufd\t$0x55,%%xmm15,%%xmm14\n");
        fprintf(out, "\tpmaxsd\t%%xmm14,%%xmm15\n");
        fprintf(out, "\tmovd\t%%xmm15,%%%s\n\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst), dst_name); /* 32-bit movd: a 64-bit dest would assemble as movq */
    }
}

static void x86_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (esz == 1 || esz == 2) {
        for (int lane = 0; lane < 16 / esz; lane++)
            fprintf(out, "\t%s\t$%d,%d(%%%s),%%%s\n", esz == 2 ? "pinsrw" : "pinsrb", lane, lane * stride, base_name, dst_name);
        return;
    }
    if (esz == 8) {
        fprintf(out, "\tmovsd\t(%%%s),%%%s\n", base_name, dst_name);
        fprintf(out, "\tpinsrq\t$1,%d(%%%s),%%%s\n", stride, base_name, dst_name);
    } else {
        fprintf(out, "\tmovss\t(%%%s),%%%s\n", base_name, dst_name);
        for (int lane = 1; lane < 4; lane++) {
            fprintf(out, "\tpinsrd\t$%d,%d(%%%s),%%%s\n", lane, lane * stride, base_name, dst_name);
        }
    }
}

static void x86_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (esz == 1 || esz == 2) {
        for (int lane = 0; lane < 16 / esz; lane++)
            fprintf(out, "\t%s\t$%d,%%%s,%d(%%%s)\n", esz == 2 ? "pextrw" : "pextrb", lane, src_name, lane * stride, base_name);
        return;
    }
    if (esz == 8) {
        fprintf(out, "\tmovsd\t%%%s,(%%%s)\n", src_name, base_name);
        fprintf(out, "\tpextrq\t$1,%%%s,%d(%%%s)\n", src_name, stride, base_name);
    } else {
        fprintf(out, "\tmovss\t%%%s,(%%%s)\n", src_name, base_name);
        for (int lane = 1; lane < 4; lane++) {
            fprintf(out, "\tpextrd\t$%d,%%%s,%d(%%%s)\n", lane, src_name, lane * stride, base_name);
        }
    }
}

static void x86_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *idx_name = BE(c)->core.get_vec_reg_name(idx);
    /* r10 is the address scratch; a spilled base is reloaded into r10, so
     * move it to r11 first. */
    if (base == 10) {
        fprintf(out, "\tmovq\t%%r10,%%r11\n");
        base = 11;
    }
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            fprintf(out, "\tpextrq\t$%d,%%%s,%%r10\n", k, idx_name);
            fprintf(out, "\tshlq\t$3,%%r10\n");
            fprintf(out, "\taddq\t%%%s,%%r10\n", base_name);
            fprintf(out, "\tpinsrq\t$%d,(%%r10),%%%s\n", k, dst_name);
        } else {
            fprintf(out, "\tpextrd\t$%d,%%%s,%%r10d\n", k, idx_name);
            fprintf(out, "\tmovslq\t%%r10d,%%r10\n");
            fprintf(out, "\tshlq\t$2,%%r10\n");
            fprintf(out, "\taddq\t%%%s,%%r10\n", base_name);
            fprintf(out, "\tpinsrd\t$%d,(%%r10),%%%s\n", k, dst_name);
        }
    }
}

static void x86_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *idx_name = BE(c)->core.get_vec_reg_name(idx);
    /* r10 is the address scratch; a spilled base is reloaded into r10, so
     * move it to r11 first. */
    if (base == 10) {
        fprintf(out, "\tmovq\t%%r10,%%r11\n");
        base = 11;
    }
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            fprintf(out, "\tpextrq\t$%d,%%%s,%%r10\n", k, idx_name);
            fprintf(out, "\tshlq\t$3,%%r10\n");
            fprintf(out, "\taddq\t%%%s,%%r10\n", base_name);
            fprintf(out, "\tpextrq\t$%d,%%%s,(%%r10)\n", k, src_name);
        } else {
            fprintf(out, "\tpextrd\t$%d,%%%s,%%r10d\n", k, idx_name);
            fprintf(out, "\tmovslq\t%%r10d,%%r10\n");
            fprintf(out, "\tshlq\t$2,%%r10\n");
            fprintf(out, "\taddq\t%%%s,%%r10\n", base_name);
            fprintf(out, "\tpextrd\t$%d,%%%s,(%%r10)\n", k, src_name);
        }
    }
}

static void x86_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out) {
    (void)esz;
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *true_name = BE(c)->core.get_vec_reg_name(src_true);
    const char *false_name = BE(c)->core.get_vec_reg_name(src_false);
    const char *mask_name = BE(c)->core.get_vec_reg_name(mask);
    const char *scratch_name = BE(c)->core.get_vec_reg_name(15);

    fprintf(out, "\tmovaps\t%%%s,%%%s\n", mask_name, scratch_name);
    fprintf(out, "\tandnps\t%%%s,%%%s\n", false_name, scratch_name);
    if (dst != mask) {
        fprintf(out, "\tmovaps\t%%%s,%%%s\n", mask_name, dst_name);
    }
    fprintf(out, "\tandps\t%%%s,%%%s\n", true_name, dst_name);
    fprintf(out, "\torps\t%%%s,%%%s\n", scratch_name, dst_name);
}

static void x86_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *s1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *s2_name = BE(c)->core.get_vec_reg_name(src2);
    const char *scratch_name = BE(c)->core.get_vec_reg_name(15);
    const char *ins_fp = (esz == 8 || esz == 3) ? "cmppd" : "cmpps";

    if (is_fp) {
        int pred = 0;
        const char *first = s1_name;
        const char *second = s2_name;
        switch (cond) {
            case CC_EQ: pred = 0; break;
            case CC_LT: case CC_FLT_LT: pred = 1; break;
            case CC_LE: case CC_FLT_LE: pred = 2; break;
            case CC_NE: pred = 4; break;
            case CC_GE: case CC_FLT_GE: pred = 2; first = s2_name; second = s1_name; break;
            case CC_GT: case CC_FLT_GT: pred = 1; first = s2_name; second = s1_name; break;
            default: pred = 0; break;
        }
        if (strcmp(dst_name, first) != 0) {
            fprintf(out, "\tmovaps\t%%%s,%%%s\n", first, dst_name);
        }
        fprintf(out, "\t%s\t$%d,%%%s,%%%s\n", ins_fp, pred, second, dst_name);
    } else {
        switch (cond) {
            case CC_EQ:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", s2_name, dst_name);
                break;
            case CC_NE:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
            case CC_GT:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\tpcmpgtd\t%%%s,%%%s\n", s2_name, dst_name);
                break;
            case CC_LT:
                if (dst != src2) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\tpcmpgtd\t%%%s,%%%s\n", s1_name, dst_name);
                break;
            case CC_GE:
                if (dst != src2) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\tpcmpgtd\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
            case CC_LE:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\tpcmpgtd\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
        }
    }
}

/* =========================================================================
 * 256-bit AVX/AVX2 Instruction Emission (Textual Assembly)
 * ========================================================================= */

static void x86_emit_v256_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%%%s,%d(%%%s)\n", x86_get_ymm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

static void x86_emit_v256_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvandps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvorps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvxorps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_zeroupper_asm(ZeroCCCompiler *c, FILE *out) {
    (void)c;
    fprintf(out, "\tvzeroupper\n");
}

static void x86_emit_v256_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddb\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubb\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpmullw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpmulld\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddq\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubq\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_pand_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpand\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_por_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpor\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

static void x86_emit_v256_pxor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpxor\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

/* AVX-512 512-bit vector assembly emitters */
static void x86_emit_v512_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%%%s,%d(%%%s)\n", x86_get_zmm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

static void x86_emit_v512_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvandps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvorps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvxorps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

/* AVX-512 Opmask / Predication (Sprint 201 & Sprint 205) */
static void x86_emit_kmov_to_k1_asm(ZeroCCCompiler *c, int src_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%%s,%%k1\n", x86_reg32_name(src_gpr));
}

static void x86_emit_kmov_to_k1_wide_asm(ZeroCCCompiler *c, int src_gpr, int width, FILE *out) {
    if (width == 2) fprintf(out, "\tkmovq\t%%%s,%%k1\n", BE(c)->core.get_hw_reg_name(src_gpr));
    else fprintf(out, "\tkmovd\t%%%s,%%k1\n", x86_reg32_name(src_gpr));
}

static void x86_emit_kmov_from_k1_asm(ZeroCCCompiler *c, int dst_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k1,%%%s\n", x86_reg32_name(dst_gpr));
}

static void x86_emit_kmov_to_k_asm(ZeroCCCompiler *c, int k_dst, int src_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%%s,%%k%d\n", x86_reg32_name(src_gpr), k_dst & 7);
}

static void x86_emit_kmov_from_k_asm(ZeroCCCompiler *c, int dst_gpr, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k%d,%%%s\n", k_src & 7, x86_reg32_name(dst_gpr));
}

static void x86_emit_kmov_kk_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k%d,%%k%d\n", k_src & 7, k_dst & 7);
}

static void x86_emit_kand_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkandw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

static void x86_emit_kor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkorw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

static void x86_emit_kxor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkxorw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

static void x86_emit_knot_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tknotw\t%%k%d,%%k%d\n", k_src & 7, k_dst & 7);
}

static void x86_emit_kortest_asm(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type, FILE *out) {
    (void)c;
    fprintf(out, "\tkortest%c\t%%k%d,%%k%d\n", ((test_type >> 1) & 1) ? 'b' : 'w', k_src2 & 7, k_src1 & 7);
    const char *rname = x86_reg32_name(dst_gpr);
    const char *bname = x86_reg8_name(dst_gpr);
    if ((test_type & 1) == 0) {
        fprintf(out, "\tsete\t%%%s\n", bname);
    } else {
        fprintf(out, "\tsetc\t%%%s\n", bname);
    }
    fprintf(out, "\tmovzbl\t%%%s,%%%s\n", bname, rname);
}

static void x86_emit_v512_blendps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out) {
    (void)c;
    fprintf(out, "\tvblendmps\t%%%s,%%%s,%%%s{%%k%d}\n",
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1),
            x86_get_zmm_reg_name(dst), k_mask & 7);
}

static void x86_emit_v512_blendpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out) {
    (void)c;
    fprintf(out, "\tvblendmpd\t%%%s,%%%s,%%%s{%%k%d}\n",
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1),
            x86_get_zmm_reg_name(dst), k_mask & 7);
}

static void x86_emit_v512_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z, FILE *out) {
    fprintf(out, "\tvmovup%c\t%d(%%%s),%%%s{%%k1}%s\n", (z & 2) ? 'd' : 's', offset, BE(c)->core.get_hw_reg_name(base), x86_get_zmm_reg_name(dst), (z & 1) ? "{z}" : "");
}

static void x86_emit_v512_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd, FILE *out) {
    fprintf(out, "\tvmovup%c\t%%%s,%d(%%%s){%%k1}\n", pd ? 'd' : 's', x86_get_zmm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

static void x86_emit_v512_mask_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_mask_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

static void x86_emit_v512_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, FILE *out) {
    (void)c;
    const char *insn = "vcmpps";
    bool is_64 = false;
    if (cmp_type == 1) { insn = "vcmppd"; is_64 = true; }
    else if (cmp_type == 2) { insn = "vpcmpd"; }
    else if (cmp_type == 3) { insn = "vpcmpud"; }
    else if (cmp_type == 4) { insn = "vpcmpq"; is_64 = true; }
    else if (cmp_type == 5) { insn = "vpcmpuq"; is_64 = true; }
    else if (cmp_type == 6) { insn = "vcmpph"; }
    else if (cmp_type == 7) { /* vcmpsh: scalar, xmm operands, result in k bit 0 */
        fprintf(out, "\tvcmpsh\t$%d,%%xmm%d,%%xmm%d,%%k1\n", imm_predicate, src2, src1);
        fprintf(out, "\tkmovw\t%%k1,%%%s\n", x86_reg32_name(dst_gpr));
        return;
    }
    fprintf(out, "\t%s\t$%d,%%%s,%%%s,%%k1\n", insn, imm_predicate, x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1));
    fprintf(out, "\t%s\t%%k1,%%%s\n", is_64 ? "kmovb" : (cmp_type == 6 ? "kmovd" : "kmovw"), x86_reg32_name(dst_gpr));
}

/* AVX-512 Integer SIMD Assembly (Sprint 202) */
static void x86_emit_v512_int_binop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\t%s\t%%%s,%%%s,%%%s%s\n", mnem, x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), mstr);
}

static void x86_emit_v512_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmulld", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmullq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmullq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pandd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpandd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpord", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pxord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpxord", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pandnd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpandnd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddb", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubb", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddw", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubw", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmullw", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pminsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminsd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmaxsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxsd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pminud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminud", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmaxud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxud", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_permd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_permps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermps", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_unop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\t%s\t%%%s,%%%s%s\n", mnem, x86_get_zmm_reg_name(src), x86_get_zmm_reg_name(dst), mstr);
}
static void x86_emit_v512_minps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminps", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_maxps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxps", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_minpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminpd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_maxpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxpd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pminsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminsq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmaxsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxsq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pminuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminuq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_pmaxuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxuq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_conflictd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpconflictd", dst, src, mask_mode, out);
}
static void x86_emit_v512_conflictq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpconflictq", dst, src, mask_mode, out);
}
static void x86_emit_v512_psllvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsllvd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_fmadd231ph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vfmadd231ph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_fmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (true || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfmaddcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
static void x86_emit_v512_fcmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (true || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfcmaddcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
static void x86_emit_v512_mulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (false || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfmulcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
static void x86_emit_v512_cmulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (false || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfcmulcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
static const char *x86_sh_rstr(int mask_mode) {
    static const char *r[] = {"", "{rn-sae},", "{rd-sae},", "{ru-sae},", "{rz-sae},"};
    int k = (mask_mode >> 2) & 7;
    return r[k > 4 ? 0 : k];
}
static const char *x86_sh_mstr(int mask_mode) {
    int m = mask_mode & 3;
    return (m == 2) ? "{%k1}{z}" : ((m == 1) ? "{%k1}" : "");
}
static void x86_emit_v512_addsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvaddsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_subsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvsubsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_mulsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvmulsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_divsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvdivsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_minsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvminsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_maxsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvmaxsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_sqrtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvsqrtsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_cvtss2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtss2sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_cvtsh2ss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsh2ss\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_cvtsd2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsd2sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_cvtsh2sd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsh2sd\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_fmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfmadd132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_fmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfmsub132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_fnmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfnmadd132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_fnmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfnmsub132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
static void x86_emit_v512_comieqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsete\t%%r11b\n\tjnp\t1f\n\tmovb\t$0,%%r11b\n1:\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_comiltsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src1, src2);
    fprintf(out, "\tseta\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_comilesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src1, src2);
    fprintf(out, "\tsetae\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_comigtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tseta\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_comigesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsetae\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_comineqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsetne\t%%r11b\n\tjnp\t1f\n\tmovb\t$1,%%r11b\n1:\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_cvtsi2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    fprintf(out, "\tvmovd\t%%xmm%d,%%r11d\n", src2);
    fprintf(out, "\tvcvtsi2shl\t%%r11d,%s%%xmm%d,%%xmm%d\n", x86_sh_rstr(mask_mode), src1, dst);
}
static void x86_emit_v512_cvtsi642sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    fprintf(out, "\tvmovq\t%%xmm%d,%%r11\n", src2);
    fprintf(out, "\tvcvtsi2shq\t%%r11,%s%%xmm%d,%%xmm%d\n", x86_sh_rstr(mask_mode), src1, dst);
}
static void x86_emit_v512_cvtsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2;
    fprintf(out, "\tvcvtsh2si\t%s%%xmm%d,%%r11d\n", x86_sh_rstr(mask_mode), src1);
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_cvtsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2;
    fprintf(out, "\tvcvtsh2si\t%s%%xmm%d,%%r11\n", x86_sh_rstr(mask_mode), src1);
    fprintf(out, "\tvmovq\t%%r11,%%xmm%d\n", dst);
}
static void x86_emit_v512_cvttsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2; (void)mask_mode;
    fprintf(out, "\tvcvttsh2si\t%%xmm%d,%%r11d\n", src1);
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
static void x86_emit_v512_cvttsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2; (void)mask_mode;
    fprintf(out, "\tvcvttsh2si\t%%xmm%d,%%r11\n", src1);
    fprintf(out, "\tvmovq\t%%r11,%%xmm%d\n", dst);
}
static void x86_emit_v512_maxph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_minph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_divph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vdivph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_mulph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmulph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_subph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vsubph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_addph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vaddph", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_cvtne2ps2bf16_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vcvtne2ps2bf16", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_cvtneps2bf16_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    /* zmm source, ymm destination */
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtneps2bf16\t%%%s,%%ymm%d%s\n", x86_get_zmm_reg_name(src), dst, mstr);
}
static void x86_emit_v512_dpbf16ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vdpbf16ps", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_permt2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermt2b", dst, src1, src2, mask_mode, out);
}

static void x86_emit_v512_permi2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermi2b", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_multishiftqb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmultishiftqb", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_permb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermb", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_dpwssds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpwssds", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_dpwssd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpwssd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_dpbusds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpbusds", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_dpbusd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpbusd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psrlvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsrlvd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psravd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsravd", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psllvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsllvq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psrlvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsrlvq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_psravq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsravq", dst, src1, src2, mask_mode, out);
}
static void x86_emit_v512_cvtdq2ps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvtdq2ps", dst, src, mask_mode, out);
}
static void x86_emit_v512_cvtps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvtps2dq", dst, src, mask_mode, out);
}
static void x86_emit_v512_cvttps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvttps2dq", dst, src, mask_mode, out);
}
static void x86_emit_v512_sqrtps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtps", dst, src, mask_mode, out);
}
static void x86_emit_v512_sqrtpd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtpd", dst, src, mask_mode, out);
}
static void x86_emit_v512_pabsd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpabsd", dst, src, mask_mode, out);
}
static void x86_emit_v512_pabsq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpabsq", dst, src, mask_mode, out);
}
static void x86_emit_v512_sqrtph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtph", dst, src, mask_mode, out);
}
static void x86_emit_v512_cvtps2phx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtps2phx\t%%zmm%d,%%ymm%d%s\n", src, dst, mstr);
}
static void x86_emit_v512_cvtph2psx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtph2psx\t%%ymm%d,%%zmm%d%s\n", src, dst, mstr);
}
static void x86_emit_v512_cvtw2ph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtw2ph\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
static void x86_emit_v512_cvtph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtph2w\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
static void x86_emit_v512_cvttph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvttph2w\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
static void x86_emit_v512_compressw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressw", dst, src, mask_mode, out);
}
static void x86_emit_v512_compressb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressb", dst, src, mask_mode, out);
}
static void x86_emit_v512_expandw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandw", dst, src, mask_mode, out);
}
static void x86_emit_v512_expandb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandb", dst, src, mask_mode, out);
}
static void x86_emit_v512_popcntq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpopcntq", dst, src, mask_mode, out);
}
static void x86_emit_v512_popcntd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpopcntd", dst, src, mask_mode, out);
}
static void x86_emit_v512_expandd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandd", dst, src, mask_mode, out);
}
static void x86_emit_v512_expandq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandq", dst, src, mask_mode, out);
}
static void x86_emit_v512_compressd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressd", dst, src, mask_mode, out);
}
static void x86_emit_v512_compressq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressq", dst, src, mask_mode, out);
}

static void x86_emit_v512_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *idx_name = x86_get_zmm_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *mnem = "vgatherdps";
    if (op_type == 1) mnem = "vpgatherdd";
    else if (op_type == 2) mnem = "vgatherqpd";
    else if (op_type == 3) mnem = "vpgatherqq";
    fprintf(out, "\t%s\t(%%%s,%%%s,%d),%%%s{%%k1}\n", mnem, base_name, idx_name, scale, dst_name);
}

static void x86_emit_v512_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type, FILE *out) {
    const char *src_name = x86_get_zmm_reg_name(src);
    const char *idx_name = x86_get_zmm_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *mnem = "vscatterdps";
    if (op_type == 1) mnem = "vpscatterdd";
    else if (op_type == 2) mnem = "vscatterqpd";
    else if (op_type == 3) mnem = "vpscatterqq";
    fprintf(out, "\t%s\t%%%s,(%%%s,%%%s,%d){%%k1}\n", mnem, src_name, base_name, idx_name, scale);
}

static void x86_emit_v512_round_ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out) {
    (void)c;
    static const char *const rc_names[] = {"rn-sae", "rd-sae", "ru-sae", "rz-sae"};
    const char *rc_str = rc_names[rc & 3];
    const char *mnem = (op_type == 1) ? "vsubps" : ((op_type == 2) ? "vmulps" : ((op_type == 3) ? "vdivps" : "vaddps"));
    fprintf(out, "\t%s\t{%s},%%%s,%%%s,%%%s\n", mnem, rc_str,
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_round_pd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out) {
    (void)c;
    static const char *const rc_names[] = {"rn-sae", "rd-sae", "ru-sae", "rz-sae"};
    const char *rc_str = rc_names[rc & 3];
    const char *mnem = (op_type == 1) ? "vsubpd" : ((op_type == 2) ? "vmulpd" : ((op_type == 3) ? "vdivpd" : "vaddpd"));
    fprintf(out, "\t%s\t{%s},%%%s,%%%s,%%%s\n", mnem, rc_str,
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

static void x86_emit_v512_broadcastss_asm(ZeroCCCompiler *c, int dst, int base, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tvbroadcastss\t(%%%s),%%%s\n", base_name, dst_name);
}

static void x86_emit_v512_broadcastsd_asm(ZeroCCCompiler *c, int dst, int base, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tvbroadcastsd\t(%%%s),%%%s\n", base_name, dst_name);
}

static void x86_emit_vl_mask_arith_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl, FILE *out) {
    (void)c;
    const char *mnem = is_double ?
        ((op_type == 1) ? "vsubpd" : ((op_type == 2) ? "vmulpd" : ((op_type == 3) ? "vdivpd" : "vaddpd"))) :
        ((op_type == 1) ? "vsubps" : ((op_type == 2) ? "vmulps" : ((op_type == 3) ? "vdivps" : "vaddps")));
    const char *d_name = (vl == 0) ? x86_get_vec_reg_name(dst) : ((vl == 1) ? x86_get_ymm_reg_name(dst) : x86_get_zmm_reg_name(dst));
    const char *s1_name = (vl == 0) ? x86_get_vec_reg_name(src1) : ((vl == 1) ? x86_get_ymm_reg_name(src1) : x86_get_zmm_reg_name(src1));
    const char *s2_name = (vl == 0) ? x86_get_vec_reg_name(src2) : ((vl == 1) ? x86_get_ymm_reg_name(src2) : x86_get_zmm_reg_name(src2));
    fprintf(out, "\t%s\t%%%s,%%%s,%%%s{%%k1}%s\n", mnem, s2_name, s1_name, d_name, z ? "{z}" : "");
}

static void x86_emit_vl_mask_int_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl, FILE *out) {
    (void)c;
    const char *mnem;
    static const char *const names[16][4] = {
        {"vpaddb",  "vpaddw",  "vpaddd",  "vpaddq"},
        {"vpsubb",  "vpsubw",  "vpsubd",  "vpsubq"},
        {NULL,       "vpmullw", "vpmulld", "vpmullq"},
        {NULL, NULL, NULL, NULL},
        {"vpandd",  "vpandd",  "vpandd",  "vpandq"},
        {"vpord",   "vpord",   "vpord",   "vporq"},
        {"vpxord",  "vpxord",  "vpxord",  "vpxorq"},
        {"vpandnd", "vpandnd", "vpandnd", "vpandnq"},
        {"vpminsb", "vpminsw", "vpminsd", "vpminsq"},
        {"vpmaxsb", "vpmaxsw", "vpmaxsd", "vpmaxsq"},
        {"vpminub", "vpminuw", "vpminud", "vpminuq"},
        {"vpmaxub", "vpmaxuw", "vpmaxud", "vpmaxuq"},
        {NULL, NULL, NULL, NULL},
        {"vpabsb",  "vpabsw",  "vpabsd",  "vpabsq"},
        {NULL, NULL, NULL, NULL},
        {NULL, NULL, NULL, NULL},
    };
    int ei = (esz == 1) ? 0 : (esz == 2) ? 1 : (esz == 4) ? 2 : 3;
    mnem = names[alu & 0xF][ei];
    if (!mnem) mnem = "vpaddd";
    const char *d_name = (vl == 0) ? x86_get_vec_reg_name(dst) : x86_get_ymm_reg_name(dst);
    const char *s1_name = (vl == 0) ? x86_get_vec_reg_name(src1) : x86_get_ymm_reg_name(src1);
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : "{%k1}";
    if (alu == 13) {
        fprintf(out, "\t%s\t%%%s,%%%s%s\n", mnem, s1_name, d_name, mstr);
    } else {
        const char *s2_name = (vl == 0) ? x86_get_vec_reg_name(src2) : x86_get_ymm_reg_name(src2);
        fprintf(out, "\t%s\t%%%s,%%%s,%%%s%s\n", mnem, s2_name, s1_name, d_name, mstr);
    }
}

static void x86_emit_vl_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl, FILE *out) {
    (void)c;
    const char *insn = "vpcmpd";
    if (cmp_type == 3) insn = "vpcmpud";
    else if (cmp_type == 4) insn = "vpcmpq";
    else if (cmp_type == 5) insn = "vpcmpuq";
    const char *s1 = (vl == 0) ? x86_get_vec_reg_name(src1) : x86_get_ymm_reg_name(src1);
    const char *s2 = (vl == 0) ? x86_get_vec_reg_name(src2) : x86_get_ymm_reg_name(src2);
    fprintf(out, "\t%s\t$%d,%%%s,%%%s,%%k1\n", insn, imm_predicate, s2, s1);
    fprintf(out, "\tkmovw\t%%k1,%%%s\n", x86_reg32_name(dst_gpr));
}

static void x86_emit_vl_blend_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl, FILE *out) {
    (void)c;
    const char *d = (vl == 0) ? x86_get_vec_reg_name(dst) : x86_get_ymm_reg_name(dst);
    const char *s1 = (vl == 0) ? x86_get_vec_reg_name(src1) : x86_get_ymm_reg_name(src1);
    const char *s2 = (vl == 0) ? x86_get_vec_reg_name(src2) : x86_get_ymm_reg_name(src2);
    fprintf(out, "\tvpblendm%c\t%%%s,%%%s,%%%s{%%k1}\n", (esz == 8) ? 'q' : 'd', s2, s1, d);
}

static void x86_emit_vl_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl, FILE *out) {
    int z = flags & 1, pd = (flags >> 1) & 1, is_int = (flags >> 2) & 1;
    const char *mnem = is_int ? (pd ? "vmovdqu64" : "vmovdqu32") : (pd ? "vmovupd" : "vmovups");
    const char *d = (vl == 0) ? x86_get_vec_reg_name(dst) : x86_get_ymm_reg_name(dst);
    fprintf(out, "\t%s\t%d(%%%s),%%%s{%%k1}%s\n", mnem, offset, BE(c)->core.get_hw_reg_name(base), d, z ? "{z}" : "");
}

static void x86_emit_vl_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl, FILE *out) {
    int pd = flags & 1, is_int = (flags >> 1) & 1;
    const char *mnem = is_int ? (pd ? "vmovdqu64" : "vmovdqu32") : (pd ? "vmovupd" : "vmovups");
    const char *s = (vl == 0) ? x86_get_vec_reg_name(src) : x86_get_ymm_reg_name(src);
    fprintf(out, "\t%s\t%%%s,%d(%%%s){%%k1}\n", mnem, s, offset, BE(c)->core.get_hw_reg_name(base));
}

static void x86_emit_vl_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl, FILE *out) {
    const char *dst_name = (vl == 0) ? x86_get_vec_reg_name(dst) : ((vl == 1) ? x86_get_ymm_reg_name(dst) : x86_get_zmm_reg_name(dst));
    const char *src1_name = (vl == 0) ? x86_get_vec_reg_name(src1) : ((vl == 1) ? x86_get_ymm_reg_name(src1) : x86_get_zmm_reg_name(src1));
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *mnem;
    const char *bcast_spec;
    if (is_double) {
        mnem = (op_type == 1) ? "vsubpd" : ((op_type == 2) ? "vmulpd" : ((op_type == 3) ? "vdivpd" : "vaddpd"));
        bcast_spec = (vl == 0) ? "{1to2}" : ((vl == 1) ? "{1to4}" : "{1to8}");
    } else {
        mnem = (op_type == 1) ? "vsubps" : ((op_type == 2) ? "vmulps" : ((op_type == 3) ? "vdivps" : "vaddps"));
        bcast_spec = (vl == 0) ? "{1to4}" : ((vl == 1) ? "{1to8}" : "{1to16}");
    }
    fprintf(out, "\t%s\t(%%%s)%s,%%%s,%%%s\n", mnem, base_name, bcast_spec, src1_name, dst_name);
}

static void x86_emit_v512_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, FILE *out) {
    x86_emit_vl_bcast_arith_asm(c, dst, src1, base, is_double, op_type, 2, out);
}

/* =========================================================================
 * GNU __int128 (Sprint 109): 128-bit ops, GAS text forms. Mirrors the raw
 * emitters in x86_64.c (same carry/borrow chains, rax/rdx mul scratch).
 * ========================================================================= */
static void x86_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\taddq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\tadcq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
static void x86_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\tsubq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\tsbbq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
/* low 128 bits of a 128x128 product; rax/rdx are reserved scratch for
 * OP_MUL128 (live_range.h pins them), mirroring x86_emit_mul128. */
static void x86_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tmovq\t%%%s,%%rax\n", alo_n);
    fprintf(out, "\tmulq\t%%%s\n", blo_n);
    fprintf(out, "\tmovq\t%%rax,%%%s\n", dlo_n);
    fprintf(out, "\tmovq\t%%rdx,%%%s\n", dhi_n);
    fprintf(out, "\tmovq\t%%%s,%%rax\n", alo_n);
    fprintf(out, "\tmulq\t%%%s\n", bhi_n);
    fprintf(out, "\taddq\t%%rax,%%%s\n", dhi_n);
    fprintf(out, "\tmovq\t%%%s,%%rax\n", ahi_n);
    fprintf(out, "\tmulq\t%%%s\n", blo_n);
    fprintf(out, "\taddq\t%%rax,%%%s\n", dhi_n);
}
static void x86_emit_mul128_spilled_asm(ZeroCCCompiler *c,
                                        int32_t d_lo, int32_t d_hi,
                                        int32_t a_lo, int32_t a_hi,
                                        int32_t b_lo, int32_t b_hi, FILE *out) {
    /* Spilled MUL128 (Sprint 109): all operands in frame slots; rax/rdx are
     * reserved around OP_MUL128 (VREG_0/VREG_2 intervals). */
    const char *base_n = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_lo, base_n);
    fprintf(out, "\tmulq\t%d(%%%s)\n", b_lo, base_n);
    fprintf(out, "\tmovq\t%%rax,%d(%%%s)\n", d_lo, base_n);
    fprintf(out, "\tmovq\t%%rdx,%d(%%%s)\n", d_hi, base_n);
    fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_lo, base_n);
    fprintf(out, "\tmulq\t%d(%%%s)\n", b_hi, base_n);
    fprintf(out, "\taddq\t%%rax,%d(%%%s)\n", d_hi, base_n);
    fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_hi, base_n);
    fprintf(out, "\tmulq\t%d(%%%s)\n", b_lo, base_n);
    fprintf(out, "\taddq\t%%rax,%d(%%%s)\n", d_hi, base_n);
}
/* ADD128/SUB128/AND128/OR128/XOR128 with b and d in frame slots, a in
 * registers or a frame slot (Sprint 109, -S twin of x86_emit_bin128_sp):
 * the register-form emits are two-step (`mov d, a; alu d, b`), NOT d==b
 * alias-safe, so compute through the (r10, r11) scratch pair and write d
 * only after both source halves are consumed. */
static void x86_emit_bin128_sp_asm(ZeroCCCompiler *c, int op, int a_mem,
                                   int a_lo, int a_hi,
                                   int32_t b_lo, int32_t b_hi,
                                   int32_t d_lo, int32_t d_hi, FILE *out) {
    const char *base_n = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    const char *plo_n = BE(c)->core.get_hw_reg_name(BE(c)->g128_scratch_lo[0]);
    const char *phi_n = BE(c)->core.get_hw_reg_name(BE(c)->g128_scratch_hi[0]);
    const char *alo_n = BE(c)->core.get_hw_reg_name(a_lo);
    const char *ahi_n = BE(c)->core.get_hw_reg_name(a_hi);
    const char *lo_op, *hi_op;
    switch (op) {
        case OP_SUB128: lo_op = "subq"; hi_op = "sbbq"; break;
        case OP_AND128: lo_op = "andq"; hi_op = "andq"; break;
        case OP_OR128:  lo_op = "orq";  hi_op = "orq";  break;
        case OP_XOR128: lo_op = "xorq"; hi_op = "xorq"; break;
        case OP_ADD128:
        default:        lo_op = "addq"; hi_op = "adcq"; break;
    }
    if (a_mem) fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", a_lo, base_n, plo_n);
    else        fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, plo_n);
    fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", b_lo, base_n, phi_n);
    fprintf(out, "\t%s\t%%%s,%%%s\n", lo_op, phi_n, plo_n);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", plo_n, d_lo, base_n);
    if (a_mem) fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", a_hi, base_n, plo_n);
    else        fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, plo_n);
    fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", b_hi, base_n, phi_n);
    fprintf(out, "\t%s\t%%%s,%%%s\n", hi_op, phi_n, plo_n);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", plo_n, d_hi, base_n);
}
/* Mixed spilled/register MUL128 (Sprint 109, -S twin of
 * x86_emit_mul128_mixed): each operand keeps its natural home; rax/rdx are
 * reserved around OP_MUL128. d_mem selects d's home (0: registers in
 * d_lo/d_hi; 1: frame displacements). */
static void x86_emit_mul128_mixed_asm(ZeroCCCompiler *c,
                                      int d_mem, int d_lo, int d_hi,
                                      int a_mem, int a_lo, int a_hi,
                                      int b_mem, int b_lo, int b_hi, FILE *out) {
    const char *base_n = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
    /* P0 = a_lo * b_lo */
    if (a_mem) fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_lo, base_n);
    else        fprintf(out, "\tmovq\t%%%s,%%rax\n", BE(c)->core.get_hw_reg_name(a_lo));
    if (b_mem) fprintf(out, "\tmulq\t%d(%%%s)\n", b_lo, base_n);
    else        fprintf(out, "\tmulq\t%%%s\n", BE(c)->core.get_hw_reg_name(b_lo));
    if (d_mem) {
        fprintf(out, "\tmovq\t%%rax,%d(%%%s)\n", d_lo, base_n);
        fprintf(out, "\tmovq\t%%rdx,%d(%%%s)\n", d_hi, base_n);
    } else {
        fprintf(out, "\tmovq\t%%rax,%%%s\n", BE(c)->core.get_hw_reg_name(d_lo));
        fprintf(out, "\tmovq\t%%rdx,%%%s\n", BE(c)->core.get_hw_reg_name(d_hi));
    }
    /* P1 = a_lo * b_hi; d_hi += P1.lo */
    if (a_mem) fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_lo, base_n);
    else        fprintf(out, "\tmovq\t%%%s,%%rax\n", BE(c)->core.get_hw_reg_name(a_lo));
    if (b_mem) fprintf(out, "\tmulq\t%d(%%%s)\n", b_hi, base_n);
    else        fprintf(out, "\tmulq\t%%%s\n", BE(c)->core.get_hw_reg_name(b_hi));
    if (d_mem) fprintf(out, "\taddq\t%%rax,%d(%%%s)\n", d_hi, base_n);
    else        fprintf(out, "\taddq\t%%rax,%%%s\n", BE(c)->core.get_hw_reg_name(d_hi));
    /* P2 = a_hi * b_lo; d_hi += P2.lo */
    if (a_mem) fprintf(out, "\tmovq\t%d(%%%s),%%rax\n", a_hi, base_n);
    else        fprintf(out, "\tmovq\t%%%s,%%rax\n", BE(c)->core.get_hw_reg_name(a_hi));
    if (b_mem) fprintf(out, "\tmulq\t%d(%%%s)\n", b_lo, base_n);
    else        fprintf(out, "\tmulq\t%%%s\n", BE(c)->core.get_hw_reg_name(b_lo));
    if (d_mem) fprintf(out, "\taddq\t%%rax,%d(%%%s)\n", d_hi, base_n);
    else        fprintf(out, "\taddq\t%%rax,%%%s\n", BE(c)->core.get_hw_reg_name(d_hi));
}
static void x86_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\tandq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\tandq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
static void x86_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\torq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\torq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
static void x86_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\txorq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\txorq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
static void x86_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    fprintf(out, "\tnotq\t%%%s\n", dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
    fprintf(out, "\tnotq\t%%%s\n", dhi_n);
}
/* -x = ~x + 1: CF after `not`+`add $1` is (x.lo==0), carried into the high
 * half with `adcq $0` (mirrors x86_emit_neg128). */
static void x86_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    fprintf(out, "\tnotq\t%%%s\n", dlo_n);
    fprintf(out, "\taddq\t$1,%%%s\n", dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
    fprintf(out, "\tnotq\t%%%s\n", dhi_n);
    fprintf(out, "\tadcq\t$0,%%%s\n", dhi_n);
}
static void x86_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
}
static void x86_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    fprintf(out, "\tmovq\t$%ld,%%%s\n", (long)imm, dlo_n);
    fprintf(out, "\tmovq\t$0,%%%s\n", dhi_n);
}
static void x86_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *base_n = BE(c)->core.get_hw_reg_name(base);
    /* Aliasing: if dlo == base, load the hi half first - the lo load would
     * otherwise clobber the base (see x86_emit_load128). */
    if (dlo == base) {
        fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", offset + 8, base_n, dhi_n);
        fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", offset, base_n, dlo_n);
    } else {
        fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", offset, base_n, dlo_n);
        fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", offset + 8, base_n, dhi_n);
    }
}
static void x86_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out) {
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *base_n = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", slo_n, offset, base_n);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", shi_n, offset + 8, base_n);
}
static void x86_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dlo_n);
    fprintf(out, "\tmovq\t$0,%%%s\n", dhi_n);
}
static void x86_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dlo_n);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dhi_n);
    fprintf(out, "\tsarq\t$63,%%%s\n", dhi_n);
}
static void x86_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out) {
    const char *dst_n = BE(c)->core.get_hw_reg_name(dst), *slo_n = BE(c)->core.get_hw_reg_name(slo);
    if (dst != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dst_n);
}

/* =========================================================================
 * GNU inline asm (Sprint 135, Phase 1: AOT text passthrough, x86-64)
 *
 * Interpolates GNU operand specifiers into the template and writes the
 * result to the .s stream. Register allocation already resolved every
 * operand temp (r operands in registers, m operands as address temps);
 * digit-bound inputs are materialized into their output's register first.
 * ========================================================================= */

/* Width-variant AT&T register name for a hardware register number (the LRA
 * index space): 0=rax 1=rcx 2=rdx 3=rbx 4=rsp 5=rbp 6=rsi 7=rdi 8-15=r8-r15. */
static const char *x86_asm_operand_reg_name(int phys, int width) {
    static const char *n64[16] = {"rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi","r8","r9","r10","r11","r12","r13","r14","r15"};
    static const char *n32[16] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    static const char *n16[16] = {"ax","cx","dx","bx","sp","bp","si","di","r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w"};
    static const char *n8[16]  = {"al","cl","dl","bl","spl","bpl","sil","dil","r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b"};
    if (phys < 0 || phys > 15) return "rax";
    switch (width) {
        case 8:  return n8[phys];
        case 16: return n16[phys];
        case 32: return n32[phys];
        default: return n64[phys];
    }
}

static const char *x86_asm_mov_suffix(int width) {
    switch (width) {
        case 8:  return "b";
        case 16: return "w";
        case 32: return "l";
        default: return "q";
    }
}

static void x86_filter_dialect(const char *in, char *out, size_t out_cap) {
    size_t o = 0;
    while (*in && o + 1 < out_cap) {
        if (*in == '{') {
            const char *end_brace = strchr(in, '}');
            const char *pipe_ch = end_brace ? memchr(in, '|', (size_t)(end_brace - in)) : NULL;
            if (end_brace && pipe_ch) {
                in++;
                while (in < pipe_ch && o + 1 < out_cap) {
                    out[o++] = *in++;
                }
                in = end_brace + 1;
                continue;
            }
        }
        out[o++] = *in++;
    }
    out[o] = '\0';
}

static void x86_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out) {
    const Instr *instr = ir_get(c, idx);
    if (!instr) return;
    IRAsmArgs aa_view;
    const IRAsmArgs *aa = ir_asm_args_collect(c, idx, &aa_view);
    if (!aa || !aa->template_str) return;

    int32_t spill_base_offset = c->regalloc.spill_base_offset;

    /* Locate the first output operand in the array (the lowering records
     * all outputs first, then inputs - GCC template order). */
    int first_out = -1;
    for (int o = 0; o < aa->op_count; o++) {
        if (aa->ops[o].kind == ZC_ASM_OP_OUT_R || aa->ops[o].kind == ZC_ASM_OP_INOUT_R ||
            aa->ops[o].kind == ZC_ASM_OP_OUT_M) {
            first_out = o;
            break;
        }
    }

    /* Materialize digit-bound inputs into their output's register: the
     * template references the shared operand once, at the output's %N. */
    for (int o = 0; o < aa->op_count; o++) {
        const IRAsmOperand *op = &aa->ops[o];
        if (op->digit < 0 || first_out < 0) continue;
        int out_pos = first_out + op->digit;
        if (out_pos < 0 || out_pos >= aa->op_count) continue;
        const IRAsmOperand *oop = &aa->ops[out_pos];
        int width = oop->width ? oop->width : 64;
        int out_phys = regalloc_get_reg_for_temp(&c->regalloc, oop->temp);
        int in_sp = regalloc_get_spill_slot_for_temp(&c->regalloc, op->temp);
        int in_phys;
        if (in_sp >= 0) {
            /* Defensive: asm operands are no_spill, so this should be
             * unreachable; reload into scratch1 to stay well-defined. */
            int32_t off = spill_base_offset + (in_sp + 1) * 8;
            fprintf(out, "\tmovq\t%d(%%%s),%%%s\n", (int)zero_cc_frame_disp(c, -off),
                    BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)),
                    BE(c)->core.get_hw_reg_name(BE(c)->scratch_reg1));
            in_phys = BE(c)->scratch_reg1;
        } else {
            in_phys = regalloc_get_reg_for_temp(&c->regalloc, op->temp);
        }
        const char *in_n = x86_asm_operand_reg_name(in_phys, width);
        const char *out_n = x86_asm_operand_reg_name(out_phys, width);
        if (strcmp(in_n, out_n) != 0) {
            fprintf(out, "\tmov%s\t%%%s,%%%s\n", x86_asm_mov_suffix(width), in_n, out_n);
        }
    }

    /* Interpolate the template and write it. %% -> %; %N/%aN/%{q,l,w,b,c}N
     * -> the operand's register (width-variant) or memory form; anything
     * else passes through. */
    /* The raw template goes between #APP/#NO_APP (gcc's convention): gas's
     * C preprocessor is off, so backslashes, leading tabs and '#' in the
     * user text cannot be mangled by macro/continuation processing. */
    fprintf(out, "#APP\n\t/* GNU asm */\n\t");
    char filtered_tpl[4096];
    x86_filter_dialect(aa->template_str, filtered_tpl, sizeof(filtered_tpl));
    const char *p = filtered_tpl;
    fprintf(out, "\t");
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
            if (*p >= '0' && *p <= '9') {
                int n = *p - '0';
                p++;
                int width = 0;
                if (*p == 'a') { p++; }                       /* alternate: same form in Phase 1 */
                else if (*p == 'q') { p++; width = 64; }
                else if (*p == 'l') { p++; width = 32; }
                else if (*p == 'w') { p++; width = 16; }
                else if (*p == 'b' || *p == 'c') { p++; width = 8; }
                if (n >= aa->op_count) {
                    int inout_count = 0;
                    for (int k = 0; k < aa->op_count; k++) {
                        if (aa->ops[k].kind == ZC_ASM_OP_INOUT_R) inout_count++;
                    }
                    if (n < aa->op_count + inout_count) {
                        int inout_idx = n - aa->op_count;
                        int found_idx = 0;
                        const IRAsmOperand *target_op = NULL;
                        for (int k = 0; k < aa->op_count; k++) {
                            if (aa->ops[k].kind == ZC_ASM_OP_INOUT_R) {
                                if (found_idx == inout_idx) { target_op = &aa->ops[k]; break; }
                                found_idx++;
                            }
                        }
                        if (target_op) {
                            int phys = regalloc_get_reg_for_temp(&c->regalloc, target_op->temp);
                            fprintf(out, "%%%s", x86_asm_operand_reg_name(phys,
                                width ? width : (target_op->width ? target_op->width : 64)));
                            continue;
                        }
                    }
                    int label_idx = n - (aa->op_count + inout_count);
                    if (label_idx < 0) label_idx = n - aa->op_count;
                    if (label_idx >= 0 && label_idx < aa->goto_label_count) {
                        int target_lbl = (int)aa->goto_labels[label_idx];
                        fprintf(out, ".L%zu_%u", (size_t)c->lowering.current_func_idx, (unsigned)target_lbl);
                        continue;
                    }
                    fprintf(out, "%%bad");
                    continue;
                }
                const IRAsmOperand *op = &aa->ops[n];
                if (op->kind == ZC_ASM_OP_OUT_M || op->kind == ZC_ASM_OP_IN_M) {
                    int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, op->temp);
                    if (sp >= 0) {
                        int32_t off = spill_base_offset + (sp + 1) * 8;
                        fprintf(out, "\n\tmovq\t%d(%%%s),%%%s", (int)zero_cc_frame_disp(c, -off),
                                BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c)),
                                BE(c)->core.get_hw_reg_name(BE(c)->scratch_reg1));
                        fprintf(out, "(%%%s)", BE(c)->core.get_hw_reg_name(BE(c)->scratch_reg1));
                    } else {
                        int phys = regalloc_get_reg_for_temp(&c->regalloc, op->temp);
                        fprintf(out, "(%%%s)", BE(c)->core.get_hw_reg_name(phys));
                    }
                } else {
                    int phys = regalloc_get_reg_for_temp(&c->regalloc, op->temp);
                    fprintf(out, "%%%s", x86_asm_operand_reg_name(phys,
                        width ? width : (op->width ? op->width : 64)));
                }
                continue;
            }
            /* Unknown escape: pass through */
            fputc('%', out);
            fputc(*p, out);
            p++;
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
    fputc('\n', out);
    fprintf(out, "#NO_APP\n");
}

static void x86_emit_load_sized_asm(ZeroCCCompiler *c, int phys_dst, int phys_addr, int size_bytes, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        fprintf(out, "\tmovzbq\t(%%%s),%%%s\n", addr_name, dst_name);
    } else if (size_bytes == 2) {
        fprintf(out, "\tmovzwq\t(%%%s),%%%s\n", addr_name, dst_name);
    } else if (size_bytes == 4) {
        static const char *r32_names[] = {
            "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
            "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
        };
        const char *reg_name = (phys_dst >= 0 && phys_dst < 16) ? r32_names[phys_dst] : dst_name;
        fprintf(out, "\tmovl\t(%%%s),%%%s\n", addr_name, reg_name);
    } else {
        fprintf(out, "\tmovq\t(%%%s),%%%s\n", addr_name, dst_name);
    }
}

static void x86_emit_store_sized_asm(ZeroCCCompiler *c, int phys_val, int phys_addr, int size_bytes, FILE *out) {
    const char *val_name = BE(c)->core.get_hw_reg_name(phys_val);
    const char *addr_name = BE(c)->core.get_hw_reg_name(phys_addr);
    if (size_bytes == 1) {
        static const char *r8_names[] = {
            "al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
            "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"
        };
        const char *reg_name = (phys_val >= 0 && phys_val < 16) ? r8_names[phys_val] : val_name;
        fprintf(out, "\tmovb\t%%%s,(%%%s)\n", reg_name, addr_name);
    } else if (size_bytes == 2) {
        static const char *r16_names[] = {
            "ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
            "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"
        };
        const char *reg_name = (phys_val >= 0 && phys_val < 16) ? r16_names[phys_val] : val_name;
        fprintf(out, "\tmovw\t%%%s,(%%%s)\n", reg_name, addr_name);
    } else if (size_bytes == 4) {
        static const char *r32_names[] = {
            "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
            "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
        };
        const char *reg_name = (phys_val >= 0 && phys_val < 16) ? r32_names[phys_val] : val_name;
        fprintf(out, "\tmovl\t%%%s,(%%%s)\n", reg_name, addr_name);
    } else {
        fprintf(out, "\tmovq\t%%%s,(%%%s)\n", val_name, addr_name);
    }
}

static void x86_emit_test_zero_asm(ZeroCCCompiler *c, int phys_reg, FILE *out) {
    const char *name = BE(c)->core.get_hw_reg_name(phys_reg);
    fprintf(out, "\ttestq\t%%%s, %%%s\n", name, name);
}

static void x86_emit_cmp_regs_asm(ZeroCCCompiler *c, int phys_reg1, int phys_reg2, FILE *out) {
    const char *r1 = BE(c)->core.get_hw_reg_name(phys_reg1);
    const char *r2 = BE(c)->core.get_hw_reg_name(phys_reg2);
    fprintf(out, "\tcmpq\t%%%s, %%%s\n", r2, r1);
}

/* Initialize x86-64 assembly emission functions in backend */
void x86_init_asm_emission(ZeroCCISABackend *be) {
    be->core.emit_prologue_asm = x86_emit_prologue_asm;
    be->core.emit_epilogue_asm = x86_emit_epilogue_asm;
    be->core.emit_stack_guard_init_asm = x86_emit_stack_guard_init_asm;
    be->core.emit_stack_guard_check_asm = x86_emit_stack_guard_check_asm;
    be->core.get_hw_reg_name = x86_get_hw_reg_name;
    be->core.get_vec_reg_name = x86_get_vec_reg_name;
    be->core.emit_load_sized_asm = x86_emit_load_sized_asm;
    be->core.emit_store_sized_asm = x86_emit_store_sized_asm;
    be->core.emit_test_zero_asm = x86_emit_test_zero_asm;
    be->core.emit_cmp_regs_asm = x86_emit_cmp_regs_asm;

    be->core.emit_mov_imm_asm = x86_emit_mov_imm_asm;
    be->core.emit_mov_reg_asm = x86_emit_mov_reg_asm;
    be->core.emit_syscall_asm = x86_emit_syscall_asm;
    be->core.emit_clone_asm = x86_emit_clone_asm;
    be->core.emit_inline_asm_asm = x86_emit_inline_asm_asm;
    be->core.emit_load_asm = x86_emit_load_asm;
    be->core.emit_store_asm = x86_emit_store_asm;
    be->core.emit_add_asm = x86_emit_add_asm;
    be->core.emit_sub_asm = x86_emit_sub_asm;
    be->core.emit_mul_asm = x86_emit_mul_asm;
    be->core.emit_div_asm = x86_emit_div_asm;
    be->core.emit_mod_asm = x86_emit_mod_asm;
    be->core.emit_and_asm = x86_emit_and_asm;
    be->core.emit_or_asm = x86_emit_or_asm;
    be->core.emit_xor_asm = x86_emit_xor_asm;
    be->core.emit_shl_asm = x86_emit_shl_asm;
    be->core.emit_shr_asm = x86_emit_shr_asm;
    be->core.emit_sar_asm = x86_emit_sar_asm;
    be->core.emit_extend_asm = x86_emit_extend_asm;
    be->core.emit_cmp_asm = x86_emit_cmp_asm;
    be->core.emit_cond_set_asm = x86_emit_cond_set_asm;
    be->core.emit_neg_asm = x86_emit_neg_asm;
    be->core.emit_add_imm_asm = x86_emit_add_imm_asm;
    be->core.emit_sub_imm_asm = x86_emit_sub_imm_asm;
    be->core.emit_inc_asm = x86_emit_inc_asm;
    be->core.emit_dec_asm = x86_emit_dec_asm;
    be->core.emit_not_asm = x86_emit_not_asm;
    be->int128->emit_add128_asm = x86_emit_add128_asm;
    be->int128->emit_sub128_asm = x86_emit_sub128_asm;
    be->int128->emit_mul128_asm = x86_emit_mul128_asm;
    be->int128->emit_mul128_spilled_asm = x86_emit_mul128_spilled_asm;
    be->int128->emit_mul128_mixed_asm = x86_emit_mul128_mixed_asm;
    be->int128->emit_bin128_sp_asm = x86_emit_bin128_sp_asm;
    be->int128->emit_and128_asm = x86_emit_and128_asm;
    be->int128->emit_or128_asm = x86_emit_or128_asm;
    be->int128->emit_xor128_asm = x86_emit_xor128_asm;
    be->int128->emit_not128_asm = x86_emit_not128_asm;
    be->int128->emit_neg128_asm = x86_emit_neg128_asm;
    be->simd128->emit_mov128_asm = x86_emit_mov128_asm;
    be->simd128->emit_mov128_imm_asm = x86_emit_mov128_imm_asm;
    be->int128->emit_load128_asm = x86_emit_load128_asm;
    be->int128->emit_store128_asm = x86_emit_store128_asm;
    be->simd128->emit_zext64_128_asm = x86_emit_zext64_128_asm;
    be->simd128->emit_sext64_128_asm = x86_emit_sext64_128_asm;
    be->int128->emit_trunc128_64_asm = x86_emit_trunc128_64_asm;
    be->core.emit_lea_asm = x86_emit_lea_asm;
    be->core.emit_deref_asm = x86_emit_deref_asm;
    be->core.emit_call_asm = x86_emit_call_asm;
    be->core.emit_ret_asm = x86_emit_ret_asm;
    be->core.emit_label_asm = x86_emit_label_asm;
    be->core.emit_jmp_asm = x86_emit_jmp_asm;
    be->core.emit_jeq_asm = x86_emit_jeq_asm;
    be->core.emit_jne_asm = x86_emit_jne_asm;
    be->core.emit_jlt_asm = x86_emit_jlt_asm;
    be->core.emit_jle_asm = x86_emit_jle_asm;
    be->core.emit_jgt_asm = x86_emit_jgt_asm;
    be->core.emit_jge_asm = x86_emit_jge_asm;
    be->core.emit_load_fp_asm = x86_emit_load_fp_asm;
    be->core.emit_store_fp_asm = x86_emit_store_fp_asm;
    be->core.emit_fp_add_asm = x86_emit_fp_add_asm;
    be->core.emit_fp_sub_asm = x86_emit_fp_sub_asm;
    be->core.emit_fp_mul_asm = x86_emit_fp_mul_asm;
    be->core.emit_fp_div_asm = x86_emit_fp_div_asm;
    be->core.emit_fp_cmp_asm = x86_emit_fp_cmp_asm;
    be->core.emit_fp_mov_asm = x86_emit_fp_mov_asm;
    be->core.emit_fp_cvtsf_asm = x86_emit_fp_cvtsf_asm;
    be->core.emit_fp_cvtsi_asm = x86_emit_fp_cvtsi_asm;
    be->core.emit_vla_alloc_asm = x86_emit_vla_alloc_asm;
    be->core.emit_param_save_int_asm = x86_emit_param_save_int_asm;
    be->core.emit_param_save_fp_asm = x86_emit_param_save_fp_asm;
    be->core.emit_variadic_spill_asm = x86_emit_variadic_spill_asm;

    /* Vector instruction emission (SSE2) */
    be->simd128->emit_vload_asm = x86_emit_vload_asm;
    be->simd128->emit_vstore_asm = x86_emit_vstore_asm;
    be->simd128->emit_vaddss_asm = x86_emit_vaddss_asm;
    be->simd128->emit_vsubss_asm = x86_emit_vsubss_asm;
    be->simd128->emit_vmulss_asm = x86_emit_vmulss_asm;
    be->simd128->emit_vdivss_asm = x86_emit_vdivss_asm;
    be->simd128->emit_vaddps_asm = x86_emit_vaddps_asm;
    be->simd128->emit_vsubps_asm = x86_emit_vsubps_asm;
    be->simd128->emit_vmulps_asm = x86_emit_vmulps_asm;
    be->simd128->emit_vdivps_asm = x86_emit_vdivps_asm;
    be->simd128->emit_vaddsd_asm = x86_emit_vaddsd_asm;
    be->simd128->emit_vsubsd_asm = x86_emit_vsubsd_asm;
    be->simd128->emit_vmulsd_asm = x86_emit_vmulsd_asm;
    be->simd128->emit_vdivsd_asm = x86_emit_vdivsd_asm;
    be->simd128->emit_vaddpd_asm = x86_emit_vaddpd_asm;
    be->simd128->emit_vsubpd_asm = x86_emit_vsubpd_asm;
    be->simd128->emit_vmulpd_asm = x86_emit_vmulpd_asm;
    be->simd128->emit_vdivpd_asm = x86_emit_vdivpd_asm;
    be->simd128->emit_vmovss_asm = x86_emit_vmovss_asm;
    be->simd128->emit_vmovsd_asm = x86_emit_vmovsd_asm;
    be->simd128->emit_vmovaps_asm = x86_emit_vmovaps_asm;
    be->simd128->emit_vmovapd_asm = x86_emit_vmovapd_asm;
    be->simd128->emit_vandps_asm = x86_emit_vandps_asm;
    be->simd128->emit_vorps_asm = x86_emit_vorps_asm;
    be->simd128->emit_vxorps_asm = x86_emit_vxorps_asm;
    be->rvv->emit_vshufps_asm = x86_emit_vshufps_asm;
    be->rvv->emit_vcvt_si2ss_asm = x86_emit_vcvt_si2ss_asm;
    be->rvv->emit_vcvt_ss2si_asm = x86_emit_vcvt_ss2si_asm;
    be->simd128->emit_cvtss2sd_asm = x86_emit_cvtss2sd_asm;
    be->simd128->emit_cvtsd2ss_asm = x86_emit_cvtsd2ss_asm;
    be->core.emit_fp_cvth2d_asm = x86_emit_fp_cvth2d_asm;
    be->core.emit_fp_cvtd2h_asm = x86_emit_fp_cvtd2h_asm;
    be->simd128->emit_vcmpss_asm = x86_emit_vcmpss_asm;
    be->simd128->emit_vcmpsd_asm = x86_emit_vcmpsd_asm;
    be->simd128->emit_vpaddb_asm = x86_emit_vpaddb_asm;
    be->simd128->emit_vpsubb_asm = x86_emit_vpsubb_asm;
    be->simd128->emit_vpaddw_asm = x86_emit_vpaddw_asm;
    be->simd128->emit_vpsubw_asm = x86_emit_vpsubw_asm;
    be->simd128->emit_vpmullw_asm = x86_emit_vpmullw_asm;
    be->simd128->emit_vpaddd_asm = x86_emit_vpaddd_asm;
    be->simd128->emit_vpsubd_asm = x86_emit_vpsubd_asm;
    be->simd128->emit_vpmulld_asm = x86_emit_vpmulld_asm;
    be->simd128->emit_v128_hadd_asm = x86_emit_v128_hadd_asm;
    be->simd128->emit_v128_hmin_asm = x86_emit_v128_hmin_asm;
    be->simd128->emit_v128_hmax_asm = x86_emit_v128_hmax_asm;
    be->simd128->emit_v128_load_strided_asm = x86_emit_v128_load_strided_asm;
    be->simd128->emit_v128_store_strided_asm = x86_emit_v128_store_strided_asm;
    be->simd128->emit_v128_gather_asm = x86_emit_v128_gather_asm;
    be->simd128->emit_v128_scatter_asm = x86_emit_v128_scatter_asm;
    be->simd128->emit_v128_cmp_asm = x86_emit_v128_cmp_asm;
    be->simd128->emit_v128_select_asm = x86_emit_v128_select_asm;
}
