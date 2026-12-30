/* RISC-V text (GAS) emitters for RVV and 128-bit vector helpers, split out of riscv_asm.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/isa/riscv/riscv_internal.h"

/* =========================================================================
 * Vector Instruction Emission (RVV)
 * ========================================================================= */

/* Vector load - vle32.v */
void riscv_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *addr_name = base_name;
    if (offset != 0) {
        if (offset >= -2048 && offset <= 2047) {
            fprintf(out, "\taddi\tt5, %s, %d\n", base_name, (int)offset);
        } else {
            fprintf(out, "\tli\tt5, %d\n", (int)offset);
            fprintf(out, "\tadd\tt5, %s, t5\n", base_name);
        }
        addr_name = "t5";
    }
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvle32.v\t%s, (%s)\n", dst_name, addr_name);
}

/* Vector store - vse32.v */
void riscv_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *addr_name = base_name;
    if (offset != 0) {
        if (offset >= -2048 && offset <= 2047) {
            fprintf(out, "\taddi\tt5, %s, %d\n", base_name, (int)offset);
        } else {
            fprintf(out, "\tli\tt5, %d\n", (int)offset);
            fprintf(out, "\tadd\tt5, %s, t5\n", base_name);
        }
        addr_name = "t5";
    }
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvse32.v\t%s, (%s)\n", src_name, addr_name);
}

/* Vector scalar single add - fadd.s */
void riscv_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfadd.s\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar single sub - fsub.s */
void riscv_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfsub.s\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar single mul - fmul.s */
void riscv_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfmul.s\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar single div - fdiv.s */
void riscv_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfdiv.s\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed add - vfadd.vv */
void riscv_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvfadd.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed sub - vfsub.vv */
void riscv_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvfsub.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed mul - vfmul.vv */
void riscv_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvfmul.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed div - vfdiv.vv */
void riscv_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvfdiv.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double add - fadd.d */
void riscv_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfadd.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double sub - fsub.d */
void riscv_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfsub.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double mul - fmul.d */
void riscv_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfmul.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double div - fdiv.d */
void riscv_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfdiv.d\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed double add - vfadd.vv (double) */
void riscv_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
    fprintf(out, "\tvfadd.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed double sub - vfsub.vv (double) */
void riscv_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
    fprintf(out, "\tvfsub.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed double mul - vfmul.vv (double) */
void riscv_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
    fprintf(out, "\tvfmul.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed double div - vfdiv.vv (double) */
void riscv_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
    fprintf(out, "\tvfdiv.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int add - vadd.vv */
void riscv_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 16, e8, m1, ta, ma\n");
    fprintf(out, "\tvadd.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int sub - vsub.vv */
void riscv_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 16, e8, m1, ta, ma\n");
    fprintf(out, "\tvsub.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int add - vadd.vv */
void riscv_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 8, e16, m1, ta, ma\n");
    fprintf(out, "\tvadd.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int sub - vsub.vv */
void riscv_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 8, e16, m1, ta, ma\n");
    fprintf(out, "\tvsub.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int mul - vmul.vv */
void riscv_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 8, e16, m1, ta, ma\n");
    fprintf(out, "\tvmul.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int add - vadd.vv */
void riscv_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvadd.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int sub - vsub.vv */
void riscv_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvsub.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int mul - vmul.vv */
void riscv_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvmul.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector move - fmv.s */
void riscv_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src_name = (src >= 0 && src < 32) ? BE(c)->regs->fp_regs[src] : "fa0";
    fprintf(out, "\tfmv.s\t%s, %s\n", dst_name, src_name);
}

/* Vector scalar double move - fmv.d */
void riscv_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src_name = (src >= 0 && src < 32) ? BE(c)->regs->fp_regs[src] : "fa0";
    fprintf(out, "\tfmv.d\t%s, %s\n", dst_name, src_name);
}

/* Vector move packed - vmv.v.v */
void riscv_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvmv.v.v\t%s, %s\n", dst_name, src_name);
}

/* Vector move packed double - vmv.v.v */
void riscv_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
    fprintf(out, "\tvmv.v.v\t%s, %s\n", dst_name, src_name);
}

/* Vector bitwise and - vand.vv */
void riscv_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvand.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise or - vor.vv */
void riscv_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvor.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise xor - vxor.vv */
void riscv_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    /* Sprint 1418: zero idiom zeroes VLMAX lanes (see riscv64_fp.c). */
    if (dst == src1 && dst == src2)
        fprintf(out, "\tvsetvli\tt5, zero, e32, m1, ta, ma\n");
    else
        fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvxor.vv\t%s, %s, %s\n", dst_name, src1_name, src2_name);
    if (dst == src1 && dst == src2)
        fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
}

/* Vector shuffle - Not directly supported in RVV, use vmv.v.v */
void riscv_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int, int src2, int imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\t# RVV shuffle (imm=%d): %s <- %s\n", imm, dst_name, src2_name);
    fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    fprintf(out, "\tvmv.v.v\t%s, %s\n", dst_name, src2_name);
}

/* Convert scalar int to scalar single - fcvt.s.w */
void riscv_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tfcvt.s.w\t%s, %s\n", dst_name, src_name);
}

/* Convert scalar single to scalar int - fcvt.w.s */
void riscv_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = (src >= 0 && src < 32) ? BE(c)->regs->fp_regs[src] : "fa0";
    fprintf(out, "\tfcvt.w.s\t%s, %s\n", dst_name, src_name);
}

/* Convert scalar single to scalar double - fcvt.d.s */
void riscv_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src_name = (src >= 0 && src < 32) ? BE(c)->regs->fp_regs[src] : "fa1";
    /* Match the raw scalar widen, including negative canonical NaNs. */
    fprintf(out, "\tfmv.x.w\tt5, %s\n\tfcvt.d.s\t%s, %s\n"
                 "\tbgez\tt5, 1f\n\tfabs.d\t%s, %s\n\tfneg.d\t%s, %s\n1:\n",
            src_name, dst_name, src_name, dst_name, dst_name, dst_name, dst_name);
}

