/* AArch64 text emitters for NEON, SVE and 128-bit vector helpers, split out of aarch64_asm.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* =========================================================================
 * Vector Instruction Emission (NEON)
 * ========================================================================= */

static void aarch64_emit_loop_idiom_asm(ZeroCCCompiler *c, int dst, int src, uint64_t bytes, uint8_t fill, FILE *out) {
    const char *d = BE(c)->core.get_hw_reg_name(dst);
    const char *v = BE(c)->core.get_vec_reg_name(ZC_AARCH64_IDIOM_VEC);
    fprintf(out, "\tmov\tx16, %s\n", d);
    if (src >= 0) fprintf(out, "\tmov\tx17, %s\n", BE(c)->core.get_hw_reg_name(src));
    else fprintf(out, "\tmovi\t%s.16b, #%u\n", v, (unsigned)fill);
    BE(c)->core.emit_mov_imm_asm(c, 15, bytes / 16, out);
    fprintf(out, "1:\n");
    if (src >= 0) fprintf(out, "\tld1\t{%s.16b}, [x17], #16\n", v);
    fprintf(out, "\tst1\t{%s.16b}, [x16], #16\n\tsub\tx15, x15, #1\n\tcbnz\tx15, 1b\n", v);
}

void aarch64_emit_read_fpcr_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    fprintf(out, "\tmrs\t%s, fpcr\n", BE(c)->core.get_hw_reg_name(dst));
}

void aarch64_emit_ld1_f64x2_asm(ZeroCCCompiler *c, int dst, int base, bool replicate, FILE *out) {
    fprintf(out, "\t%s\t{%s.2d}, [%s]\n", replicate ? "ld1r" : "ld1",
            BE(c)->core.get_vec_reg_name(dst), BE(c)->core.get_hw_reg_name(base));
}

void aarch64_emit_st1_f64x2_asm(ZeroCCCompiler *c, int src, int base, FILE *out) {
    fprintf(out, "\tst1\t{%s.2d}, [%s]\n", BE(c)->core.get_vec_reg_name(src), BE(c)->core.get_hw_reg_name(base));
}

void aarch64_emit_private_vec_asm(ZeroCCCompiler *c, const Instr *instr, int dst, int src1, int src2, FILE *out) {
    switch (instr->op) {
    case OP_AARCH64_LOOP_IDIOM:
        aarch64_emit_loop_idiom_asm(c, src1, instr->temp_src2 == TEMP_NONE ? -1 : src2,
                                  instr->imm64, instr->imm, out);
        break;
    case OP_AARCH64_READ_FPCR: aarch64_emit_read_fpcr_asm(c, dst, out); break;
    case OP_AARCH64_LD1_F64X2: aarch64_emit_ld1_f64x2_asm(c, dst, src1, instr->imm != 0, out); break;
    case OP_AARCH64_ST1_F64X2: aarch64_emit_st1_f64x2_asm(c, src2, src1, out); break;
    default: break;
    }
}

/* Vector load (128-bit) - ldr q */
void aarch64_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset == 0) {
        fprintf(out, "\tldr\tq%s, [%s]\n", dst_name + 1, base_name);
    } else if ((offset >= -256 && offset <= 255) ||
               (offset >= 0 && offset <= 65520 && (offset % 16) == 0)) {
        fprintf(out, "\tldr\tq%s, [%s, #%d]\n", dst_name + 1, base_name, offset);
    } else {
        int32_t abs_off = (offset < 0) ? -offset : offset;
        if (abs_off <= 4095) {
            fprintf(out, "\t%s\tx16, %s, #%d\n", (offset < 0) ? "sub" : "add", base_name, (int)abs_off);
        } else {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            fprintf(out, "\t%s\tx16, %s, x16\n", (offset < 0) ? "sub" : "add", base_name);
        }
        fprintf(out, "\tldr\tq%s, [x16]\n", dst_name + 1);
    }
}

