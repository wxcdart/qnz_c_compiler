/* RISC-V text (GAS) emitters for GNU __int128 and rv32 64-bit (lo,hi) pair ops, split out of riscv_asm.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/isa/riscv/riscv_internal.h"
#include "zero_cc/isa/riscv/riscv_pair_branch.h"
/* =========================================================================
 * GNU __int128 (Sprint 109): 128-bit ops, RISC-V text forms. RISC-V has no
 * carry flag, so carry/borrow are computed with sltu into t0 (reg 5), mirroring
 * the raw emitters in riscv.c. mul128 also uses t0 as its working scratch.
 * ========================================================================= */
void riscv_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    if (dlo == alo) {
        fprintf(out, "\tmv\t%s, %s\n", t0_n, alo_n);
        fprintf(out, "\tadd\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
        fprintf(out, "\tsltu\t%s, %s, %s\n", t0_n, dlo_n, t0_n); /* carry: sum < addend */
    } else {
        fprintf(out, "\tadd\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
        fprintf(out, "\tsltu\t%s, %s, %s\n", t0_n, dlo_n, alo_n); /* carry: sum < addend */
    }
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
}
void riscv_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    fprintf(out, "\tsltu\t%s, %s, %s\n", t0_n, alo_n, blo_n); /* borrow: minuend < subtrahend (must precede sub in case dlo == alo) */
    fprintf(out, "\tsub\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
}
void riscv_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    fprintf(out, "\tmul\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tmulhu\t%s, %s, %s\n", dhi_n, alo_n, blo_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", t0_n, alo_n, bhi_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", t0_n, ahi_n, blo_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
}
void riscv_emit_mul128_spilled_asm(ZeroCCCompiler *c,
                                          int32_t d_lo, int32_t d_hi,
                                          int32_t a_lo, int32_t a_hi,
                                          int32_t b_lo, int32_t b_hi, FILE *out) {
    /* Spilled MUL128 (Sprint 109): all operands in frame slots. Uses only the
     * reserved 128-bit scratch registers (never hold a live value): pair0
     * (plo,phi) and pair1.lo (b1). */
    int plo = BE(c)->g128_scratch_lo[0], phi = BE(c)->g128_scratch_hi[0];
    int b1 = BE(c)->g128_scratch_lo[1];
    int base = zero_cc_frame_base_reg(c);
    const char *plo_n = BE(c)->core.get_hw_reg_name(plo), *phi_n = BE(c)->core.get_hw_reg_name(phi);
    const char *b1_n = BE(c)->core.get_hw_reg_name(b1);
    /* P0 = a_lo * b_lo */
    riscv_emit_load_asm(c, plo, base, a_lo, out);
    riscv_emit_load_asm(c, b1, base, b_lo, out);
    fprintf(out, "\tmulhu\t%s, %s, %s\n", phi_n, plo_n, b1_n);
    fprintf(out, "\tmul\t%s, %s, %s\n", b1_n, plo_n, b1_n);
    riscv_emit_store_asm(c, b1, base, d_lo, out);
    riscv_emit_store_asm(c, phi, base, d_hi, out);
    /* P1 = a_lo * b_hi; dhi += P1.lo */
    riscv_emit_load_asm(c, b1, base, b_hi, out);
    fprintf(out, "\tmul\t%s, %s, %s\n", phi_n, plo_n, b1_n);
    riscv_emit_load_asm(c, b1, base, d_hi, out);
    fprintf(out, "\tadd\t%s, %s, %s\n", b1_n, b1_n, phi_n);
    riscv_emit_store_asm(c, b1, base, d_hi, out);
    /* P2 = a_hi * b_lo; dhi += P2.lo */
    riscv_emit_load_asm(c, plo, base, a_hi, out);
    riscv_emit_load_asm(c, b1, base, b_lo, out);
    fprintf(out, "\tmul\t%s, %s, %s\n", phi_n, plo_n, b1_n);
    riscv_emit_load_asm(c, b1, base, d_hi, out);
    fprintf(out, "\tadd\t%s, %s, %s\n", b1_n, b1_n, phi_n);
    riscv_emit_store_asm(c, b1, base, d_hi, out);
}
void riscv_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tand\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tand\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
void riscv_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\tor\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tor\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
void riscv_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    fprintf(out, "\txor\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\txor\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
}
void riscv_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmv\t%s, %s\n", dlo_n, slo_n);
    fprintf(out, "\txori\t%s, %s, -1\n", dlo_n, dlo_n);
    if (dhi != shi) fprintf(out, "\tmv\t%s, %s\n", dhi_n, shi_n);
    fprintf(out, "\txori\t%s, %s, -1\n", dhi_n, dhi_n);
}
void riscv_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    /* -x = 0 - x. borrow of 0-slo = (slo != 0), computed with sltu into t0 before slo clobber. */
    fprintf(out, "\tsltu\t%s, zero, %s\n", t0_n, slo_n);
    fprintf(out, "\tsub\t%s, zero, %s\n", dlo_n, slo_n);
    fprintf(out, "\tsub\t%s, zero, %s\n", dhi_n, shi_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
}
void riscv_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    if (dlo != slo) fprintf(out, "\tmv\t%s, %s\n", dlo_n, slo_n);
    if (dhi != shi) fprintf(out, "\tmv\t%s, %s\n", dhi_n, shi_n);
}
void riscv_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    fprintf(out, "\tli\t%s, %ld\n", dlo_n, (long)imm);
    fprintf(out, "\tli\t%s, 0\n", dhi_n);
}
void riscv_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out) {
    /* Aliasing: if dlo == base, load the hi half first (see riscv64_emit_load128). */
    if (BE(c)->core.emit_load_asm) {
        if (dlo == base) {
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 8, out);
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
        } else {
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 8, out);
        }
    }
}
void riscv_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out) {
    if (BE(c)->core.emit_store_asm) {
        BE(c)->core.emit_store_asm(c, slo, base, offset, out);
        BE(c)->core.emit_store_asm(c, shi, base, offset + 8, out);
    }
}
void riscv_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmv\t%s, %s\n", dlo_n, src_n);
    fprintf(out, "\tli\t%s, 0\n", dhi_n);
}
void riscv_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *src_n = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmv\t%s, %s\n", dlo_n, src_n);
    fprintf(out, "\tsrai\t%s, %s, 63\n", dhi_n, src_n);
}
void riscv_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out) {
    if (dst != slo)
        fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dst), BE(c)->core.get_hw_reg_name(slo));
}