/* Convert scalar double to scalar single - fcvt.s.d */
void riscv_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = (dst >= 0 && dst < 32) ? BE(c)->regs->fp_regs[dst] : "fa0";
    const char *src_name = (src >= 0 && src < 32) ? BE(c)->regs->fp_regs[src] : "fa1";
    fprintf(out, "\tfcvt.s.d\t%s, %s\n", dst_name, src_name);
}

/* Vector compare - feq.s */
void riscv_emit_vcmpss_asm(ZeroCCCompiler *c, int, int src1, int src2, int, FILE *out) {
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfeq.s\tt0, %s, %s\n", src1_name, src2_name);
}

/* Vector scalar double comparison - feq.d */
void riscv_emit_vcmpsd_asm(ZeroCCCompiler *c, int, int src1, int src2, int, FILE *out) {
    const char *src1_name = (src1 >= 0 && src1 < 32) ? BE(c)->regs->fp_regs[src1] : "fa0";
    const char *src2_name = (src2 >= 0 && src2 < 32) ? BE(c)->regs->fp_regs[src2] : "fa1";
    fprintf(out, "\tfeq.d\tt0, %s, %s\n", src1_name, src2_name);
}

/* =========================================================================
 * RISC-V Vector Extension (RVV 1.0 - Sprint 204)
 * ========================================================================= */
void riscv_emit_rvv_vsetivli_default(ZeroCCCompiler *c, int esz, FILE *out) {
    if (c && c->tgt.rvv_dynamic_vl) return;
    if (esz == 0)      fprintf(out, "\tvsetivli\tzero, 16, e8, m1, ta, ma\n");
    else if (esz == 1) fprintf(out, "\tvsetivli\tzero, 8, e16, m1, ta, ma\n");
    else if (esz == 2) fprintf(out, "\tvsetivli\tzero, 4, e32, m1, ta, ma\n");
    else               fprintf(out, "\tvsetivli\tzero, 2, e64, m1, ta, ma\n");
}