/* Vector store (128-bit) - str q */
void aarch64_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    if (offset == 0) {
        fprintf(out, "\tstr\tq%s, [%s]\n", src_name + 1, base_name);
    } else if ((offset >= -256 && offset <= 255) ||
               (offset >= 0 && offset <= 65520 && (offset % 16) == 0)) {
        fprintf(out, "\tstr\tq%s, [%s, #%d]\n", src_name + 1, base_name, offset);
    } else {
        int32_t abs_off = (offset < 0) ? -offset : offset;
        if (abs_off <= 4095) {
            fprintf(out, "\t%s\tx16, %s, #%d\n", (offset < 0) ? "sub" : "add", base_name, (int)abs_off);
        } else {
            fprintf(out, "\tmov\tx16, #0x%X\n", (unsigned int)abs_off);
            fprintf(out, "\t%s\tx16, %s, x16\n", (offset < 0) ? "sub" : "add", base_name);
        }
        fprintf(out, "\tstr\tq%s, [x16]\n", src_name + 1);
    }
}

/* Vector scalar single add - fadd s */
void aarch64_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single sub - fsub s */
void aarch64_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single mul - fmul s */
void aarch64_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar single div - fdiv s */
void aarch64_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\ts%s, s%s, s%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector packed single add - fadd.4s */
void aarch64_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single sub - fsub.4s */
void aarch64_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single mul - fmul.4s */
void aarch64_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed single div - fdiv.4s */
void aarch64_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector scalar double add - fadd d */
void aarch64_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double sub - fsub d */
void aarch64_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double mul - fmul d */
void aarch64_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector scalar double div - fdiv d */
void aarch64_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\td%s, d%s, d%s\n", dst_name + 1, src1_name + 1, src2_name + 1);
}

/* Vector packed double add - fadd.2d */
void aarch64_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfadd\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double sub - fsub.2d */
void aarch64_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfsub\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double mul - fmul.2d */
void aarch64_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfmul\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed double div - fdiv.2d */
void aarch64_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tfdiv\t%s.2d, %s.2d, %s.2d\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int add - add.16b */
void aarch64_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector packed 8-bit int sub - sub.16b */
void aarch64_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int add - add.8h */
void aarch64_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int sub - sub.8h */
void aarch64_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 16-bit int mul - mul.8h */
void aarch64_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmul\t%s.8h, %s.8h, %s.8h\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int add - add.4s */
void aarch64_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tadd\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int sub - sub.4s */
void aarch64_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsub\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector packed 32-bit int mul - mul.4s */
void aarch64_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmul\t%s.4s, %s.4s, %s.4s\n", dst_name, src1_name, src2_name);
}

/* Vector move scalar - fmov */
void aarch64_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfmov\ts%s, s%s\n", dst_name + 1, src_name + 1);
}

/* Vector scalar double move - fmov (double) */
void aarch64_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfmov\td%s, d%s\n", dst_name + 1, src_name + 1);
}

/* Vector move packed single - mov */
void aarch64_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmov\t%s.4s, %s.4s\n", dst_name, src_name);
}

/* Vector move packed double - mov */
void aarch64_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmov\t%s.2d, %s.2d\n", dst_name, src_name);
}

/* Vector bitwise and - and */
void aarch64_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tand\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise or - orr */
void aarch64_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\torr\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector bitwise xor - eor */
void aarch64_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\teor\t%s.16b, %s.16b, %s.16b\n", dst_name, src1_name, src2_name);
}

/* Vector shuffle - ext */
void aarch64_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\text\t%s.16b, %s.16b, %s.16b, #%d\n", dst_name, src1_name, src2_name, imm);
}

/* Convert scalar int to scalar single - scvtf s */
void aarch64_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tscvtf\ts%s, %s\n", dst_name + 1, src_name);
}

/* Convert scalar single to scalar int - fcvtzs */
void aarch64_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvtzs\t%s, s%s\n", dst_name, src_name + 1);
}

/* Convert scalar single to scalar double - fcvt d, s */
void aarch64_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, src_name + 1);
}

/* Convert scalar double to scalar single - fcvt s, d */
void aarch64_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tfcvt\ts%s, d%s\n", dst_name + 1, src_name + 1);
}

/* Vector compare scalar single - fcmp */
void aarch64_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out) {
    (void)dst; (void)pred;
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    aarch64_last_cmp_fp = 1;
    fprintf(out, "\tfcmp\ts%s, s%s\n", src1_name + 1, src2_name + 1);
}

/* Vector scalar double comparison - fcmp (double) */
void aarch64_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out) {
    (void)dst; (void)pred;
    const char *src1_name = BE(c)->core.get_vec_reg_name(src1);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    aarch64_last_cmp_fp = 1;
    fprintf(out, "\tfcmp\td%s, d%s\n", src1_name + 1, src2_name + 1);
}

