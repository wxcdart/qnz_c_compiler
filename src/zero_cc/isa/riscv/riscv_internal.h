#ifndef ZERO_CC_RISCV_INTERNAL_H
#define ZERO_CC_RISCV_INTERNAL_H
/* Shared declarations for the RISC-V text-emitter files:
 * riscv_asm.c (included by riscv64.c) and riscv_asm_vec.c.
 * Private to src/zero_cc/isa/riscv. */

#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

size_t riscv_emit_pair_jcond(ZeroCCCompiler *c, int cond);
void riscv_emit_pair_jcond_asm(ZeroCCCompiler *c, int cond, const char *label, FILE *out);

void riscv_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void riscv_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void riscv_emit_vaddss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vsubss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vmulss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vdivss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void riscv_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int, int src2, int imm, FILE *out);
void riscv_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void riscv_emit_vcmpss_asm(ZeroCCCompiler *c, int, int src1, int src2, int, FILE *out);
void riscv_emit_vcmpsd_asm(ZeroCCCompiler *c, int, int src1, int src2, int, FILE *out);
void riscv_emit_rvv_vsetivli_default(ZeroCCCompiler *c, int esz, FILE *out);
void riscv_emit_rvv_vsetvli_asm(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul, FILE *out);
void riscv_emit_rvv_vle_asm(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
void riscv_emit_rvv_vse_asm(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out);
void riscv_emit_rvv_vlse_asm(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz, FILE *out);
void riscv_emit_rvv_vsse_asm(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz, FILE *out);
void riscv_emit_rvv_vluxei_asm(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz, FILE *out);
void riscv_emit_rvv_vsuxei_asm(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz, FILE *out);
void riscv_emit_rvv_vle_widen_asm(ZeroCCCompiler *c, int vd, int rs1, int esz_sign, FILE *out);
void riscv_emit_rvv_vse_narrow_asm(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out);
void riscv_emit_rvv_vadd_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vsub_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vmul_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vdiv_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vrem_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vand_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vxor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vcmp_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp, FILE *out);
void riscv_emit_rvv_vredsum_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void riscv_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
void riscv_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out);
void riscv_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void riscv_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void riscv_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
void riscv_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
void riscv_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
void riscv_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
void riscv_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out);
void riscv_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out);
void riscv_emit_rvv_vmv_v_x_asm(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
void riscv_emit_rvv_vfmv_v_f_asm(ZeroCCCompiler *c, int vd, int fs1, int esz, FILE *out);
void riscv_emit_rvv_vmv_x_s_asm(ZeroCCCompiler *c, int rd, int vs2, int esz, FILE *out);
void riscv_emit_rvv_vfmv_f_s_asm(ZeroCCCompiler *c, int fd, int vs2, int esz, FILE *out);

/* riscv64_vec.c: raw RVV / 128-bit vector / __int128 emitters */
void riscv64_emit_rvv_vsetivli_default(ZeroCCCompiler *c, int esz);
void riscv64_emit_rvv_vsetvli(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul);
void riscv64_emit_rvv_vle(ZeroCCCompiler *c, int vd, int rs1, int esz);
void riscv64_emit_rvv_vse(ZeroCCCompiler *c, int vs3, int rs1, int esz);
void riscv64_emit_rvv_vlse(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz);
void riscv64_emit_rvv_vsse(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz);
void riscv64_emit_rvv_vluxei(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz);
void riscv64_emit_rvv_vsuxei(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz);
void riscv64_emit_rvv_vadd(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vsub(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vmul(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vdiv(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vrem(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vand(ZeroCCCompiler *c, int vd, int vs1, int vs2);
void riscv64_emit_rvv_vor(ZeroCCCompiler *c, int vd, int vs1, int vs2);
void riscv64_emit_rvv_vxor(ZeroCCCompiler *c, int vd, int vs1, int vs2);
void riscv64_emit_rvv_vcmp(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp);
void riscv64_emit_rvv_vredsum(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
void riscv64_emit_rvv_vmv_v_x(ZeroCCCompiler *c, int vd, int rs1, int esz);
void riscv64_emit_rvv_vfmv_v_f(ZeroCCCompiler *c, int vd, int fs1, int esz);
void riscv64_emit_rvv_vmv_x_s(ZeroCCCompiler *c, int rd, int vs2, int esz);
void riscv64_emit_rvv_vfmv_f_s(ZeroCCCompiler *c, int fd, int vs2, int esz);
void riscv64_emit_rvv_vle_widen(ZeroCCCompiler *c, int vd, int rs1, int esz_sign);
void riscv64_emit_rvv_vse_narrow(ZeroCCCompiler *c, int vs3, int rs1, int esz);
void riscv64_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void riscv64_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz);
void riscv64_emit_v128_load_widen(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign);
void riscv64_emit_v128_store_narrow(ZeroCCCompiler *c, int src, int base, int stride, int esz);
void riscv64_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz);
void riscv64_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz);
void riscv64_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz);
void riscv64_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz);
void riscv64_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp);
void riscv64_emit_v128_mulhi(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned);
void riscv64_emit_v128_shr_imm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith);
void riscv64_emit_add128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_sub128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_mul128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_mul128_spilled(ZeroCCCompiler *c, int32_t d_lo, int32_t d_hi, int32_t a_lo, int32_t a_hi, int32_t b_lo, int32_t b_hi);
void riscv64_emit_mul128_mixed(ZeroCCCompiler *c, int d_mem, int d_lo, int d_hi, int a_mem, int a_lo, int a_hi, int b_mem, int b_lo, int b_hi);
void riscv64_emit_and128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_or128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_xor128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void riscv64_emit_not128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void riscv64_emit_neg128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void riscv64_emit_mov128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void riscv64_emit_load128(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
void riscv64_emit_store128(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset);
void riscv64_emit_zext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void riscv64_emit_sext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void riscv64_emit_trunc128_64(ZeroCCCompiler *c, int dst, int slo);
void riscv64_emit_mov128_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);