void riscv_emit_rvv_vsetvli_asm(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul, FILE *out) {
    if (c) c->tgt.rvv_dynamic_vl = true;
    const char *rd_name = BE(c)->core.get_hw_reg_name(rd);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *e_str = (esz == 0) ? "e8" : (esz == 1) ? "e16" : (esz == 2) ? "e32" : "e64";
    const char *m_str = (lmul == -3) ? "mf8" : (lmul == -2) ? "mf4" : (lmul == -1) ? "mf2" :
                        (lmul == 1) ? "m2" : (lmul == 2) ? "m4" : (lmul == 3) ? "m8" : "m1";
    fprintf(out, "\tvsetvli\t%s, %s, %s, %s, ta, ma\n", rd_name, rs1_name, e_str, m_str);
}

void riscv_emit_rvv_vle_asm(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvle%s.v\t%s, (%s)\n", sz_str, vd_name, rs1_name);
}

void riscv_emit_rvv_vse_asm(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vs3_name = BE(c)->core.get_vec_reg_name(vs3);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvse%s.v\t%s, (%s)\n", sz_str, vs3_name, rs1_name);
}

/* Sprint 680 text twins of the scalable widening load / narrowing
 * store: ratio-preserving vsetvli zero,zero keeps vl (see raw twin). */
void riscv_emit_rvv_vle_widen_asm(ZeroCCCompiler *c, int vd, int rs1, int esz_sign, FILE *out) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    if (esz == 4) {
        /* Sprint 693 FP mix text twin (Zvfhmin; assembling needs
         * -march=...+zvfhmin). Ratio-preserving e64/m1 <-> e32/mf2. */
        fprintf(out, "\tvsetvli\tzero, zero, e32, mf2, ta, ma\n");
        fprintf(out, "\tvle32.v\tv31, (%s)\n", rs1_name);
        fprintf(out, "\tvfwcvt.f.f.v\t%s, v31\n", vd_name);
        fprintf(out, "\tvsetvli\tzero, zero, e64, m1, ta, ma\n");
    } else if (esz == 2) {
        fprintf(out, "\tvsetvli\tzero, zero, e16, mf2, ta, ma\n");
        fprintf(out, "\tvle16.v\tv31, (%s)\n", rs1_name);
        fprintf(out, "\tvsetvli\tzero, zero, e32, m1, ta, ma\n");
        fprintf(out, "\t%s.vf2\t%s, v31\n", sign ? "vsext" : "vzext", vd_name);
    } else {
        fprintf(out, "\tvsetvli\tzero, zero, e8, mf4, ta, ma\n");
        fprintf(out, "\tvle8.v\tv31, (%s)\n", rs1_name);
        fprintf(out, "\tvsetvli\tzero, zero, e32, m1, ta, ma\n");
        fprintf(out, "\t%s.vf4\t%s, v31\n", sign ? "vsext" : "vzext", vd_name);
    }
}

void riscv_emit_rvv_vse_narrow_asm(ZeroCCCompiler *c, int vs3, int rs1, int esz_in, FILE *out) {
    int esz = esz_in & 0xFF;
    const char *vs3_name = BE(c)->core.get_vec_reg_name(vs3);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    if (esz == 4) {
        /* Sprint 693 FP mix text twin (Zvfhmin). */
        fprintf(out, "\tvsetvli\tzero, zero, e32, mf2, ta, ma\n");
        fprintf(out, "\tvfncvt.f.f.w\tv31, %s\n", vs3_name);
        fprintf(out, "\tvse32.v\tv31, (%s)\n", rs1_name);
        fprintf(out, "\tvsetvli\tzero, zero, e64, m1, ta, ma\n");
        return;
    }
    fprintf(out, "\tvor.vv\tv16, %s, %s\n", vs3_name, vs3_name);
    fprintf(out, "\tvsetvli\tzero, zero, e16, mf2, ta, ma\n");
    fprintf(out, "\tvnsrl.wi\tv31, v16, 0\n");
    if (esz == 2) {
        fprintf(out, "\tvse16.v\tv31, (%s)\n", rs1_name);
    } else {
        fprintf(out, "\tvsetvli\tzero, zero, e8, mf4, ta, ma\n");
        fprintf(out, "\tvnsrl.wi\tv16, v31, 0\n");
        fprintf(out, "\tvse8.v\tv16, (%s)\n", rs1_name);
    }
    fprintf(out, "\tvsetvli\tzero, zero, e32, m1, ta, ma\n");
}