/* Horizontal SIMD Vector Reductions (Sprint 210) */
void aarch64_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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
        fprintf(out, "\tfmov\tw%s, s16\n\tsxtw\tx%s, w%s\n", dst_name + 1, dst_name + 1, dst_name + 1);
    }
}

void aarch64_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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
        fprintf(out, "\tfmov\tw%s, s16\n\tsxtw\tx%s, w%s\n", dst_name + 1, dst_name + 1, dst_name + 1);
    }
}

void aarch64_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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
        fprintf(out, "\tfmov\tw%s, s16\n\tsxtw\tx%s, w%s\n", dst_name + 1, dst_name + 1, dst_name + 1);
    }
}

void aarch64_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out) {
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

void aarch64_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out) {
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


void aarch64_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *bname = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) {
        if (stride == 4) {
            fprintf(out, "\tldr\td%d, [%s]\n", dst, bname);
        } else {
            fprintf(out, "\tld1\t{%s.s}[0], [%s]\n", dst_name, bname);
            fprintf(out, "\tadd\tx16, %s, #%d\n", bname, stride);
            fprintf(out, "\tld1\t{%s.s}[1], [x16]\n", dst_name);
        }
        fprintf(out, "\tfcvtl\t%s.2d, %s.2s\n", dst_name, dst_name);
        return;
    }
    if (stride != esz) {
        for (int lane = 0; lane < 4; lane++) {
            if (lane == 0) {
                fprintf(out, "\tld1\t{%s.%c}[%d], [%s]\n", dst_name, esz == 2 ? 'h' : 'b', lane, bname);
            } else {
                fprintf(out, "\tadd\tx16, %s, #%d\n", bname, lane * stride);
                fprintf(out, "\tld1\t{%s.%c}[%d], [x16]\n", dst_name, esz == 2 ? 'h' : 'b', lane);
            }
        }
        if (esz == 1)
            fprintf(out, "\t%s\t%s.8h, %s.8b\n", sign ? "sxtl" : "uxtl", dst_name, dst_name);
        fprintf(out, "\t%s\t%s.4s, %s.4h\n", sign ? "sxtl" : "uxtl", dst_name, dst_name);
        return;
    }
    if (esz == 2) {
        fprintf(out, "\tld1\t{%s.4h}, [%s]\n", dst_name, bname);
        fprintf(out, "\t%s\t%s.4s, %s.4h\n", sign ? "sxtl" : "uxtl", dst_name, dst_name);
    } else {
        fprintf(out, "\tld1\t{%s.8b}, [%s]\n", dst_name, bname);
        fprintf(out, "\t%s\t%s.8h, %s.8b\n", sign ? "sxtl" : "uxtl", dst_name, dst_name);
        fprintf(out, "\t%s\t%s.4s, %s.4h\n", sign ? "sxtl" : "uxtl", dst_name, dst_name);
    }
}

void aarch64_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz_in, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *bname = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_in & 0xFF;
    if (esz == 4) {
        const int tmp = ZC_A64_VEC_SCRATCH;
        fprintf(out, "\tfcvtn\tv%d.2s, %s.2d\n", tmp, src_name);
        if (stride == 4) {
            fprintf(out, "\tstr\td%d, [%s]\n", tmp, bname);
        } else {
            fprintf(out, "\tst1\t{v%d.s}[0], [%s]\n", tmp, bname);
            fprintf(out, "\tadd\tx16, %s, #%d\n", bname, stride);
            fprintf(out, "\tst1\t{v%d.s}[1], [x16]\n", tmp);
        }
        return;
    }
    for (int lane = 0; lane < 4; lane++) {
        int sub_lane = (esz == 2) ? lane * 2 : lane * 4;
        if (lane == 0) {
            fprintf(out, "\tst1\t{%s.%c}[%d], [%s]\n", src_name, esz == 2 ? 'h' : 'b', sub_lane, bname);
        } else {
            fprintf(out, "\tadd\tx16, %s, #%d\n", bname, lane * stride);
            fprintf(out, "\tst1\t{%s.%c}[%d], [x16]\n", src_name, esz == 2 ? 'h' : 'b', sub_lane);
        }
    }
}