/* ---- Sprint 170 (rv32 i64): 64-bit (lo,hi) pair asm emitters ----
 * Mirrors the raw emitters in riscv64.c. Local labels for the shift
 * sequences get a per-call sequence number (unique within the output). */
void riscv_emit_64_pred_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out) {
    const char *dst_n = BE(c)->core.get_hw_reg_name(dst);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5), *t2_n = BE(c)->core.get_hw_reg_name(7),
               *t5_n = BE(c)->core.get_hw_reg_name(30);
    int alo = c->lowering.cmp64_s1_lo, ahi = c->lowering.cmp64_s1_hi;
    int blo = c->lowering.cmp64_s2_lo, bhi = c->lowering.cmp64_s2_hi;
    if (cond == 4) {  /* EQ */
        fprintf(out, "\tsub\t%s, %s, %s\n", t0_n, BE(c)->core.get_hw_reg_name(ahi), BE(c)->core.get_hw_reg_name(bhi));
        fprintf(out, "\tsltiu\t%s, %s, 1\n", t0_n, t0_n);
        fprintf(out, "\tsub\t%s, %s, %s\n", t2_n, BE(c)->core.get_hw_reg_name(alo), BE(c)->core.get_hw_reg_name(blo));
        fprintf(out, "\tsltiu\t%s, %s, 1\n", t2_n, t2_n);
        fprintf(out, "\tand\t%s, %s, %s\n", dst_n, t0_n, t2_n);
        return;
    }
    if (cond == 5) {  /* NE */
        fprintf(out, "\tsub\t%s, %s, %s\n", t0_n, BE(c)->core.get_hw_reg_name(ahi), BE(c)->core.get_hw_reg_name(bhi));
        fprintf(out, "\tsltiu\t%s, %s, 1\n", t0_n, t0_n);
        fprintf(out, "\txori\t%s, %s, 1\n", t0_n, t0_n);
        fprintf(out, "\tsub\t%s, %s, %s\n", t2_n, BE(c)->core.get_hw_reg_name(alo), BE(c)->core.get_hw_reg_name(blo));
        fprintf(out, "\tsltiu\t%s, %s, 1\n", t2_n, t2_n);
        fprintf(out, "\txori\t%s, %s, 1\n", t2_n, t2_n);
        fprintf(out, "\tor\t%s, %s, %s\n", dst_n, t0_n, t2_n);
        return;
    }
    const char *hi_f3 = (cond >= 6) ? "sltu" : "slt";
    int hi1 = (cond == 2 || cond == 3 || cond == 8 || cond == 9) ? bhi : ahi;
    int hi2 = (cond == 2 || cond == 3 || cond == 8 || cond == 9) ? ahi : bhi;
    int lo1, lo2; int lo_neg = 0;
    switch (cond) {
        case 0: case 6:  lo1 = alo; lo2 = blo; break;
        case 1: case 7:  lo1 = blo; lo2 = alo; lo_neg = 1; break;
        case 2: case 8:  lo1 = blo; lo2 = alo; break;
        default:         lo1 = alo; lo2 = blo; lo_neg = 1; break;
    }
    fprintf(out, "\t%s\t%s, %s, %s\n", hi_f3, t0_n, BE(c)->core.get_hw_reg_name(hi1), BE(c)->core.get_hw_reg_name(hi2));
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, BE(c)->core.get_hw_reg_name(hi1), BE(c)->core.get_hw_reg_name(hi2));
    fprintf(out, "\tsltiu\t%s, %s, 1\n", t5_n, t5_n);
    fprintf(out, "\tsltu\t%s, %s, %s\n", t2_n, BE(c)->core.get_hw_reg_name(lo1), BE(c)->core.get_hw_reg_name(lo2));
    if (lo_neg) fprintf(out, "\txori\t%s, %s, 1\n", t2_n, t2_n);
    fprintf(out, "\tand\t%s, %s, %s\n", t2_n, t2_n, t5_n);
    fprintf(out, "\tor\t%s, %s, %s\n", dst_n, t0_n, t2_n);
}

