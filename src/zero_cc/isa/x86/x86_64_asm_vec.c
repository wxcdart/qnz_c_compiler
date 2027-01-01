/* x86-64 text (GAS) emitters for packed vector, scalar-FP-convert and 128/256-bit helper ops, split out of x86_64_asm.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"


/* Vector packed single add - addps */
void x86_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed single mul - mulps */
void x86_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivps\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double add - addsd */
void x86_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double sub - subsd */
void x86_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double mul - mulsd */
void x86_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector scalar double div - divsd */
void x86_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double add - addpd */
void x86_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tsubpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed double mul - mulpd */
void x86_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovapd_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tdivpd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector move scalar - movss */
void x86_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector scalar double move - movsd */
void x86_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovsd\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector move aligned packed single - movaps */
void x86_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovaps\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector move aligned packed double - movapd */
void x86_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovapd\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector packed 8-bit int add - paddb */
void x86_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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

void x86_emit_sse2_pair_asm(ZeroCCCompiler *c, int dst, int a, int b, int kind, FILE *out) {
    static const char *const mnemonic[ZC_SSE2_PAIR_COUNT] = {
        [ZC_SSE2_CMPLT_W] = "pcmpgtw", [ZC_SSE2_UNPACKLO_B] = "punpcklbw",
        [ZC_SSE2_MIN_W] = "pminsw", [ZC_SSE2_PACKUS_W] = "packuswb",
    };
    if (kind <= 0 || kind >= ZC_SSE2_PAIR_COUNT) return;
    if (kind == ZC_SSE2_CMPLT_W) { int swap = a; a = b; b = swap; }
    if (dst == b && dst != a) { x86_emit_vmovaps_asm(c, 13, b, out); b = 13; }
    if (dst != a) x86_emit_vmovaps_asm(c, dst, a, out);
    fprintf(out, "\t%s\t%%%s,%%%s\n", mnemonic[kind], BE(c)->core.get_vec_reg_name(b),
            BE(c)->core.get_vec_reg_name(dst));
}

/* Sprint 1591: text twin of x86_emit_crypto128. */
void x86_emit_crypto128_asm(ZeroCCCompiler *c, int dst, int a, int b, int imm, FILE *out) {
    static const char *const mnemonic[ZC_CRYPTO128_COUNT] = {
        [ZC_CRYPTO_AESENC] = "aesenc", [ZC_CRYPTO_AESENCLAST] = "aesenclast",
        [ZC_CRYPTO_AESDEC] = "aesdec", [ZC_CRYPTO_AESDECLAST] = "aesdeclast",
        [ZC_CRYPTO_AESIMC] = "aesimc",
        [ZC_CRYPTO_AESKEYGENASSIST] = "aeskeygenassist",
        [ZC_CRYPTO_PCLMULQDQ] = "pclmulqdq",
    };
    int kind = imm & 0xf;
    if (kind <= 0 || kind >= ZC_CRYPTO128_COUNT) return;
    if (dst == b && dst != a) { x86_emit_vmovaps_asm(c, 13, b, out); b = 13; }
    if (dst != a) x86_emit_vmovaps_asm(c, dst, a, out);
    if (kind == ZC_CRYPTO_AESKEYGENASSIST || kind == ZC_CRYPTO_PCLMULQDQ) {
        fprintf(out, "\t%s\t$%d,%%%s,%%%s\n", mnemonic[kind], (imm >> 4) & 0xff,
                BE(c)->core.get_vec_reg_name(b), BE(c)->core.get_vec_reg_name(dst));
    } else {
        fprintf(out, "\t%s\t%%%s,%%%s\n", mnemonic[kind],
                BE(c)->core.get_vec_reg_name(b), BE(c)->core.get_vec_reg_name(dst));
    }
}

/* Vector packed 16-bit int add - paddw */
void x86_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    if (dst != src1) {
        x86_emit_vmovaps_asm(c, dst, src1, out);
    }
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tpsubd\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Vector packed 32-bit int mul - pmulld */
void x86_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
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
void x86_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int, int src2, int imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tshufps\t$%d,%%%s,%%%s\n", imm, src2_name, dst_name);
}

/* Convert scalar int to scalar single - cvtsi2ss */
void x86_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tcvtsi2ss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Convert scalar single to scalar int - cvtss2si */
void x86_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtss2si\t%%%s,%%%s\n", src_name, dst_name);
}

/* Convert scalar single to scalar double - cvtss2sd */
void x86_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", src_name, dst_name);
}