void riscv_emit_rvv_vlse_asm(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *rs2_name = BE(c)->core.get_hw_reg_name(rs2);
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvlse%s.v\t%s, (%s), %s\n", sz_str, vd_name, rs1_name, rs2_name);
}

void riscv_emit_rvv_vsse_asm(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vs3_name = BE(c)->core.get_vec_reg_name(vs3);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *rs2_name = BE(c)->core.get_hw_reg_name(rs2);
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvsse%s.v\t%s, (%s), %s\n", sz_str, vs3_name, rs1_name, rs2_name);
}

/* Sprint 1418: esz bit 4 marks element indices to scale to byte
 * offsets (see riscv64_rvv_index_reg in riscv64_vec.c). */
static const char *riscv_rvv_index_name(ZeroCCCompiler *c, int vs2, int esz, FILE *out) {
    if ((esz & 0x10) && (esz & 3)) {
        fprintf(out, "\tvsll.vi\tv31, %s, %d\n",
                BE(c)->core.get_vec_reg_name(vs2), esz & 3);
        return "v31";
    }
    return BE(c)->core.get_vec_reg_name(vs2);
}

void riscv_emit_rvv_vluxei_asm(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz & 3, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *vs2_name = riscv_rvv_index_name(c, vs2, esz, out);
    esz &= 3;
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvluxei%s.v\t%s, (%s), %s\n", sz_str, vd_name, rs1_name, vs2_name);
}

void riscv_emit_rvv_vsuxei_asm(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz & 3, out);
    const char *vs3_name = BE(c)->core.get_vec_reg_name(vs3);
    const char *rs1_name = BE(c)->core.get_hw_reg_name(rs1);
    const char *vs2_name = riscv_rvv_index_name(c, vs2, esz, out);
    esz &= 3;
    const char *sz_str = (esz == 0) ? "8" : (esz == 1) ? "16" : (esz == 2) ? "32" : "64";
    fprintf(out, "\tvsuxei%s.v\t%s, (%s), %s\n", sz_str, vs3_name, rs1_name, vs2_name);
}

void riscv_emit_rvv_vadd_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp) fprintf(out, "\tvfadd.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else       fprintf(out, "\tvadd.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
}

void riscv_emit_rvv_vsub_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp) fprintf(out, "\tvfsub.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else       fprintf(out, "\tvsub.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
}

void riscv_emit_rvv_vmul_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp) fprintf(out, "\tvfmul.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else       fprintf(out, "\tvmul.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
}

void riscv_emit_rvv_vdiv_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp == 1) fprintf(out, "\tvfdiv.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else if (is_fp == 2) fprintf(out, "\tvdivu.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else       fprintf(out, "\tvdiv.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
}


void riscv_emit_rvv_vrem_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    fprintf(out, "\t%s.vv\t%s, %s, %s\n", is_fp == 2 ? "vremu" : "vrem", vd_name, vs1_name, vs2_name);
}

void riscv_emit_rvv_vand_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    fprintf(out, "\tvand.vv\t%s, %s, %s\n", BE(c)->core.get_vec_reg_name(vd), BE(c)->core.get_vec_reg_name(vs1), BE(c)->core.get_vec_reg_name(vs2));
}

void riscv_emit_rvv_vor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    fprintf(out, "\tvor.vv\t%s, %s, %s\n", BE(c)->core.get_vec_reg_name(vd), BE(c)->core.get_vec_reg_name(vs1), BE(c)->core.get_vec_reg_name(vs2));
}

void riscv_emit_rvv_vxor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    fprintf(out, "\tvxor.vv\t%s, %s, %s\n", BE(c)->core.get_vec_reg_name(vd), BE(c)->core.get_vec_reg_name(vs1), BE(c)->core.get_vec_reg_name(vs2));
}

