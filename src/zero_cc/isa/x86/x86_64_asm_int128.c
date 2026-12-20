/* x86-64 text (GAS) emitters for GNU __int128 and GNU inline asm, split out of x86_64_asm.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/asm_named_slot.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"


/* =========================================================================
 * GNU __int128 (Sprint 109): 128-bit ops, GAS text forms. Mirrors the raw
 * emitters in x86_64.c (same carry/borrow chains, rax/rdx mul scratch).
 * ========================================================================= */
void x86_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\taddq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\tadcq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
void x86_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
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
void x86_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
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
void x86_emit_mul128_spilled_asm(ZeroCCCompiler *c,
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
void x86_emit_bin128_sp_asm(ZeroCCCompiler *c, int op, int a_mem,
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
void x86_emit_mul128_mixed_asm(ZeroCCCompiler *c,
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
void x86_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\tandq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\tandq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
void x86_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\torq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\torq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
void x86_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    if (dlo != alo) fprintf(out, "\tmovq\t%%%s,%%%s\n", alo_n, dlo_n);
    fprintf(out, "\txorq\t%%%s,%%%s\n", blo_n, dlo_n);
    if (dhi != ahi) fprintf(out, "\tmovq\t%%%s,%%%s\n", ahi_n, dhi_n);
    fprintf(out, "\txorq\t%%%s,%%%s\n", bhi_n, dhi_n);
}
void x86_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    fprintf(out, "\tnotq\t%%%s\n", dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
    fprintf(out, "\tnotq\t%%%s\n", dhi_n);
}
/* -x = ~x + 1: CF after `not`+`add $1` is (x.lo==0), carried into the high
 * half with `adcq $0` (mirrors x86_emit_neg128). */
void x86_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    fprintf(out, "\tnotq\t%%%s\n", dlo_n);
    fprintf(out, "\taddq\t$1,%%%s\n", dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
    fprintf(out, "\tnotq\t%%%s\n", dhi_n);
    fprintf(out, "\tadcq\t$0,%%%s\n", dhi_n);
}
void x86_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmovq\t%%%s,%%%s\n", slo_n, dlo_n);
    if (dhi != shi) fprintf(out, "\tmovq\t%%%s,%%%s\n", shi_n, dhi_n);
}
void x86_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    fprintf(out, "\tmovq\t$%ld,%%%s\n", (long)imm, dlo_n);
    fprintf(out, "\tmovq\t$0,%%%s\n", dhi_n);
}
void x86_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out) {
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
void x86_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out) {
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *base_n = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", slo_n, offset, base_n);
    fprintf(out, "\tmovq\t%%%s,%d(%%%s)\n", shi_n, offset + 8, base_n);
}
void x86_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dlo_n);
    fprintf(out, "\tmovq\t$0,%%%s\n", dhi_n);
}
void x86_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dlo_n);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_n, dhi_n);
    fprintf(out, "\tsarq\t$63,%%%s\n", dhi_n);
}
void x86_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out) {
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
const char *x86_asm_operand_reg_name(int phys, int width) {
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

const char *x86_asm_mov_suffix(int width) {
    switch (width) {
        case 8:  return "b";
        case 16: return "w";
        case 32: return "l";
        default: return "q";
    }
}

void x86_filter_dialect(const char *in, char *out, size_t out_cap) {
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

void x86_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out) {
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
            int width = 0;
            int named_slot = zc_asm_decode_named_slot(&p, &width);
            if (named_slot >= 0 || (*p >= '0' && *p <= '9')) {
                int n = named_slot;
                if (n < 0) {
                    n = *p++ - '0';
                    if (*p == 'a') { p++; }                       /* alternate: same form in Phase 1 */
                    else if (*p == 'q') { p++; width = 64; }
                    else if (*p == 'l') { p++; width = 32; }
                    else if (*p == 'w') { p++; width = 16; }
                    else if (*p == 'b' || *p == 'c') { p++; width = 8; }
                }
                if (n >= aa->op_count) {
                    if (named_slot >= 0) {
                        fprintf(out, "%%bad");
                        continue;
                    }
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
