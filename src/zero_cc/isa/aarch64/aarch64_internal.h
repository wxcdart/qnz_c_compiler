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

/* ADD/SUB/CMP/CMN use a 12-bit magnitude, optionally shifted by 12.
 * Compute the magnitude unsigned: INT64_MIN must not overflow or fit. */
static inline bool aarch64_addsub_field(int64_t imm, uint32_t *value, unsigned *shift) {
    uint64_t mag = imm < 0 ? 0 - (uint64_t)imm : (uint64_t)imm;
    *shift = mag > 4095 ? 12 : 0;
    if (*shift && ((mag & 0xFFF) != 0 || (mag >> 12) > 4095)) return false;
    *value = (uint32_t)(mag >> *shift);
    return true;
}

#define ZC_AARCH64_IDIOM_VEC 31
void aarch64_emit_loop_idiom(ZeroCCCompiler *c, int dst, int src, uint64_t bytes, uint8_t fill);
void aarch64_emit_private_vec_asm(ZeroCCCompiler *c, const Instr *instr, int dst, int src1, int src2, FILE *out);
void aarch64_emit_read_fpcr(ZeroCCCompiler *c, int dst);
void aarch64_emit_read_fpcr_asm(ZeroCCCompiler *c, int dst, FILE *out);
void aarch64_emit_ld1_f64x2(ZeroCCCompiler *c, int dst, int base, bool replicate);
void aarch64_emit_ld1_f64x2_asm(ZeroCCCompiler *c, int dst, int base, bool replicate, FILE *out);
void aarch64_emit_st1_f64x2(ZeroCCCompiler *c, int src, int base);
void aarch64_emit_st1_f64x2_asm(ZeroCCCompiler *c, int src, int base, FILE *out);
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
void aarch64_emit_sve_whilelt(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2);
void aarch64_emit_sve_cnt(ZeroCCCompiler *c, int rd, int esz, int pat);
void aarch64_emit_sve_ld1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
void aarch64_emit_sve_st1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
void aarch64_emit_sve_add(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_sub(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_mul(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_div(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
void aarch64_emit_sve_and(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
void aarch64_emit_sve_orr(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
void aarch64_emit_sve_eor(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
void aarch64_emit_sve_cmp(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned);
void aarch64_emit_sve_addv(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned);
void aarch64_emit_sve_qadd(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
void aarch64_emit_sve_qsub(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
void aarch64_emit_sve_bic(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
void aarch64_emit_sve_sel(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz);
void aarch64_emit_sve_red(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind);
void aarch64_emit_sve_shift(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
void aarch64_emit_sve_minmax(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
void aarch64_emit_sve_mla(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
void aarch64_emit_sve_unary(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind);
void aarch64_emit_sve_mulh(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
void aarch64_emit_sve_rev(ZeroCCCompiler *c, int zd, int zn, int esz);
void aarch64_emit_sve_dup(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp);
void aarch64_emit_sve_ld1_widen(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign);
void aarch64_emit_sve_st1_narrow(ZeroCCCompiler *c, int zt, int pg, int base, int esz);
void aarch64_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_hmin(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_hmax(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
void aarch64_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz);
void aarch64_emit_v128_load_widen(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign);
void aarch64_emit_v128_store_narrow(ZeroCCCompiler *c, int src, int base, int stride, int esz);
void aarch64_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz);
void aarch64_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz);
void aarch64_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz);
void aarch64_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz);
void aarch64_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp);
void aarch64_emit_v128_mulhi(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned);
void aarch64_emit_v128_shr_imm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith);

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
void aarch64_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out);
void aarch64_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void aarch64_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void aarch64_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
void aarch64_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
void aarch64_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
void aarch64_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
void aarch64_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out);
void aarch64_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out);
void aarch64_emit_sve_ptrue_asm(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out);
void aarch64_emit_sve_pfalse_asm(ZeroCCCompiler *c, int pd, FILE *out);
void aarch64_emit_sve_pstr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out);
void aarch64_emit_sve_pldr_asm(ZeroCCCompiler *c, int pn, int base, FILE *out);
void aarch64_emit_sve_whilelt_asm(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2, FILE *out);
void aarch64_emit_sve_cnt_asm(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out);
void aarch64_emit_sve_ld1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
void aarch64_emit_sve_st1_asm(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
void aarch64_emit_sve_add_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_sub_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_mul_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_div_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_and_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
void aarch64_emit_sve_orr_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
void aarch64_emit_sve_eor_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
void aarch64_emit_sve_cmp_asm(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned, FILE *out);
void aarch64_emit_sve_addv_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned, FILE *out);
void aarch64_emit_sve_qadd_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
void aarch64_emit_sve_qsub_asm(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
void aarch64_emit_sve_bic_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
void aarch64_emit_sve_sel_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, FILE *out);
void aarch64_emit_sve_red_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out);
void aarch64_emit_sve_shift_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
void aarch64_emit_sve_minmax_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
void aarch64_emit_sve_mla_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
void aarch64_emit_sve_unary_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out);
void aarch64_emit_sve_mulh_asm(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
void aarch64_emit_sve_rev_asm(ZeroCCCompiler *c, int zd, int zn, int esz, FILE *out);
void aarch64_emit_sve_dup_asm(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp, FILE *out);
void aarch64_emit_sve_ld1_widen_asm(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign, FILE *out);
void aarch64_emit_sve_st1_narrow_asm(ZeroCCCompiler *c, int zt, int pg, int base, int esz, FILE *out);

/* trampoline stub (aarch64_tramp.c) */
void tramp64_ldr_neg(ZeroCCCompiler *c, int dst, uint32_t off, bool fp);
void tramp64_str_neg(ZeroCCCompiler *c, int src, uint32_t off, bool fp);
void zero_cc_aarch64_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);

/* int128 emitters (aarch64_i128.c) */
void aarch64_emit_add128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_sub128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_mul128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_mul128_spilled(ZeroCCCompiler *c, int32_t d_lo, int32_t d_hi, int32_t a_lo, int32_t a_hi, int32_t b_lo, int32_t b_hi);
void aarch64_emit_mul128_mixed(ZeroCCCompiler *c, int d_mem, int d_lo, int d_hi, int a_mem, int a_lo, int a_hi, int b_mem, int b_lo, int b_hi);
void aarch64_emit_and128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_or128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_xor128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch64_emit_not128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch64_emit_neg128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch64_emit_mov128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch64_emit_load128(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
void aarch64_emit_store128(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset);
void aarch64_emit_zext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void aarch64_emit_sext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void aarch64_emit_trunc128_64(ZeroCCCompiler *c, int dst, int slo);
void aarch64_emit_mov128_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);

/* syscall/trap/ASan emitters (aarch64_syscall_trap.c) */
void aarch64_emit_mfence(ZeroCCCompiler *c);
void aarch64_emit_trap(ZeroCCCompiler *c);
void aarch64_emit_trap_asm(ZeroCCCompiler *c, FILE *out);
void aarch64_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr, int val, int desired, int width, FILE *out);
void aarch64_emit_atomic_cmpxchg128_asm(ZeroCCCompiler *c, int dst_lo, int dst_hi, int addr_reg, int exp_lo, int exp_hi, int des_lo, int des_hi, int32_t dst_disp, int32_t addr_disp, int32_t exp_disp, int32_t des_disp, FILE *out);
void aarch64_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg);
void aarch64_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out);
void aarch64_emit_san_report_block(ZeroCCCompiler *c, int res, int width, int op);
void aarch64_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b, int width, int op);
void aarch64_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write);
void aarch64_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void aarch64_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps);

