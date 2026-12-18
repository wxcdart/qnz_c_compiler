#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"

/* AVX-512 512-bit vector assembly emitters */
void x86_emit_v512_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%%%s,%d(%%%s)\n", x86_get_zmm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

void x86_emit_v512_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvandps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvorps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvxorps\t%%%s,%%%s,%%%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

/* AVX-512 Opmask / Predication (Sprint 201 & Sprint 205) */
void x86_emit_kmov_to_k1_asm(ZeroCCCompiler *c, int src_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%%s,%%k1\n", x86_reg32_name(src_gpr));
}

void x86_emit_kmov_to_k1_wide_asm(ZeroCCCompiler *c, int src_gpr, int width, FILE *out) {
    if (width == 2) fprintf(out, "\tkmovq\t%%%s,%%k1\n", BE(c)->core.get_hw_reg_name(src_gpr));
    else fprintf(out, "\tkmovd\t%%%s,%%k1\n", x86_reg32_name(src_gpr));
}

void x86_emit_kmov_from_k1_asm(ZeroCCCompiler *c, int dst_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k1,%%%s\n", x86_reg32_name(dst_gpr));
}

void x86_emit_kmov_to_k_asm(ZeroCCCompiler *c, int k_dst, int src_gpr, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%%s,%%k%d\n", x86_reg32_name(src_gpr), k_dst & 7);
}

void x86_emit_kmov_from_k_asm(ZeroCCCompiler *c, int dst_gpr, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k%d,%%%s\n", k_src & 7, x86_reg32_name(dst_gpr));
}

void x86_emit_kmov_kk_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tkmovw\t%%k%d,%%k%d\n", k_src & 7, k_dst & 7);
}

void x86_emit_kand_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkandw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

void x86_emit_kor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkorw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

void x86_emit_kxor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out) {
    (void)c;
    fprintf(out, "\tkxorw\t%%k%d,%%k%d,%%k%d\n", k_src2 & 7, k_src1 & 7, k_dst & 7);
}

void x86_emit_knot_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out) {
    (void)c;
    fprintf(out, "\tknotw\t%%k%d,%%k%d\n", k_src & 7, k_dst & 7);
}

void x86_emit_kortest_asm(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type, FILE *out) {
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

void x86_emit_v512_blendps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out) {
    (void)c;
    fprintf(out, "\tvblendmps\t%%%s,%%%s,%%%s{%%k%d}\n",
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1),
            x86_get_zmm_reg_name(dst), k_mask & 7);
}

void x86_emit_v512_blendpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out) {
    (void)c;
    fprintf(out, "\tvblendmpd\t%%%s,%%%s,%%%s{%%k%d}\n",
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1),
            x86_get_zmm_reg_name(dst), k_mask & 7);
}

void x86_emit_v512_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z, FILE *out) {
    fprintf(out, "\tvmovup%c\t%d(%%%s),%%%s{%%k1}%s\n", (z & 2) ? 'd' : 's', offset, BE(c)->core.get_hw_reg_name(base), x86_get_zmm_reg_name(dst), (z & 1) ? "{z}" : "");
}

void x86_emit_v512_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd, FILE *out) {
    fprintf(out, "\tvmovup%c\t%%%s,%d(%%%s){%%k1}\n", pd ? 'd' : 's', x86_get_zmm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

void x86_emit_v512_mask_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_mask_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s{%%k1}%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), z ? "{z}" : "");
}

void x86_emit_v512_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, FILE *out) {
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
void x86_emit_v512_int_binop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\t%s\t%%%s,%%%s,%%%s%s\n", mnem, x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst), mstr);
}