/* _Float16 <-> double via F16C (xmm15 scratch); mirrors x86_emit_fp_cvth2d/cvtd2h. */
void x86_emit_fp_cvth2d_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(fp_dst);
    static const char *r32[16] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    fprintf(out, "\tmovd\t%%%s,%%xmm15\n\tvcvtph2ps\t%%xmm15,%%xmm15\n\tcvtss2sd\t%%xmm15,%%%s\n", r32[int_src & 15], d);
}
void x86_emit_fp_cvtd2h_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *s = BE(c)->core.get_vec_reg_name(fp_src);
    static const char *r32[16] = {"eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"};
    fprintf(out, "\tcvtsd2ss\t%%%s,%%xmm15\n\tvcvtps2ph\t$0,%%xmm15,%%xmm15\n\tmovd\t%%xmm15,%%%s\n", s, r32[int_dst & 15]);
}

/* Convert scalar double to scalar single - cvtsd2ss */
void x86_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tcvtsd2ss\t%%%s,%%%s\n", src_name, dst_name);
}

/* Vector compare scalar single - cmpss */
void x86_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tcmpss\t$%d,%%%s,%%%s\n", pred, src2_name, dst_name);
}

/* Vector scalar double comparison - cmpsd */
void x86_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *src2_name = BE(c)->core.get_vec_reg_name(src2);
    fprintf(out, "\tcmpsd\t$%d,%%%s,%%%s\n", pred, src2_name, dst_name);
}

/* Horizontal SIMD Vector Reductions (Sprint 210) */
void x86_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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

void x86_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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

void x86_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out) {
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

void x86_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out) {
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

void x86_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out) {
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


void x86_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) {
        for (int lane = 0; lane < 2; lane++)
            fprintf(out, "\tpinsrd\t$%d,%d(%%%s),%%%s\n", lane, lane * stride, base_name, dst_name);
        fprintf(out, "\tcvtps2pd\t%%%s,%%%s\n", dst_name, dst_name);
        return;
    }
    for (int lane = 0; lane < 4; lane++)
        fprintf(out, "\t%s\t$%d,%d(%%%s),%%%s\n", esz == 2 ? "pinsrw" : "pinsrb", lane, lane * stride, base_name, dst_name);
    fprintf(out, "\t%s\t%%%s,%%%s\n",
            esz == 2 ? (sign ? "pmovsxwd" : "pmovzxwd") : (sign ? "pmovsxbd" : "pmovzxbd"),
            dst_name, dst_name);
}

void x86_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz_in, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    int esz = esz_in & 0xFF;
    if (esz == 4) {
        fprintf(out, "\tcvtpd2ps\t%%%s,%%xmm15\n", src_name);
        for (int lane = 0; lane < 2; lane++)
            fprintf(out, "\tpextrd\t$%d,%%xmm15,%d(%%%s)\n", lane, lane * stride, base_name);
        return;
    }
    for (int lane = 0; lane < 4; lane++)
        fprintf(out, "\t%s\t$%d,%%%s,%d(%%%s)\n", esz == 2 ? "pextrw" : "pextrb",
                (esz == 2) ? lane * 2 : lane * 4, src_name, lane * stride, base_name);
}

void x86_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out) {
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

void x86_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out) {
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

void x86_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out) {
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

void x86_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out) {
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
        /* Mirror of x86_emit_v128_cmp (Sprint 569): esz=8 uses the
         * qword compares; unsigned conds bias by the sign bit. */
        int is_q = (esz == 8 || esz == 3);
        const char *eq_ins = is_q ? "pcmpeqq" : "pcmpeqd";
        const char *gt_ins = is_q ? "pcmpgtq" : "pcmpgtd";
        switch (cond) {
            case CC_EQ:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", eq_ins, s2_name, dst_name);
                break;
            case CC_NE:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", eq_ins, s2_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
            case CC_GT:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", gt_ins, s2_name, dst_name);
                break;
            case CC_LT:
                if (dst != src2) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", gt_ins, s1_name, dst_name);
                break;
            case CC_GE:
                if (dst != src2) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s2_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", gt_ins, s1_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
            case CC_LE:
                if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1_name, dst_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", gt_ins, s2_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", scratch_name, scratch_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", scratch_name, dst_name);
                break;
            case CC_FLT_LT: case CC_FLT_LE: case CC_FLT_GT: case CC_FLT_GE: {
                int first = src1, second = src2, invert = 0;
                if (cond == CC_FLT_LT) { first = src2; second = src1; }
                if (cond == CC_FLT_LE) { invert = 1; }
                if (cond == CC_FLT_GE) { first = src2; second = src1; invert = 1; }
                int cand[3] = {13, 14, 15};
                int tmp = -1, bias = -1;
                for (int i = 0; i < 3; i++)
                    if (cand[i] != dst && cand[i] != first) { tmp = cand[i]; break; }
                for (int i = 2; i >= 0; i--)
                    if (cand[i] != dst && cand[i] != tmp) { bias = cand[i]; break; }
                const char *first_name = BE(c)->core.get_vec_reg_name(first);
                const char *second_name = BE(c)->core.get_vec_reg_name(second);
                const char *tmp_name = BE(c)->core.get_vec_reg_name(tmp);
                const char *bias_name = BE(c)->core.get_vec_reg_name(bias);
                if (tmp != second) fprintf(out, "\tmovaps\t%%%s,%%%s\n", second_name, tmp_name);
                if (dst != first) fprintf(out, "\tmovaps\t%%%s,%%%s\n", first_name, dst_name);
                fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", bias_name, bias_name);
                fprintf(out, "\t%s\t$%d,%%%s\n", is_q ? "psllq" : "pslld", is_q ? 63 : 31, bias_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", bias_name, dst_name);
                fprintf(out, "\tpxor\t%%%s,%%%s\n", bias_name, tmp_name);
                fprintf(out, "\t%s\t%%%s,%%%s\n", gt_ins, tmp_name, dst_name);
                if (invert) {
                    fprintf(out, "\tpcmpeqd\t%%%s,%%%s\n", bias_name, bias_name);
                    fprintf(out, "\tpxor\t%%%s,%%%s\n", bias_name, dst_name);
                }
                break;
            }
        }
    }
}