void riscv_emit_rvv_vcmp_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp) {
        if (cond == 0) fprintf(out, "\tvmfeq.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
        else           fprintf(out, "\tvmflt.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    } else {
        if (cond == 0) fprintf(out, "\tvmseq.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
        else           fprintf(out, "\tvmslt.vv\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    }
}

void riscv_emit_rvv_vredsum_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *vd_name = BE(c)->core.get_vec_reg_name(vd);
    const char *vs1_name = BE(c)->core.get_vec_reg_name(vs1);
    const char *vs2_name = BE(c)->core.get_vec_reg_name(vs2);
    if (is_fp) fprintf(out, "\tvfredusum.vs\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
    else       fprintf(out, "\tvredsum.vs\t%s, %s, %s\n", vd_name, vs1_name, vs2_name);
}

void riscv_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
    if (esz & 0x10) {
        /* Sprint 1418: scalable accumulator (imm bit 4): reduce every
         * VLMAX lane, not the ambient tail vl (see
         * riscv64_emit_v128_hadd). */
        esz &= 3;
        fprintf(out, "\tvsetvli\tt5, zero, e%d, m1, ta, ma\n", 8 << esz);
    } else {
        riscv_emit_rvv_vsetivli_default(c, esz, out);
    }
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    /* Seed lane 0 is added to the sum: seed with zeroed v31, not src
     * itself, or lane 0 counts twice (Sprint 564). v16/v31 are reserved
     * emitter scratch (target_traits reserved_vec_mask). */
    fprintf(out, "\tvxor.vv\tv31, v31, v31\n");
    if (is_fp) {
        const char *dst_name = (dst >= 0 && dst < BE(c)->regs->num_fp_regs) ? BE(c)->regs->fp_regs[dst] : "fa0";
        fprintf(out, "\tvfredusum.vs\tv16, %s, v31\n", src_name);
        fprintf(out, "\tvfmv.f.s\t%s, v16\n", dst_name);
        if (esz == 2) {
            fprintf(out, "\tfcvt.d.s\t%s, %s\n", dst_name, dst_name);
        }
    } else {
        const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
        fprintf(out, "\tvredsum.vs\tv16, %s, v31\n", src_name);
        fprintf(out, "\tvmv.x.s\t%s, v16\n", dst_name);
    }
}

/* Sprint 1418: esz is bytes (1/2/4/8); map to the esz code so
 * byte/short strided accesses use vlse8/vlse16, not e32 lanes
 * (see riscv64_emit_v128_load_strided). */
static int riscv_v128_strided_esz_code(int esz) {
    return esz == 1 ? 0 : esz == 2 ? 1 : esz == 8 ? 3 : 2;
}

void riscv_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out) {
    int code = riscv_v128_strided_esz_code(esz);
    riscv_emit_rvv_vsetivli_default(c, code, out);
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tli\tt5, %d\n", stride);
    fprintf(out, "\tvlse%d.v\t%s, (%s), t5\n", 8 << code, dst_name, base_name);
}

void riscv_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out) {
    int code = riscv_v128_strided_esz_code(esz);
    riscv_emit_rvv_vsetivli_default(c, code, out);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tli\tt5, %d\n", stride);
    fprintf(out, "\tvsse%d.v\t%s, (%s), t5\n", 8 << code, src_name, base_name);
}


void riscv_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) {
        fprintf(out, "\tvsetivli\tzero, 2, e32, mf2, ta, ma\n");
        if (stride != 4) {
            fprintf(out, "\tli\tt5, %d\n", stride);
            fprintf(out, "\tvlse32.v\tv31, (%s), t5\n", base_name);
        } else {
            fprintf(out, "\tvle32.v\tv31, (%s)\n", base_name);
        }
        fprintf(out, "\tvfwcvt.f.f.v\t%s, v31\n", dst_name);
        riscv_emit_rvv_vsetivli_default(c, 2, out);
        return;
    }
    if (esz == 2) {
        fprintf(out, "\tvsetivli\tzero, 4, e16, m1, ta, ma\n");
        if (stride != esz) {
            fprintf(out, "\tli\tt5, %d\n", stride);
            fprintf(out, "\tvlse16.v\tv31, (%s), t5\n", base_name);
        } else {
            fprintf(out, "\tvle16.v\tv31, (%s)\n", base_name);
        }
        riscv_emit_rvv_vsetivli_default(c, 2, out);
        fprintf(out, "\t%s.vf2\t%s, v31\n", sign ? "vsext" : "vzext", dst_name);
    } else {
        fprintf(out, "\tvsetivli\tzero, 4, e8, m1, ta, ma\n");
        if (stride != esz) {
            fprintf(out, "\tli\tt5, %d\n", stride);
            fprintf(out, "\tvlse8.v\tv31, (%s), t5\n", base_name);
        } else {
            fprintf(out, "\tvle8.v\tv31, (%s)\n", base_name);
        }
        riscv_emit_rvv_vsetivli_default(c, 2, out);
        fprintf(out, "\t%s.vf4\t%s, v31\n", sign ? "vsext" : "vzext", dst_name);
    }
    riscv_emit_rvv_vsetivli_default(c, 2, out);
}