/* scalar FP emitters (aarch64_fp.c) */
void aarch64_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch64_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch64_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset);
void aarch64_emit_load_single_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch64_emit_store_single_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch64_emit_load_single_fp_raw(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch64_emit_store_single_fp_raw(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch64_emit_store_half_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch64_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_fp_neg(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_fp_cvtsd2ss(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int fp_dst, int int_src);
void aarch64_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2);
void aarch64_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src);
void aarch64_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src);
void aarch64_emit_fp_cvth2d(ZeroCCCompiler *c, int fp_dst, int int_src);
void aarch64_emit_fp_cvtd2h(ZeroCCCompiler *c, int int_dst, int fp_src);
void aarch64_emit_fp_mov(ZeroCCCompiler *c, int dst, int src);

/* aarch64.c emitters shared with the split files */
void aarch64_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_call(ZeroCCCompiler *c, const char *func_name);
void aarch64_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch64_emit_mov_reg(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_not(ZeroCCCompiler *c, int dst, int src);
void aarch64_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch64_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch64_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2);

/* text call/syscall/trap emitters (aarch64_asm_call.c) */
void aarch64_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out);
void aarch64_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out);
void aarch64_emit_clone_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out);
void aarch64_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out);
void aarch64_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b, int width, int op, FILE *out);
void aarch64_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out);

/* aarch64_asm.c helpers shared with aarch64_asm_call.c */
void aarch64asm_emit_san_report_block(ZeroCCCompiler *c, int res, int width, int op, FILE *out);
const char *aarch64_asm_operand_reg_name(int phys_reg, int width);

/* Sprint 458: set by every FP compare (fcmp/fcmpe), cleared by every integer
 * compare. CC_FLT_LT..GE (6..9) are x86's CF/ZF-only (setb/setbe/seta/setae)
 * codes: the lowering emits them for UNSIGNED integer compares and for FP
 * compares. After fcmp they mean mi/ls/gt/ge; after an integer cmp they mean
 * lo/ls/hi/hs (they used to map to mi/ls/gt/ge there too, which is wrong for
 * unsigned 64-bit values with the top bit set). */
extern int aarch64_last_cmp_fp;

#endif