/* =========================================================================
 * 256-bit AVX/AVX2 Instruction Emission (Textual Assembly)
 * ========================================================================= */

void x86_emit_v256_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    fprintf(out, "\tvmovups\t%%%s,%d(%%%s)\n", x86_get_ymm_reg_name(src), offset, BE(c)->core.get_hw_reg_name(base));
}

void x86_emit_v256_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvaddpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvsubpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvmulpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvdivpd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvandps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvorps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvxorps\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_zeroupper_asm(ZeroCCCompiler *c, FILE *out) {
    (void)c;
    fprintf(out, "\tvzeroupper\n");
}

void x86_emit_v256_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddb\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubb\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpmullw\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubd\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpmulld\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpaddq\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpsubq\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_pand_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpand\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_por_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpor\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

void x86_emit_v256_pxor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    (void)c;
    fprintf(out, "\tvpxor\t%%%s,%%%s,%%%s\n", x86_get_ymm_reg_name(src2), x86_get_ymm_reg_name(src1), x86_get_ymm_reg_name(dst));
}

/* Sprint 657: text twins of x86_emit_v128_mulhi / _shr_imm. */
void x86_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out) {
    const char *ins = is_unsigned ? "pmuludq" : "pmuldq";
    int t1 = 13;
    int t2 = (dst == 14) ? 15 : 14;
    const char *d = BE(c)->core.get_vec_reg_name(dst);
    const char *s1 = BE(c)->core.get_vec_reg_name(src1);
    const char *s2 = BE(c)->core.get_vec_reg_name(src2);
    const char *n1 = BE(c)->core.get_vec_reg_name(t1);
    const char *n2 = BE(c)->core.get_vec_reg_name(t2);
    if (src1 == src2) {
        fprintf(out, "\tpshufd\t$0xb1,%%%s,%%%s\n", s1, n1);
        if (dst != src1) fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1, d);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, s1, d);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, n1, n1);
    } else if (dst == src1 || dst == src2) {
        const char *other = (dst == src1) ? s2 : s1;
        fprintf(out, "\tpshufd\t$0xb1,%%%s,%%%s\n", d, n1);
        fprintf(out, "\tpshufd\t$0xb1,%%%s,%%%s\n", other, n2);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, other, d);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, n2, n1);
    } else {
        fprintf(out, "\tpshufd\t$0xb1,%%%s,%%%s\n", s1, n1);
        fprintf(out, "\tpshufd\t$0xb1,%%%s,%%%s\n", s2, n2);
        fprintf(out, "\tmovaps\t%%%s,%%%s\n", s1, d);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, s2, d);
        fprintf(out, "\t%s\t%%%s,%%%s\n", ins, n2, n1);
    }
    fprintf(out, "\tpshufd\t$0x0d,%%%s,%%%s\n", d, d);
    fprintf(out, "\tpshufd\t$0x0d,%%%s,%%%s\n", n1, n1);
    fprintf(out, "\tpunpckldq\t%%%s,%%%s\n", n1, d);
}

void x86_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(dst);
    if (dst != src) fprintf(out, "\tmovaps\t%%%s,%%%s\n", BE(c)->core.get_vec_reg_name(src), d);
    fprintf(out, "\t%s\t$%d,%%%s\n", is_arith ? "psrad" : "psrld", shift, d);
}