void x86_emit_v512_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmulld", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmullq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmullq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pandd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpandd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpord", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pxord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpxord", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pandnd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpandnd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddb", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubb", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpaddw", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsubw", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmullw", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pminsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminsd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmaxsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxsd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pminud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminud", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmaxud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxud", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmaxub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxub", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_permd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_permps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermps", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_unop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\t%s\t%%%s,%%%s%s\n", mnem, x86_get_zmm_reg_name(src), x86_get_zmm_reg_name(dst), mstr);
}
void x86_emit_v512_minps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminps", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_maxps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxps", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_minpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminpd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_maxpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxpd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pminsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminsq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmaxsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxsq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pminuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpminuq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_pmaxuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmaxuq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_conflictd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpconflictd", dst, src, mask_mode, out);
}
void x86_emit_v512_conflictq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpconflictq", dst, src, mask_mode, out);
}
void x86_emit_v512_psllvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsllvd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_fmadd231ph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vfmadd231ph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_fmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (true || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfmaddcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
void x86_emit_v512_fcmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (true || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfcmaddcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
void x86_emit_v512_mulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (false || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfmulcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
void x86_emit_v512_cmulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    bool conflict = (dst == src1 || dst == src2);
    const char *d = conflict ? "zmm31" : x86_get_zmm_reg_name(dst);
    if (conflict && (false || mask_mode == 1)) fprintf(out, "\tvmovdqa64\t%%%s,%%zmm31\n", x86_get_zmm_reg_name(dst));
    fprintf(out, "\tvfcmulcph\t%%%s,%%%s,%%%s%s\n", x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), d, mstr);
    if (conflict) fprintf(out, "\tvmovdqa64\t%%zmm31,%%%s\n", x86_get_zmm_reg_name(dst));
}
const char *x86_sh_rstr(int mask_mode) {
    static const char *r[] = {"", "{rn-sae},", "{rd-sae},", "{ru-sae},", "{rz-sae},"};
    int k = (mask_mode >> 2) & 7;
    return r[k > 4 ? 0 : k];
}
const char *x86_sh_mstr(int mask_mode) {
    int m = mask_mode & 3;
    return (m == 2) ? "{%k1}{z}" : ((m == 1) ? "{%k1}" : "");
}
void x86_emit_v512_addsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvaddsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_subsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvsubsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_mulsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvmulsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_divsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvdivsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_minsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvminsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_maxsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvmaxsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_sqrtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvsqrtsh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_cvtss2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtss2sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_cvtsh2ss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsh2ss\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_cvtsd2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsd2sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_cvtsh2sd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvcvtsh2sd\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_fmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfmadd132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_fmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfmsub132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_fnmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfnmadd132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_fnmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = x86_sh_mstr(mask_mode);
    fprintf(out, "\tvfnmsub132sh\t%s%%xmm%d,%%xmm%d,%%xmm%d%s\n", x86_sh_rstr(mask_mode), src2, src1, dst, mstr);
}
void x86_emit_v512_comieqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsete\t%%r11b\n\tjnp\t1f\n\tmovb\t$0,%%r11b\n1:\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_comiltsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src1, src2);
    fprintf(out, "\tseta\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_comilesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src1, src2);
    fprintf(out, "\tsetae\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_comigtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tseta\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_comigesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsetae\t%%r11b\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_comineqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)mask_mode;
    fprintf(out, "\tvcomish\t%%xmm%d,%%xmm%d\n", src2, src1);
    fprintf(out, "\tsetne\t%%r11b\n\tjnp\t1f\n\tmovb\t$1,%%r11b\n1:\n\tmovzbl\t%%r11b,%%r11d\n");
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_cvtsi2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    fprintf(out, "\tvmovd\t%%xmm%d,%%r11d\n", src2);
    fprintf(out, "\tvcvtsi2shl\t%%r11d,%s%%xmm%d,%%xmm%d\n", x86_sh_rstr(mask_mode), src1, dst);
}
void x86_emit_v512_cvtsi642sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c;
    fprintf(out, "\tvmovq\t%%xmm%d,%%r11\n", src2);
    fprintf(out, "\tvcvtsi2shq\t%%r11,%s%%xmm%d,%%xmm%d\n", x86_sh_rstr(mask_mode), src1, dst);
}
void x86_emit_v512_cvtsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2;
    fprintf(out, "\tvcvtsh2si\t%s%%xmm%d,%%r11d\n", x86_sh_rstr(mask_mode), src1);
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_cvtsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2;
    fprintf(out, "\tvcvtsh2si\t%s%%xmm%d,%%r11\n", x86_sh_rstr(mask_mode), src1);
    fprintf(out, "\tvmovq\t%%r11,%%xmm%d\n", dst);
}
void x86_emit_v512_cvttsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2; (void)mask_mode;
    fprintf(out, "\tvcvttsh2si\t%%xmm%d,%%r11d\n", src1);
    fprintf(out, "\tvmovd\t%%r11d,%%xmm%d\n", dst);
}
void x86_emit_v512_cvttsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)c; (void)src2; (void)mask_mode;
    fprintf(out, "\tvcvttsh2si\t%%xmm%d,%%r11\n", src1);
    fprintf(out, "\tvmovq\t%%r11,%%xmm%d\n", dst);
}
void x86_emit_v512_maxph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmaxph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_minph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vminph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_divph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vdivph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_mulph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vmulph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_subph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vsubph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_addph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vaddph", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_cvtne2ps2bf16_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vcvtne2ps2bf16", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_cvtneps2bf16_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    /* zmm source, ymm destination */
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtneps2bf16\t%%%s,%%ymm%d%s\n", x86_get_zmm_reg_name(src), dst, mstr);
}
void x86_emit_v512_dpbf16ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vdpbf16ps", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_permt2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermt2b", dst, src1, src2, mask_mode, out);
}