void riscv_emit_add64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5), *t2_n = BE(c)->core.get_hw_reg_name(7);
    fprintf(out, "\tadd\t%s, %s, %s\n", t0_n, alo_n, blo_n);
    fprintf(out, "\tsltu\t%s, %s, %s\n", t2_n, t0_n, alo_n); /* carry: sum <u alo */
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", dhi_n, dhi_n, t2_n);
    fprintf(out, "\tmv\t%s, %s\n", dlo_n, t0_n);
}
void riscv_emit_sub64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    fprintf(out, "\tsltu\t%s, %s, %s\n", t0_n, alo_n, blo_n); /* borrow (alo <u blo) BEFORE the sub */
    fprintf(out, "\tsub\t%s, %s, %s\n", dlo_n, alo_n, blo_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", dhi_n, ahi_n, bhi_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", dhi_n, dhi_n, t0_n);
}
void riscv_emit_mul64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *alo_n = BE(c)->core.get_hw_reg_name(alo), *ahi_n = BE(c)->core.get_hw_reg_name(ahi);
    const char *blo_n = BE(c)->core.get_hw_reg_name(blo), *bhi_n = BE(c)->core.get_hw_reg_name(bhi);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5), *t2_n = BE(c)->core.get_hw_reg_name(7),
               *t5_n = BE(c)->core.get_hw_reg_name(30);
    /* Sprint 1023: source reads before the dlo write (in-place spilled
     * destination, dlo == alo); raw twin riscv64_emit_mul64. */
    fprintf(out, "\tmulhu\t%s, %s, %s\n", t0_n, alo_n, blo_n);  /* P0.hi */
    fprintf(out, "\tmul\t%s, %s, %s\n", t5_n, ahi_n, blo_n);   /* P1a.lo */
    fprintf(out, "\tmul\t%s, %s, %s\n", t2_n, alo_n, bhi_n);   /* P1b.lo */
    fprintf(out, "\tmul\t%s, %s, %s\n", dlo_n, alo_n, blo_n);   /* P0.lo */
    fprintf(out, "\tadd\t%s, %s, %s\n", t0_n, t0_n, t5_n);
    fprintf(out, "\tadd\t%s, %s, %s\n", t0_n, t0_n, t2_n);
    fprintf(out, "\tmv\t%s, %s\n", dhi_n, t0_n);
}
void riscv_emit_and64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    fprintf(out, "\tand\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(alo), BE(c)->core.get_hw_reg_name(blo));
    fprintf(out, "\tand\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(ahi), BE(c)->core.get_hw_reg_name(bhi));
}
void riscv_emit_or64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    fprintf(out, "\tor\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(alo), BE(c)->core.get_hw_reg_name(blo));
    fprintf(out, "\tor\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(ahi), BE(c)->core.get_hw_reg_name(bhi));
}
void riscv_emit_xor64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out) {
    fprintf(out, "\txor\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(alo), BE(c)->core.get_hw_reg_name(blo));
    fprintf(out, "\txor\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(ahi), BE(c)->core.get_hw_reg_name(bhi));
}
void riscv_emit_not64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    fprintf(out, "\txori\t%s, %s, -1\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(slo));
    fprintf(out, "\txori\t%s, %s, -1\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(shi));
}
void riscv_emit_neg64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    const char *t0_n = BE(c)->core.get_hw_reg_name(5);
    fprintf(out, "\tsub\t%s, zero, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(slo));
    fprintf(out, "\tsltiu\t%s, %s, 1\n", t0_n, BE(c)->core.get_hw_reg_name(dlo));
    fprintf(out, "\txori\t%s, %s, -1\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(shi));
    fprintf(out, "\tadd\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(dhi), t0_n);
}

/* 64-bit register-count shift (asm): named local labels, same branch shape
 * as the raw emitter (t0/t2/t5 scratch only). */
static unsigned riscv_64shift_lbl_seq = 0;
void riscv_emit_shl64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out) {
    unsigned seq = riscv_64shift_lbl_seq++;
    char la[32], lb[32], le[32];
    snprintf(la, sizeof la, ".Lshl64_1_%u", seq);
    snprintf(lb, sizeof lb, ".Lshl64_2_%u", seq);
    snprintf(le, sizeof le, ".Lshl64_e_%u", seq);
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *cnt_n = BE(c)->core.get_hw_reg_name(cnt);
    const char *t0_n = BE(c)->core.get_hw_reg_name(5), *t2_n = BE(c)->core.get_hw_reg_name(7),
               *t5_n = BE(c)->core.get_hw_reg_name(30);
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, la);
    fprintf(out, "\tli\t%s, 64\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, lb);
    fprintf(out, "\tli\t%s, 0\n", dlo_n);
    fprintf(out, "\tli\t%s, 0\n", dhi_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", lb);  /* 32 <= cnt < 64: dlo = 0; dhi = slo << (cnt-32) */
    fprintf(out, "\tli\t%s, 0\n", dlo_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, cnt_n, t5_n);
    fprintf(out, "\tsll\t%s, %s, %s\n", dhi_n, slo_n, t5_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", la);  /* 0 <= cnt < 32 */
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, t5_n, cnt_n);
    fprintf(out, "\tsrl\t%s, %s, %s\n", t2_n, slo_n, t5_n);
    fprintf(out, "\tsll\t%s, %s, %s\n", dlo_n, slo_n, cnt_n);
    fprintf(out, "\tsll\t%s, %s, %s\n", dhi_n, shi_n, cnt_n);
    fprintf(out, "\taddi\t%s, %s, -1\n", t0_n, cnt_n);
    fprintf(out, "\tsrai\t%s, %s, 31\n", t0_n, t0_n);
    fprintf(out, "\txori\t%s, %s, -1\n", t0_n, t0_n);
    fprintf(out, "\tand\t%s, %s, %s\n", t2_n, t2_n, t0_n);
    fprintf(out, "\tor\t%s, %s, %s\n", dhi_n, dhi_n, t2_n);
    fprintf(out, "%s:\n", le);
}
void riscv_emit_shr64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out) {
    unsigned seq = riscv_64shift_lbl_seq++;
    char la[32], lb[32], le[32];
    snprintf(la, sizeof la, ".Lshr64_1_%u", seq);
    snprintf(lb, sizeof lb, ".Lshr64_2_%u", seq);
    snprintf(le, sizeof le, ".Lshr64_e_%u", seq);
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *cnt_n = BE(c)->core.get_hw_reg_name(cnt);
    const char *t2_n = BE(c)->core.get_hw_reg_name(7),
               *t5_n = BE(c)->core.get_hw_reg_name(30);
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, la);
    fprintf(out, "\tli\t%s, 64\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, lb);
    fprintf(out, "\tli\t%s, 0\n", dlo_n);
    fprintf(out, "\tli\t%s, 0\n", dhi_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", lb);  /* 32 <= cnt < 64: dhi = 0; dlo = shi >> (cnt-32) */
    fprintf(out, "\tli\t%s, 0\n", dhi_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, cnt_n, t5_n);
    fprintf(out, "\tsrl\t%s, %s, %s\n", dlo_n, shi_n, t5_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", la);  /* 0 <= cnt < 32 */
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, t5_n, cnt_n);
    fprintf(out, "\tsll\t%s, %s, %s\n", t2_n, shi_n, t5_n);
    fprintf(out, "\tsrl\t%s, %s, %s\n", dlo_n, slo_n, cnt_n);
    fprintf(out, "\tsrl\t%s, %s, %s\n", dhi_n, shi_n, cnt_n);
    fprintf(out, "\taddi\t%s, %s, -1\n", t5_n, cnt_n);
    fprintf(out, "\tsrai\t%s, %s, 31\n", t5_n, t5_n);
    fprintf(out, "\txori\t%s, %s, -1\n", t5_n, t5_n);
    fprintf(out, "\tand\t%s, %s, %s\n", t2_n, t2_n, t5_n);
    fprintf(out, "\tor\t%s, %s, %s\n", dlo_n, dlo_n, t2_n);
    fprintf(out, "%s:\n", le);
}
void riscv_emit_sar64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out) {
    unsigned seq = riscv_64shift_lbl_seq++;
    char la[32], lb[32], le[32];
    snprintf(la, sizeof la, ".Lsar64_1_%u", seq);
    snprintf(lb, sizeof lb, ".Lsar64_2_%u", seq);
    snprintf(le, sizeof le, ".Lsar64_e_%u", seq);
    const char *dlo_n = BE(c)->core.get_hw_reg_name(dlo), *dhi_n = BE(c)->core.get_hw_reg_name(dhi);
    const char *slo_n = BE(c)->core.get_hw_reg_name(slo), *shi_n = BE(c)->core.get_hw_reg_name(shi);
    const char *cnt_n = BE(c)->core.get_hw_reg_name(cnt);
    const char *t2_n = BE(c)->core.get_hw_reg_name(7),
               *t5_n = BE(c)->core.get_hw_reg_name(30);
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, la);
    fprintf(out, "\tli\t%s, 64\n", t5_n);
    fprintf(out, "\tblt\t%s, %s, %s\n", cnt_n, t5_n, lb);
    fprintf(out, "\tsrai\t%s, %s, 31\n", dlo_n, shi_n);
    fprintf(out, "\tsrai\t%s, %s, 31\n", dhi_n, shi_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", lb);  /* 32 <= cnt < 64 */
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, cnt_n, t5_n);
    fprintf(out, "\tsra\t%s, %s, %s\n", dlo_n, shi_n, t5_n);
    fprintf(out, "\tsrai\t%s, %s, 31\n", dhi_n, shi_n);
    fprintf(out, "\tj\t%s\n", le);
    fprintf(out, "%s:\n", la);  /* 0 <= cnt < 32 */
    fprintf(out, "\tli\t%s, 32\n", t5_n);
    fprintf(out, "\tsub\t%s, %s, %s\n", t5_n, t5_n, cnt_n);
    fprintf(out, "\tsll\t%s, %s, %s\n", t2_n, shi_n, t5_n);
    fprintf(out, "\tsra\t%s, %s, %s\n", dhi_n, shi_n, cnt_n);
    fprintf(out, "\tsrl\t%s, %s, %s\n", dlo_n, slo_n, cnt_n);
    fprintf(out, "\taddi\t%s, %s, -1\n", t5_n, cnt_n);
    fprintf(out, "\tsrai\t%s, %s, 31\n", t5_n, t5_n);
    fprintf(out, "\txori\t%s, %s, -1\n", t5_n, t5_n);
    fprintf(out, "\tand\t%s, %s, %s\n", t2_n, t2_n, t5_n);
    fprintf(out, "\tor\t%s, %s, %s\n", dlo_n, dlo_n, t2_n);
    fprintf(out, "%s:\n", le);
}

void riscv_emit_cmp64_asm(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    (void)a_lo; (void)a_hi; (void)b_lo; (void)b_hi; (void)out;  /* state recorded by the dispatch */
    c->lowering.cmp_is_64 = 1;
    c->lowering.cmp64_s1_lo = a_lo; c->lowering.cmp64_s1_hi = a_hi;
    c->lowering.cmp64_s2_lo = b_lo; c->lowering.cmp64_s2_hi = b_hi;
}
void riscv_emit_mov64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out) {
    if (dlo != slo) fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(slo));
    if (dhi != shi) fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(shi));
}
void riscv_emit_load64_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out) {
    if (BE(c)->core.emit_load_asm) {
        if (dlo == base) {
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 4, out);
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
        } else {
            BE(c)->core.emit_load_asm(c, dlo, base, offset, out);
            BE(c)->core.emit_load_asm(c, dhi, base, offset + 4, out);
        }
    }
}
void riscv_emit_store64_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out) {
    if (BE(c)->core.emit_store_asm) {
        BE(c)->core.emit_store_asm(c, slo, base, offset, out);
        BE(c)->core.emit_store_asm(c, shi, base, offset + 4, out);
    }
}
void riscv_emit_zext32_64_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(src));
    fprintf(out, "\tli\t%s, 0\n", BE(c)->core.get_hw_reg_name(dhi));
}
void riscv_emit_sext32_64_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out) {
    /* dlo first: dhi may alias src (the srai would clobber it). */
    fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dlo), BE(c)->core.get_hw_reg_name(src));
    fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(src));
    fprintf(out, "\tsrai\t%s, %s, 31\n", BE(c)->core.get_hw_reg_name(dhi), BE(c)->core.get_hw_reg_name(dhi));
}
void riscv_emit_trunc64_32_asm(ZeroCCCompiler *c, int dst, int slo, int shi, FILE *out) {
    (void)shi;
    if (dst != slo)
        fprintf(out, "\tmv\t%s, %s\n", BE(c)->core.get_hw_reg_name(dst), BE(c)->core.get_hw_reg_name(slo));
}
void riscv_emit_mov64_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out) {
    int64_t lo = (int32_t)(imm & 0xFFFFFFFFLL);
    int64_t hi = (int32_t)((uint64_t)imm >> 32);
    fprintf(out, "\tli\t%s, %lld\n", BE(c)->core.get_hw_reg_name(dlo), (long long)lo);
    fprintf(out, "\tli\t%s, %lld\n", BE(c)->core.get_hw_reg_name(dhi), (long long)hi);
}