/* Defined in riscv64.c, used by riscv64_vec.c */
void riscv64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);
void riscv64_emit_mov_reg(ZeroCCCompiler *c, int dst, int src);
void riscv64_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_sub(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2);
void riscv64_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void riscv64_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);

const char *riscv_get_hw_reg_name(int phys_reg);
void riscv_emit_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void riscv_emit_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);

/* int128 and rv32 i64 pair emitters (riscv_asm_i64.c) */
void riscv_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_mul128_spilled_asm(ZeroCCCompiler *c, int32_t d_lo, int32_t d_hi, int32_t a_lo, int32_t a_hi, int32_t b_lo, int32_t b_hi, FILE *out);
void riscv_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
void riscv_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
void riscv_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out);
void riscv_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void riscv_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void riscv_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out);
void riscv_emit_64_pred_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out);
void riscv_emit_add64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_sub64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_mul64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_and64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_or64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_xor64_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void riscv_emit_not64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_neg64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_shl64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out);
void riscv_emit_shr64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out);
void riscv_emit_sar64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt, FILE *out);
void riscv_emit_cmp64_asm(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
void riscv_emit_mov64_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void riscv_emit_load64_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
void riscv_emit_store64_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out);
void riscv_emit_zext32_64_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void riscv_emit_sext32_64_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void riscv_emit_trunc64_32_asm(ZeroCCCompiler *c, int dst, int slo, int shi, FILE *out);
void riscv_emit_mov64_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
void riscv32_emit_64div_asm(ZeroCCCompiler *c, const char *fn, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
void riscv32_emit_div64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
void riscv32_emit_mod64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
void riscv32_emit_udiv64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
void riscv32_emit_umod64_asm(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);

/* inline asm, overflow trap and ASan emitters (riscv_asm_trap.c) */
void riscv_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out);
void riscvasm_emit_san_report_block(ZeroCCCompiler *c, int res, int width, int op, FILE *out);
void riscv64_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b, int width, int op, FILE *out);
void riscv64_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out);
void riscv32_emit_ovf_trap64_asm(ZeroCCCompiler *c, int rlo, int rhi, int alo, int ahi, int blo, int bhi, int width, int op, FILE *out);

void riscv_emit_vla_anchor_asm(ZeroCCCompiler *c, FILE *out);

#endif