void aarch64_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out) {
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

void aarch64_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out) {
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

void aarch64_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out) {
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

void aarch64_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out) {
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
            case CC_FLT_GT: op = "cmhi"; break; /* unsigned > */
            case CC_FLT_GE: op = "cmhs"; break; /* unsigned >= */
            case CC_FLT_LT: op = "cmhi"; first = s2_name; second = s1_name; break;
            case CC_FLT_LE: op = "cmhs"; first = s2_name; second = s1_name; break;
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

void aarch64_emit_sve_ptrue_asm(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out) {
    (void)c;
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *suf = sz_suf[esz & 3];
    if (pat == 31 || pat == 0) {
        fprintf(out, "\tptrue\tp%d%s, all\n", pd & 0xF, suf);
    } else {
        fprintf(out, "\tptrue\tp%d%s\n", pd & 0xF, suf);
    }
}

void aarch64_emit_sve_pfalse_asm(ZeroCCCompiler *c, int pd, FILE *out) {
    (void)c;
    fprintf(out, "\tpfalse\tp%d.b\n", pd & 0xF);
}

void aarch64_emit_sve_pstr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out) { fprintf(out, "\tstr\tp%d, [%s]\n", pn & 0xF, BE(c)->core.get_hw_reg_name(base)); }
void aarch64_emit_sve_pldr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out) { fprintf(out, "\tldr\tp%d, [%s]\n", pn & 0xF, BE(c)->core.get_hw_reg_name(base)); }

void aarch64_emit_sve_whilelt_asm(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    int invert = (kind == 2 || kind == 3 || kind == 6 || kind == 7);
    int hw = (kind == 2) ? 1 : (kind == 3) ? 0 : (kind == 6) ? 5 : (kind == 7) ? 4 : kind;
    const char *op = (hw == 1) ? "whilele" : (hw == 4) ? "whilelo" :
                     (hw == 5) ? "whilels" : "whilelt";
    const char *r1_name = BE(c)->core.get_hw_reg_name(r1);
    const char *r2_name = BE(c)->core.get_hw_reg_name(r2);
    /* 32-bit operand forms take W registers. */
    char r1w[8], r2w[8];
    if (opw == 2) {
        snprintf(r1w, sizeof(r1w), "w%s", r1_name + 1);
        snprintf(r2w, sizeof(r2w), "w%s", r2_name + 1);
        r1_name = r1w;
        r2_name = r2w;
    }
    fprintf(out, "\t%s\tp%d%s, %s, %s\n", op, pd & 0xF, sz_suf[esz & 3], r1_name, r2_name);
    if (invert) fprintf(out, "\tnot\tp%d.b, p0/z, p%d.b\n", pd & 0xF, pd & 0xF);
}

void aarch64_emit_sve_cnt_asm(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out) {
    static const char *const cnt_ops[] = {"cntb", "cnth", "cntw", "cntd"};
    static const char *const pat_names[] = {
        "pow2", "vl1", "vl2", "vl3", "vl4", "vl5", "vl6", "vl7", "vl8",
        "vl16", "vl32", "vl64", "vl128", "vl256"
    };
    const char *rd_name = BE(c)->core.get_hw_reg_name(rd);
    if (pat >= 0 && pat <= 13) {
        fprintf(out, "\t%s\t%s, %s\n", cnt_ops[esz & 3], rd_name, pat_names[pat]);
    } else if (pat == 29) {
        fprintf(out, "\t%s\t%s, mul4\n", cnt_ops[esz & 3], rd_name);
    } else if (pat == 30) {
        fprintf(out, "\t%s\t%s, mul3\n", cnt_ops[esz & 3], rd_name);
    } else {
        fprintf(out, "\t%s\t%s\n", cnt_ops[esz & 3], rd_name);
    }
}

void aarch64_emit_sve_ld1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out) {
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

void aarch64_emit_sve_st1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out) {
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

/* Sprint 680 text twins of the widening load / narrowing store. */
void aarch64_emit_sve_ld1_widen_asm(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign, FILE *out) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    const char *op = (esz == 2) ? (sign ? "ld1sh" : "ld1h") : (sign ? "ld1sb" : "ld1b");
    const char *zt_name = BE(c)->core.get_vec_reg_name(zt);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\t%s\t{z%s.s}, p%d/z, [%s]\n", op, zt_name + 1, pg & 7, base_name);
}

void aarch64_emit_sve_st1_narrow_asm(ZeroCCCompiler *c, int zt, int pg, int base, int esz, FILE *out) {
    const char *op = (esz == 2) ? "st1h" : "st1b";
    const char *zt_name = BE(c)->core.get_vec_reg_name(zt);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\t%s\t{z%s.s}, p%d, [%s]\n", op, zt_name + 1, pg & 7, base_name);
}