/* Sprint 173 (rv32 i64 Phase 3): 64-bit div/rem via libgcc (text path).
 * Same alias-safe (a_lo,a_hi,b_lo,b_hi) -> (a0..a3) staging as the raw MC
 * emitter in riscv32.c, emitted as text. The call resolves __*di3 from the
 * rv32 libgcc shim on the system link line (musl wrapper). */
void riscv32_emit_64div_asm(ZeroCCCompiler *c, const char *fn,
                                   int dlo, int dhi,
                                   int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    const char *T[4] = {"a0", "a1", "a2", "a3"};
    const char *S[4] = {BE(c)->core.get_hw_reg_name(a_lo), BE(c)->core.get_hw_reg_name(a_hi),
                        BE(c)->core.get_hw_reg_name(b_lo), BE(c)->core.get_hw_reg_name(b_hi)};
    /* Stash slots t0/t2/t5 (reserved, unallocatable on rv32) hold sources
     * that a later staging step would otherwise clobber. At most one j
     * conflicts per step and at most three stash events total. */
    int stash[4] = {-1, -1, -1, -1};
    static const char *stash_pool[] = {"t0", "t2", "t5"};
    int stash_n = 0;
    int sphys[4] = {a_lo, a_hi, b_lo, b_hi};
    for (int i = 0; i < 4; i++) {
        if (sphys[i] == 10 + i) continue;
        for (int j = i + 1; j < 4; j++) {
            if (sphys[j] == 10 + i && stash[j] < 0) {
                stash[j] = stash_n++;
                fprintf(out, "\tmv\t%s, %s\n", stash_pool[stash[j]], S[j]);
            }
        }
        fprintf(out, "\tmv\t%s, %s\n", T[i], (stash[i] >= 0) ? stash_pool[stash[i]] : S[i]);
    }
    fprintf(out, "\tcall\t%s\n", fn);
    fprintf(out, "\tmv\t%s, a0\n", BE(c)->core.get_hw_reg_name(dlo));
    fprintf(out, "\tmv\t%s, a1\n", BE(c)->core.get_hw_reg_name(dhi));
}

void riscv32_emit_div64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    riscv32_emit_64div_asm(c, "__divdi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi, out);
}
void riscv32_emit_mod64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    riscv32_emit_64div_asm(c, "__moddi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi, out);
}
void riscv32_emit_udiv64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    riscv32_emit_64div_asm(c, "__udivdi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi, out);
}
void riscv32_emit_umod64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out) {
    riscv32_emit_64div_asm(c, "__umoddi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi, out);
}

void riscv_emit_pair_jcond_asm(ZeroCCCompiler *c, int cond, const char *label, FILE *out) {
    static const char *const branch[] = {"beq", "bne", NULL, NULL, "blt", "bge", "bltu", "bgeu"};
    RiscvPairBranch steps[3];
    const int n = riscv_pair_branches(c, cond, steps);
    c->lowering.cmp_is_64 = 0;
    for (int i = 0; i < n; ++i) {
        const RiscvPairBranch b = steps[i];
        fprintf(out, "\t%s\t%s, %s, %df\n", branch[b.funct3],
                riscv_get_hw_reg_name(b.lhs), riscv_get_hw_reg_name(b.rhs), b.taken ? 1 : 2);
    }
    fprintf(out, "1:\n\tj\t%s\n2:\n", label);
}