void x86_emit_v512_permi2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermi2b", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_multishiftqb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpmultishiftqb", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_permb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpermb", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_dpwssds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpwssds", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_dpwssd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpwssd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_dpbusds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpbusds", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_dpbusd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpdpbusd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_madd52lo_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    (void)mask_mode;
    x86_emit_v512_int_binop_asm(c, "vpmadd52luq", dst, src1, src2, 0, out);
}
void x86_emit_v512_psrlvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsrlvd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psravd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsravd", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psllvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsllvq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psrlvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsrlvq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_psravq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out) {
    x86_emit_v512_int_binop_asm(c, "vpsravq", dst, src1, src2, mask_mode, out);
}
void x86_emit_v512_cvtdq2ps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvtdq2ps", dst, src, mask_mode, out);
}
void x86_emit_v512_cvtps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvtps2dq", dst, src, mask_mode, out);
}
void x86_emit_v512_cvttps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vcvttps2dq", dst, src, mask_mode, out);
}
void x86_emit_v512_sqrtps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtps", dst, src, mask_mode, out);
}
void x86_emit_v512_sqrtpd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtpd", dst, src, mask_mode, out);
}
void x86_emit_v512_pabsd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpabsd", dst, src, mask_mode, out);
}
void x86_emit_v512_pabsq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpabsq", dst, src, mask_mode, out);
}
void x86_emit_v512_sqrtph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vsqrtph", dst, src, mask_mode, out);
}
void x86_emit_v512_cvtps2phx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtps2phx\t%%zmm%d,%%ymm%d%s\n", src, dst, mstr);
}
void x86_emit_v512_cvtph2psx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtph2psx\t%%ymm%d,%%zmm%d%s\n", src, dst, mstr);
}
void x86_emit_v512_cvtw2ph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtw2ph\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
void x86_emit_v512_cvtph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvtph2w\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
void x86_emit_v512_cvttph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    (void)c;
    const char *mstr = (mask_mode == 2) ? "{%k1}{z}" : ((mask_mode == 1) ? "{%k1}" : "");
    fprintf(out, "\tvcvttph2w\t%%zmm%d,%%zmm%d%s\n", src, dst, mstr);
}
void x86_emit_v512_compressw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressw", dst, src, mask_mode, out);
}
void x86_emit_v512_compressb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressb", dst, src, mask_mode, out);
}
void x86_emit_v512_expandw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandw", dst, src, mask_mode, out);
}
void x86_emit_v512_expandb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandb", dst, src, mask_mode, out);
}
void x86_emit_v512_popcntq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpopcntq", dst, src, mask_mode, out);
}
void x86_emit_v512_popcntd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpopcntd", dst, src, mask_mode, out);
}
void x86_emit_v512_expandd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandd", dst, src, mask_mode, out);
}
void x86_emit_v512_expandq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpexpandq", dst, src, mask_mode, out);
}
void x86_emit_v512_compressd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressd", dst, src, mask_mode, out);
}
void x86_emit_v512_compressq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out) {
    x86_emit_v512_unop_asm(c, "vpcompressq", dst, src, mask_mode, out);
}

void x86_emit_v512_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *idx_name = x86_get_zmm_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *mnem = "vgatherdps";
    if (op_type == 1) mnem = "vpgatherdd";
    else if (op_type == 2) mnem = "vgatherqpd";
    else if (op_type == 3) mnem = "vpgatherqq";
    fprintf(out, "\t%s\t(%%%s,%%%s,%d),%%%s{%%k1}\n", mnem, base_name, idx_name, scale, dst_name);
}

void x86_emit_v512_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type, FILE *out) {
    const char *src_name = x86_get_zmm_reg_name(src);
    const char *idx_name = x86_get_zmm_reg_name(idx);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    const char *mnem = "vscatterdps";
    if (op_type == 1) mnem = "vpscatterdd";
    else if (op_type == 2) mnem = "vscatterqpd";
    else if (op_type == 3) mnem = "vpscatterqq";
    fprintf(out, "\t%s\t%%%s,(%%%s,%%%s,%d){%%k1}\n", mnem, src_name, base_name, idx_name, scale);
}