void aarch64_emit_sve_add_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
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

void aarch64_emit_sve_sub_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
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

void aarch64_emit_sve_mul_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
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

void aarch64_emit_sve_div_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out) {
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

static void aarch64_emit_sve_logic_asm(ZeroCCCompiler *c, const char *op, int zd, int pg,
                                       int zn, int zm, int esz, int predicated, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (!predicated) {
        fprintf(out, "\t%s\tz%s.d, z%s.d, z%s.d\n", op, zd_name + 1, zn_name + 1, zm_name + 1);
        return;
    }
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    fprintf(out, "\t%s\tz%s%s, p%d/m, z%s%s, z%s%s\n", op,
            zd_name + 1, sz_suf[esz & 3], pg & 7,
            zd_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

void aarch64_emit_sve_and_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out) {
    aarch64_emit_sve_logic_asm(c, "and", zd, pg, zn, zm, esz, predicated, out);
}

void aarch64_emit_sve_orr_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out) {
    aarch64_emit_sve_logic_asm(c, "orr", zd, pg, zn, zm, esz, predicated, out);
}

void aarch64_emit_sve_eor_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out) {
    aarch64_emit_sve_logic_asm(c, "eor", zd, pg, zn, zm, esz, predicated, out);
}

void aarch64_emit_sve_bic_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out) {
    aarch64_emit_sve_logic_asm(c, "bic", zd, pg, zn, zm, esz, predicated, out);
}

void aarch64_emit_sve_sel_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tsel\tz%s%s, p%d, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], pg & 7,
            zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

void aarch64_emit_sve_cmp_asm(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    const char *suf = sz_suf[esz & 3];
    const char *first = zn_name, *second = zm_name;
    if (cond == 4 || cond == 5) { first = zm_name; second = zn_name; cond = (cond == 4) ? 1 : 3; }
    const char *op;
    if (is_fp) {
        op = (cond == 1) ? "fcmgt" : (cond == 3) ? "fcmge" : (cond == 2) ? "fcmne" : "fcmeq";
    } else if (is_unsigned) {
        op = (cond == 1) ? "cmphi" : (cond == 3) ? "cmphs" : (cond == 2) ? "cmpne" : "cmpeq";
    } else {
        op = (cond == 1) ? "cmpgt" : (cond == 3) ? "cmpge" : (cond == 2) ? "cmpne" : "cmpeq";
    }
    fprintf(out, "\t%s\tp%d%s, p%d/z, z%s%s, z%s%s\n",
            op, pd & 0xF, suf, pg & 7, first + 1, suf, second + 1, suf);
}

void aarch64_emit_sve_addv_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned, FILE *out) {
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
        const char *op = (is_unsigned || esz == 3) ? "uaddv" : "saddv";
        fprintf(out, "\t%s\td%s, p%d, z%s%s\n",
                op, zd_name + 1, pg & 7, zn_name + 1, sz_suf[esz & 3]);
    }
}

/* kind: 0 smaxv, 1 sminv, 2 umaxv, 3 uminv, 4 fmaxv, 5 fminv. */
void aarch64_emit_sve_red_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    static const char *const ops[6] = {"smaxv", "sminv", "umaxv", "uminv", "fmaxv", "fminv"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    char reg_char = (kind >= 4 && esz != 3) ? 's' : "bhsd"[esz & 3];
    fprintf(out, "\t%s\t%c%s, p%d, z%s%s\n",
            ops[kind], reg_char, zd_name + 1, pg & 7, zn_name + 1, sz_suf[esz & 3]);
    if (kind >= 4 && esz != 3) {
        fprintf(out, "\tfcvt\td%s, s%s\n", zd_name + 1, zd_name + 1);
    }
}

void aarch64_emit_sve_qadd_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tsqadd\tz%s%s, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

void aarch64_emit_sve_qsub_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\tsqsub\tz%s%s, z%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

/* Sprint 580 core math text twins: same destructive merging shape as the
 * machine-code emitters (mov Zn into Zd first when distinct). */