void riscv_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz_in, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_in & 0xFF;
    if (esz == 4) {
        fprintf(out, "\tvsetivli\tzero, 2, e32, mf2, ta, ma\n");
        fprintf(out, "\tvfncvt.f.f.w\tv31, %s\n", src_name);
        if (stride != 4) {
            fprintf(out, "\tli\tt5, %d\n", stride);
            fprintf(out, "\tvsse32.v\tv31, (%s), t5\n", base_name);
        } else {
            fprintf(out, "\tvse32.v\tv31, (%s)\n", base_name);
        }
        riscv_emit_rvv_vsetivli_default(c, 2, out);
        return;
    }
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    for (int lane = 0; lane < 4; lane++) {
        if (lane > 0) {
            fprintf(out, "\tvslidedown.vi\tv31, %s, %d\n", src_name, lane);
            fprintf(out, "\tvmv.x.s\tt5, v31\n");
        } else {
            fprintf(out, "\tvmv.x.s\tt5, %s\n", src_name);
        }
        fprintf(out, "\t%s\tt5, %d(%s)\n", esz == 2 ? "sh" : "sb", lane * stride, base_name);
    }
}

void riscv_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out) {
    /* OP_V128_GATHER indices are element indices (Sprint 1418). */
    int rvv_esz = ((esz == 8) ? 3 : 2) | 0x10;
    riscv_emit_rvv_vluxei_asm(c, dst, base, idx, rvv_esz, out);
}

void riscv_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out) {
    int rvv_esz = ((esz == 8) ? 3 : 2) | 0x10;
    riscv_emit_rvv_vsuxei_asm(c, src, base, idx, rvv_esz, out);
}

void riscv_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out) {
    (void)esz;
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *true_name = BE(c)->core.get_vec_reg_name(src_true);
    const char *false_name = BE(c)->core.get_vec_reg_name(src_false);
    const char *mask_name = BE(c)->core.get_vec_reg_name(mask);
    const char *scratch_name = BE(c)->core.get_vec_reg_name(31);
    fprintf(out, "\tvand.vv\t%s, %s, %s\n", dst_name, true_name, mask_name);
    fprintf(out, "\tvnot.v\t%s, %s\n", scratch_name, mask_name);
    fprintf(out, "\tvand.vv\t%s, %s, %s\n", scratch_name, false_name, scratch_name);
    fprintf(out, "\tvor.vv\t%s, %s, %s\n", dst_name, dst_name, scratch_name);
}