void x86_emit_v512_round_ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out) {
    (void)c;
    static const char *const rc_names[] = {"rn-sae", "rd-sae", "ru-sae", "rz-sae"};
    const char *rc_str = rc_names[rc & 3];
    const char *mnem = (op_type == 1) ? "vsubps" : ((op_type == 2) ? "vmulps" : ((op_type == 3) ? "vdivps" : "vaddps"));
    fprintf(out, "\t%s\t{%s},%%%s,%%%s,%%%s\n", mnem, rc_str,
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_round_pd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out) {
    (void)c;
    static const char *const rc_names[] = {"rn-sae", "rd-sae", "ru-sae", "rz-sae"};
    const char *rc_str = rc_names[rc & 3];
    const char *mnem = (op_type == 1) ? "vsubpd" : ((op_type == 2) ? "vmulpd" : ((op_type == 3) ? "vdivpd" : "vaddpd"));
    fprintf(out, "\t%s\t{%s},%%%s,%%%s,%%%s\n", mnem, rc_str,
            x86_get_zmm_reg_name(src2), x86_get_zmm_reg_name(src1), x86_get_zmm_reg_name(dst));
}

void x86_emit_v512_broadcastss_asm(ZeroCCCompiler *c, int dst, int base, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tvbroadcastss\t(%%%s),%%%s\n", base_name, dst_name);
}

void x86_emit_v512_broadcastsd_asm(ZeroCCCompiler *c, int dst, int base, FILE *out) {
    const char *dst_name = x86_get_zmm_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tvbroadcastsd\t(%%%s),%%%s\n", base_name, dst_name);
}

void x86_emit_vl_mask_arith_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl, FILE *out) {
    (void)c;
    const char *mnem = is_double ?
        ((op_type == 1) ? "vsubpd" : ((op_type == 2) ? "vmulpd" : ((op_type == 3) ? "vdivpd" : "vaddpd"))) :
        ((op_type == 1) ? "vsubps" : ((op_type == 2) ? "vmulps" : ((op_type == 3) ? "vdivps" : "vaddps")));
    const char *d_name = (vl == 0) ? x86_get_vec_reg_name(dst) : ((vl == 1) ? x86_get_ymm_reg_name(dst) : x86_get_zmm_reg_name(dst));
    const char *s1_name = (vl == 0) ? x86_get_vec_reg_name(src1) : ((vl == 1) ? x86_get_ymm_reg_name(src1) : x86_get_zmm_reg_name(src1));
    const char *s2_name = (vl == 0) ? x86_get_vec_reg_name(src2) : ((vl == 1) ? x86_get_ymm_reg_name(src2) : x86_get_zmm_reg_name(src2));
    fprintf(out, "\t%s\t%%%s,%%%s,%%%s{%%k1}%s\n", mnem, s2_name, s1_name, d_name, z ? "{z}" : "");
}

void x86_emit_vl_mask_int_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl, FILE *out) {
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

void x86_emit_vl_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl, FILE *out) {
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

void x86_emit_vl_blend_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl, FILE *out) {
    (void)c;
    const char *d = (vl == 0) ? x86_get_vec_reg_name(dst) : x86_get_ymm_reg_name(dst);
    const char *s1 = (vl == 0) ? x86_get_vec_reg_name(src1) : x86_get_ymm_reg_name(src1);
    const char *s2 = (vl == 0) ? x86_get_vec_reg_name(src2) : x86_get_ymm_reg_name(src2);
    fprintf(out, "\tvpblendm%c\t%%%s,%%%s,%%%s{%%k1}\n", (esz == 8) ? 'q' : 'd', s2, s1, d);
}

void x86_emit_vl_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl, FILE *out) {
    int z = flags & 1, pd = (flags >> 1) & 1, is_int = (flags >> 2) & 1;
    const char *mnem = is_int ? (pd ? "vmovdqu64" : "vmovdqu32") : (pd ? "vmovupd" : "vmovups");
    const char *d = (vl == 0) ? x86_get_vec_reg_name(dst) : x86_get_ymm_reg_name(dst);
    fprintf(out, "\t%s\t%d(%%%s),%%%s{%%k1}%s\n", mnem, offset, BE(c)->core.get_hw_reg_name(base), d, z ? "{z}" : "");
}

void x86_emit_vl_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl, FILE *out) {
    int pd = flags & 1, is_int = (flags >> 1) & 1;
    const char *mnem = is_int ? (pd ? "vmovdqu64" : "vmovdqu32") : (pd ? "vmovupd" : "vmovups");
    const char *s = (vl == 0) ? x86_get_vec_reg_name(src) : x86_get_ymm_reg_name(src);
    fprintf(out, "\t%s\t%%%s,%d(%%%s){%%k1}\n", mnem, s, offset, BE(c)->core.get_hw_reg_name(base));
}

void x86_emit_vl_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl, FILE *out) {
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

void x86_emit_v512_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, FILE *out) {
    x86_emit_vl_bcast_arith_asm(c, dst, src1, base, is_double, op_type, 2, out);
}