static void aarch64_emit_sve_bin_pred_asm(ZeroCCCompiler *c, const char *op, int zd, int pg,
                                          int zn, int zm, int esz, int zm_esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    fprintf(out, "\t%s\tz%s%s, p%d/m, z%s%s, z%s%s\n", op,
            zd_name + 1, sz_suf[esz & 3], pg & 7,
            zd_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[zm_esz & 3]);
}

void aarch64_emit_sve_shift_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out) {
    static const char *const ops[3] = {"lsl", "lsr", "asr"};
    aarch64_emit_sve_bin_pred_asm(c, ops[kind & 3], zd, pg, zn, zm, esz,
                                  (kind & 4) ? 3 : esz, out);
}

void aarch64_emit_sve_minmax_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out) {
    static const char *const ops[8] = {"smax", "smin", "umax", "umin",
                                       "fmax", "fmin", "fmaxnm", "fminnm"};
    aarch64_emit_sve_bin_pred_asm(c, ops[kind], zd, pg, zn, zm, esz, esz, out);
}

void aarch64_emit_sve_mla_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    static const char *const ops[4] = {"mla", "mls", "fmla", "fmls"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    const char *zm_name = BE(c)->core.get_vec_reg_name(zm);
    fprintf(out, "\t%s\tz%s%s, p%d/m, z%s%s, z%s%s\n", ops[kind],
            zd_name + 1, sz_suf[esz & 3], pg & 7,
            zn_name + 1, sz_suf[esz & 3], zm_name + 1, sz_suf[esz & 3]);
}

void aarch64_emit_sve_unary_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    static const char *const ops[7] = {"abs", "neg", "fabs", "fneg", "cls", "clz", "cnt"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    if (strcmp(zd_name, zn_name) != 0) {
        fprintf(out, "\tmov\tz%s.d, z%s.d\n", zd_name + 1, zn_name + 1);
    }
    fprintf(out, "\t%s\tz%s%s, p%d/m, z%s%s\n", ops[kind],
            zd_name + 1, sz_suf[esz & 3], pg & 7, zd_name + 1, sz_suf[esz & 3]);
}

void aarch64_emit_sve_mulh_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out) {
    aarch64_emit_sve_bin_pred_asm(c, kind ? "umulh" : "smulh", zd, pg, zn, zm, esz, esz, out);
}

void aarch64_emit_sve_dup_asm(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    if (is_fp) {
        fprintf(out, "\tcpy\tz%s%s, p0/m, %c%d\n",
                zd_name + 1, sz_suf[esz & 3], esz == 3 ? 'd' : 's', src & 0x1F);
    } else {
        fprintf(out, "\tdup\tz%s%s, %c%d\n",
                zd_name + 1, sz_suf[esz & 3], esz == 3 ? 'x' : 'w', src & 0x1F);
    }
}

void aarch64_emit_sve_rev_asm(ZeroCCCompiler *c, int zd, int zn, int esz, FILE *out) {
    static const char *const sz_suf[] = {".b", ".h", ".s", ".d"};
    const char *zd_name = BE(c)->core.get_vec_reg_name(zd);
    const char *zn_name = BE(c)->core.get_vec_reg_name(zn);
    fprintf(out, "\trev\tz%s%s, z%s%s\n",
            zd_name + 1, sz_suf[esz & 3], zn_name + 1, sz_suf[esz & 3]);
}

/* Sprint 657: text twins of aarch64_emit_v128_mulhi / _shr_imm. */
void aarch64_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(dst);
    const char *s1 = BE(c)->core.get_vec_reg_name(src1);
    const char *s2 = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\t%s2\tv%d.2d, %s.4s, %s.4s\n", is_unsigned ? "umull" : "smull", ZC_A64_VEC_SCRATCH, s1, s2);
    fprintf(out, "\t%s\t%s.2d, %s.2s, %s.2s\n", is_unsigned ? "umull" : "smull", d, s1, s2);
    fprintf(out, "\tshrn\t%s.2s, %s.2d, #32\n", d, d);
    fprintf(out, "\tshrn2\t%s.4s, v%d.2d, #32\n", d, ZC_A64_VEC_SCRATCH);
}

void aarch64_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(dst);
    const char *s = BE(c)->core.get_vec_reg_name(src);
    if (shift == 0) {
        if (dst != src) fprintf(out, "\torr\t%s.16b, %s.16b, %s.16b\n", d, s, s);
        return;
    }
    fprintf(out, "\t%s\t%s.4s, %s.4s, #%d\n", is_arith ? "sshr" : "ushr", d, s, shift);
}