void riscv_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out) {
    /* Mirror of riscv64_emit_v128_cmp (Sprint 569): CC_* cond into the
     * v0 mask, expanded to an all-ones lane mask. */
    int rvv_esz = (esz == 8 || esz == 3) ? 3 : 2;
    int first = src1, second = src2;
    const char *op;
    if (is_fp) {
        switch (cond) {
            case CC_EQ: op = "vmfeq.vv"; break;
            case CC_NE: op = "vmfne.vv"; break;
            case CC_GT: case CC_FLT_GT: op = "vmflt.vv"; first = src2; second = src1; break;
            case CC_GE: case CC_FLT_GE: op = "vmfle.vv"; first = src2; second = src1; break;
            case CC_LE: case CC_FLT_LE: op = "vmfle.vv"; break;
            default: op = "vmflt.vv"; break;
        }
    } else {
        switch (cond) {
            case CC_EQ: op = "vmseq.vv"; break;
            case CC_NE: op = "vmsne.vv"; break;
            case CC_GT: op = "vmslt.vv"; first = src2; second = src1; break;
            case CC_GE: op = "vmsle.vv"; first = src2; second = src1; break;
            case CC_LE: op = "vmsle.vv"; break;
            case CC_FLT_GT: op = "vmsltu.vv"; first = src2; second = src1; break;
            case CC_FLT_GE: op = "vmsleu.vv"; first = src2; second = src1; break;
            case CC_FLT_LT: op = "vmsltu.vv"; break;
            case CC_FLT_LE: op = "vmsleu.vv"; break;
            default: op = "vmslt.vv"; break;
        }
    }
    riscv_emit_rvv_vsetivli_default(c, rvv_esz, out);
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    fprintf(out, "\t%s\tv0, %s, %s\n", op,
            BE(c)->core.get_vec_reg_name(first), BE(c)->core.get_vec_reg_name(second));
    fprintf(out, "\tvmv.v.i\t%s, 0\n", dst_name);
    fprintf(out, "\tvmv.v.i\tv16, 1\n");
    fprintf(out, "\tvadd.vv\t%s, %s, v16, v0.t\n", dst_name, dst_name);
    fprintf(out, "\tvneg.v\t%s, %s\n", dst_name, dst_name);
}

void riscv_emit_rvv_vmv_v_x_asm(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    fprintf(out, "\tvmv.v.x\t%s, %s\n", BE(c)->core.get_vec_reg_name(vd), BE(c)->core.get_hw_reg_name(rs1));
}

void riscv_emit_rvv_vfmv_v_f_asm(ZeroCCCompiler *c, int vd, int fs1, int esz, FILE *out) {
    const char *fname = (fs1 >= 0 && fs1 < BE(c)->regs->num_fp_regs) ? BE(c)->regs->fp_regs[fs1] : "fa0";
    if (esz == 2) {
        fprintf(out, "\tfcvt.s.d\tfa5, %s\n", fname);
        fname = "fa5";
    }
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    fprintf(out, "\tvfmv.v.f\t%s, %s\n", BE(c)->core.get_vec_reg_name(vd), fname);
}

void riscv_emit_rvv_vmv_x_s_asm(ZeroCCCompiler *c, int rd, int vs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    fprintf(out, "\tvmv.x.s\t%s, %s\n", BE(c)->core.get_hw_reg_name(rd), BE(c)->core.get_vec_reg_name(vs2));
}

void riscv_emit_rvv_vfmv_f_s_asm(ZeroCCCompiler *c, int fd, int vs2, int esz, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, esz, out);
    const char *fname = (fd >= 0 && fd < BE(c)->regs->num_fp_regs) ? BE(c)->regs->fp_regs[fd] : "fa0";
    fprintf(out, "\tvfmv.f.s\t%s, %s\n", fname, BE(c)->core.get_vec_reg_name(vs2));
    if (esz == 2) {
        fprintf(out, "\tfcvt.d.s\t%s, %s\n", fname, fname);
    }
}


/* Sprint 657: text twins of riscv64_emit_v128_mulhi / _shr_imm. */
void riscv_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    fprintf(out, "\t%s\t%s, %s, %s\n", is_unsigned ? "vmulhu.vv" : "vmulh.vv",
            BE(c)->core.get_vec_reg_name(dst), BE(c)->core.get_vec_reg_name(src1),
            BE(c)->core.get_vec_reg_name(src2));
}

void riscv_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out) {
    riscv_emit_rvv_vsetivli_default(c, 2, out);
    fprintf(out, "\t%s\t%s, %s, %d\n", is_arith ? "vsra.vi" : "vsrl.vi",
            BE(c)->core.get_vec_reg_name(dst), BE(c)->core.get_vec_reg_name(src), shift);
}
