/*
 * x86-64 Assembly Emitter
 * ISA-specific assembly emission for GNU Assembler (GAS) syntax
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/x86/x86_ms_xmm.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"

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
const char *x86_get_vec_reg_name(int vec_reg_idx) {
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
const char *x86_get_ymm_reg_name(int vec_reg_idx) {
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
const char *x86_get_zmm_reg_name(int vec_reg_idx) {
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
    FILE *out = c->asm_st.out;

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

        zc_ms_xmm_save_asm(c, out);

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

    zc_ms_xmm_save_asm(c, out);

    /* Sprint 99: SP snapshot for nonlocal-goto pair marshalling (FP mode:
     * raw rbp-relative offsets). */
    if (c->lowering.sp_snap_off > 0) {
        fprintf(out, "\tmovq\t%%rsp, -%d(%%rbp)\n", (int)c->lowering.sp_snap_off);
    }
}

/* Epilogue: restore callee-saved, leave, ret */
static void x86_emit_epilogue_asm(ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out;
    /* vzeroupper would clear the upper lanes of a YMM/ZMM return value
     * (SysV: __m256 returns in ymm0, __m512 in zmm0), so skip it then. */
    bool wide_ret = false;
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        const ZeroCCType *rt = &c->syms.functions[c->lowering.current_func_idx].return_type;
        wide_ret = zero_cc_abi_vec256_in_ymm_cur(c, rt) || zero_cc_abi_vec512_in_zmm_cur(c, rt);
    }
    if (c->lowering.fn_dirty_upper && !wide_ret) {
        fprintf(out, "\tvzeroupper\n");
    }
    if (c->lowering.is_frameless) {
        fprintf(out, "\tret\n");
        return;
    }
    zc_ms_xmm_restore_asm(c, out);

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

/* SEXT/ZEXT (in-place width extension, dst == src physical register).
 * Mirrors the binary emitter's encodings (see x86_emit_extend). */
const char *x86_reg8_name(int r) {
    static const char *names[] = {"al","cl","dl","bl","spl","bpl","sil","dil",
                                  "r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b"};
    return (r >= 0 && r < 16) ? names[r] : "al";
}
const char *x86_reg16_name(int r) {
    static const char *names[] = {"ax","cx","dx","bx","sp","bp","si","di",
                                  "r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w"};
    return (r >= 0 && r < 16) ? names[r] : "ax";
}
const char *x86_reg32_name(int r) {
    static const char *names[] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi",
                                  "r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    return (r >= 0 && r < 16) ? names[r] : "eax";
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

/* RET */
static void x86_emit_ret_asm(ZeroCCCompiler *, FILE *out) {
    fprintf(out, "\tret\n");
}

/* LABEL */
static void x86_emit_label_asm(ZeroCCCompiler *, const char *label, FILE *out) {
    fprintf(out, "%s:\n", label);
}

/* =========================================================================
 * Vector Instruction Emission (SSE2)
 * ========================================================================= */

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
    be->core.emit_alu_imm_asm = x86_emit_alu_imm_asm;
    be->core.emit_cmp_imm_asm = x86_emit_cmp_imm_asm;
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
    be->simd128->emit_v128_load_widen_asm = x86_emit_v128_load_widen_asm;
    be->simd128->emit_v128_store_narrow_asm = x86_emit_v128_store_narrow_asm;
    be->simd128->emit_v128_gather_asm = x86_emit_v128_gather_asm;
    be->simd128->emit_v128_scatter_asm = x86_emit_v128_scatter_asm;
    be->simd128->emit_v128_cmp_asm = x86_emit_v128_cmp_asm;
    be->simd128->emit_v128_mulhi_asm = x86_emit_v128_mulhi_asm;
    be->simd128->emit_v128_shr_imm_asm = x86_emit_v128_shr_imm_asm;
    be->simd128->emit_v128_select_asm = x86_emit_v128_select_asm;
}

void x86_emit_movl_indexed_asm(ZeroCCCompiler *c, int reg, int base, int index,
                                bool store, FILE *out) {
    static const char *const r32[] = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
    };
    const char *b = BE(c)->core.get_hw_reg_name(base), *i = BE(c)->core.get_hw_reg_name(index);
    if (store) fprintf(out, "\tmovl\t%%%s,(%%%s,%%%s,4)\n", r32[reg], b, i);
    else fprintf(out, "\tmovl\t(%%%s,%%%s,4),%%%s\n", b, i, r32[reg]);
}
