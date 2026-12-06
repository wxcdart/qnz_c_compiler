#ifndef ZERO_CC_AARCH64_INTERNAL_H
#define ZERO_CC_AARCH64_INTERNAL_H
/* Shared declarations for the AArch64 raw (machine-code) emitter files:
 * aarch64.c and aarch64_vec.c. Private to src/zero_cc/isa/aarch64. */

#include <stdint.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"

/* ARM64 instruction encoding helper: append one little-endian instruction word */
static inline void arm64_emit_u32(ZeroCCCompiler *c, uint32_t insn) {
    me_emit_u8(c, insn & 0xFF);
    me_emit_u8(c, (insn >> 8) & 0xFF);
    me_emit_u8(c, (insn >> 16) & 0xFF);
    me_emit_u8(c, (insn >> 24) & 0xFF);
}

void aarch64_emit_vload(ZeroCCCompiler *c, int dst, int base, int32_t offset);
void aarch64_emit_vstore(ZeroCCCompiler *c, int src, int base, int32_t offset);
void aarch64_emit_vaddps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vsubps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vmulps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vdivps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vaddpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vsubpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vmulpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vdivpd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpaddb(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpsubb(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpaddw(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpsubw(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpmullw(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpaddd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpsubd(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vpmulld(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vmovaps(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_vandps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vorps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_sve_ptrue(ZeroCCCompiler *c, int pd, int esz, int pat);
void aarch64_emit_sve_pfalse(ZeroCCCompiler *c, int pd);
void aarch64_emit_sve_pstr(ZeroCCCompiler *c, int pn, int base);
void aarch64_emit_sve_pldr(ZeroCCCompiler *c, int pn, int base);
void aarch64_emit_sve_whilelt(ZeroCCCompiler *c, int pd, int esz, int r1, int r2);
void aarch64_emit_sve_cnt(ZeroCCCompiler *c, int rd, int esz, int pat);
void aarch64_emit_sve_ld1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
void aarch64_emit_sve_st1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
void aarch64_emit_sve_add(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_sub(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_mul(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_div(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_and(ZeroCCCompiler *c, int zd, int zn, int zm);
void aarch64_emit_sve_orr(ZeroCCCompiler *c, int zd, int zn, int zm);
void aarch64_emit_sve_eor(ZeroCCCompiler *c, int zd, int zn, int zm);
void aarch64_emit_sve_cmp(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp);
void aarch64_emit_sve_addv(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp);
void aarch64_emit_sve_qadd(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
void aarch64_emit_sve_qsub(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
void aarch64_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_hmin(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_hmax(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz);
void aarch64_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz);
void aarch64_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz);
void aarch64_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz);
void aarch64_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz);
void aarch64_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp);

void aarch64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);

void aarch64_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void aarch64_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void aarch64_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void aarch64_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int imm, FILE *out);
void aarch64_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void aarch64_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
void aarch64_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
void aarch64_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void aarch64_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void aarch64_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void aarch64_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
void aarch64_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void aarch64_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
void aarch64_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
void aarch64_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
void aarch64_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_ptrue_asm(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out);
void aarch64_emit_sve_pfalse_asm(ZeroCCCompiler *c, int pd, FILE *out);
void aarch64_emit_sve_pstr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out);
void aarch64_emit_sve_pldr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out);
void aarch64_emit_sve_whilelt_asm(ZeroCCCompiler *c, int pd, int esz, int r1, int r2, FILE *out);
void aarch64_emit_sve_cnt_asm(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out);
void aarch64_emit_sve_ld1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
void aarch64_emit_sve_st1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
void aarch64_emit_sve_add_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_sub_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_mul_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_div_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_and_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
void aarch64_emit_sve_orr_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
void aarch64_emit_sve_eor_asm(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
void aarch64_emit_sve_cmp_asm(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, FILE *out);
void aarch64_emit_sve_addv_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_qadd_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
void aarch64_emit_sve_qsub_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);

#endif
