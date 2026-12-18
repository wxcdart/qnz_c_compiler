#ifndef ZERO_CC_ISA_X86_64_ASM_INTERNAL_H
#define ZERO_CC_ISA_X86_64_ASM_INTERNAL_H

/* Declarations shared between x86_64_asm.c and the files split out of it.
 * These text emitters were file-static before the split. */

#include <stdio.h>
#include <stdint.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/x86/x86_64_common.h"

void x86_emit_v512_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void x86_emit_v512_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void x86_emit_v512_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v512_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_kmov_to_k1_asm(ZeroCCCompiler *c, int src_gpr, FILE *out);
void x86_emit_kmov_to_k1_wide_asm(ZeroCCCompiler *c, int src_gpr, int width, FILE *out);
void x86_emit_kmov_from_k1_asm(ZeroCCCompiler *c, int dst_gpr, FILE *out);
void x86_emit_kmov_to_k_asm(ZeroCCCompiler *c, int k_dst, int src_gpr, FILE *out);
void x86_emit_kmov_from_k_asm(ZeroCCCompiler *c, int dst_gpr, int k_src, FILE *out);
void x86_emit_kmov_kk_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out);
void x86_emit_kand_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
void x86_emit_kor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
void x86_emit_kxor_asm(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
void x86_emit_knot_asm(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out);
void x86_emit_kortest_asm(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type, FILE *out);
void x86_emit_v512_blendps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out);
void x86_emit_v512_blendpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out);
void x86_emit_v512_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z, FILE *out);
void x86_emit_v512_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd, FILE *out);
void x86_emit_v512_mask_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_mask_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
void x86_emit_v512_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, FILE *out);
void x86_emit_v512_int_binop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmullq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pandd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pxord_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pandnd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pminsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmaxsd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pminud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmaxud_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmaxub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_permd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_permps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_unop_asm(ZeroCCCompiler *c, const char *mnem, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_minps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_maxps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_minpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_maxpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pminsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmaxsq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pminuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_pmaxuq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_conflictd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_conflictq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_psllvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fmadd231ph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fcmaddcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_mulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cmulcph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
const char *x86_sh_rstr(int mask_mode);
const char *x86_sh_mstr(int mask_mode);
void x86_emit_v512_addsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_subsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_mulsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_divsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_minsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_maxsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_sqrtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtss2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsh2ss_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsd2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsh2sd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fnmadd132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_fnmsub132sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comieqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comiltsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comilesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comigtsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comigesh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_comineqsh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsi2sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsi642sh_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvttsh2si_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvttsh2si64_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_maxph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_minph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_divph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_mulph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_subph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_addph_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtne2ps2bf16_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtneps2bf16_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_dpbf16ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_permt2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_permi2b_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_multishiftqb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_permb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_dpwssds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_dpwssd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_dpbusds_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_dpbusd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_madd52lo_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psrlvd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psravd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psllvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psrlvq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_psravq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
void x86_emit_v512_cvtdq2ps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvtps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvttps2dq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_sqrtps_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_sqrtpd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_pabsd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_pabsq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_sqrtph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvtps2phx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvtph2psx_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvtw2ph_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvtph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_cvttph2w_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_compressw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_compressb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_expandw_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_expandb_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_popcntq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_popcntd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_expandd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_expandq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_compressd_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_compressq_asm(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
void x86_emit_v512_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type, FILE *out);
void x86_emit_v512_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type, FILE *out);
void x86_emit_v512_round_ps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out);
void x86_emit_v512_round_pd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out);
void x86_emit_v512_broadcastss_asm(ZeroCCCompiler *c, int dst, int base, FILE *out);
void x86_emit_v512_broadcastsd_asm(ZeroCCCompiler *c, int dst, int base, FILE *out);
void x86_emit_vl_mask_arith_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl, FILE *out);
void x86_emit_vl_mask_int_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl, FILE *out);
void x86_emit_vl_cmp_mask_asm(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl, FILE *out);
void x86_emit_vl_blend_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl, FILE *out);
void x86_emit_vl_mask_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl, FILE *out);
void x86_emit_vl_mask_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl, FILE *out);
void x86_emit_vl_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl, FILE *out);
void x86_emit_v512_bcast_arith_asm(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, FILE *out);

const char *x86_get_vec_reg_name(int vec_reg_idx);
const char *x86_get_ymm_reg_name(int vec_reg_idx);
const char *x86_get_zmm_reg_name(int vec_reg_idx);
const char *x86_reg8_name(int r);

void x86_emit_vaddps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vsubps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vmulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vdivps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vaddsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out);
void x86_emit_vsubsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out);
void x86_emit_vmulsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out);
void x86_emit_vdivsd_asm(ZeroCCCompiler *c, int dst, int, int src2, FILE *out);
void x86_emit_vaddpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vsubpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vmulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vdivpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vmovss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vmovsd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vmovaps_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vmovapd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vpaddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpsubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpaddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpsubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpaddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpsubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vpmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vandps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_vshufps_asm(ZeroCCCompiler *c, int dst, int, int src2, int imm, FILE *out);
void x86_emit_vcvt_si2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vcvt_ss2si_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_cvtss2sd_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_fp_cvth2d_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out);
void x86_emit_fp_cvtd2h_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out);
void x86_emit_cvtsd2ss_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_vcmpss_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out);
void x86_emit_vcmpsd_asm(ZeroCCCompiler *c, int dst, int, int src2, int pred, FILE *out);
void x86_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void x86_emit_v128_hmin_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void x86_emit_v128_hmax_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void x86_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
void x86_emit_v128_load_widen_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out);
void x86_emit_v128_store_narrow_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void x86_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void x86_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
void x86_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
void x86_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
void x86_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
void x86_emit_v128_mulhi_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out);
void x86_emit_v128_shr_imm_asm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out);
void x86_emit_v256_load_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void x86_emit_v256_store_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void x86_emit_v256_addps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_subps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_mulps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_divps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_addpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_subpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_mulpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_divpd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_andps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_orps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_vxorps_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_zeroupper_asm(ZeroCCCompiler *c, FILE *out);
void x86_emit_v256_paddb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_psubb_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_paddw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_psubw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_pmullw_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_paddd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_psubd_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_pmulld_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_paddq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_psubq_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_pand_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_por_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_v256_pxor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);

void x86_emit_add128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_sub128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_mul128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_mul128_spilled_asm(ZeroCCCompiler *c,
                                        int32_t d_lo, int32_t d_hi,
                                        int32_t a_lo, int32_t a_hi,
                                        int32_t b_lo, int32_t b_hi, FILE *out);
void x86_emit_bin128_sp_asm(ZeroCCCompiler *c, int op, int a_mem,
                                   int a_lo, int a_hi,
                                   int32_t b_lo, int32_t b_hi,
                                   int32_t d_lo, int32_t d_hi, FILE *out);
void x86_emit_mul128_mixed_asm(ZeroCCCompiler *c,
                                      int d_mem, int d_lo, int d_hi,
                                      int a_mem, int a_lo, int a_hi,
                                      int b_mem, int b_lo, int b_hi, FILE *out);
void x86_emit_and128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_or128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_xor128_asm(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi, FILE *out);
void x86_emit_not128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void x86_emit_neg128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void x86_emit_mov128_asm(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, FILE *out);
void x86_emit_mov128_imm_asm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
void x86_emit_load128_asm(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
void x86_emit_store128_asm(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset, FILE *out);
void x86_emit_zext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void x86_emit_sext64_128_asm(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
void x86_emit_trunc128_64_asm(ZeroCCCompiler *c, int dst, int slo, FILE *out);
const char *x86_asm_operand_reg_name(int phys, int width);
const char *x86_asm_mov_suffix(int width);
void x86_filter_dialect(const char *in, char *out, size_t out_cap);
void x86_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out);

/* call emitter (x86_64_asm_call.c) */
void x86_emit_syscall_asm(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out);
void x86_emit_call_asm(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out);

/* register-name helpers (x86_64_asm.c) */
const char *x86_reg16_name(int r);

/* ALU text-asm twins (x86_64_alu.c) */
void x86_emit_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_mod_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_and_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_or_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_xor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_shl_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
void x86_emit_shr_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
void x86_emit_sar_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
void x86_emit_extend_asm(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out);
void x86_emit_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out);
void x86_emit_cond_set_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out);
void x86_emit_neg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_add_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out);
void x86_emit_alu_imm_asm(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm, FILE *out);
void x86_emit_cmp_imm_asm(ZeroCCCompiler *c, int src1, int64_t imm, FILE *out);
void x86_emit_sub_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out);
void x86_emit_inc_asm(ZeroCCCompiler *c, int dst, FILE *out);
void x86_emit_dec_asm(ZeroCCCompiler *c, int dst, FILE *out);
void x86_emit_not_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);

/* Control text-asm twins (x86_64_ctl.c) */
void x86_emit_jmp_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jeq_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jne_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jlt_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jle_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jgt_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_jge_asm(ZeroCCCompiler *c, const char *label, FILE *out);
void x86_emit_stack_guard_init_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out);
void x86_emit_stack_guard_check_asm(ZeroCCCompiler *c, int32_t slot_off, FILE *out);
void x86_emit_vla_alloc_asm(ZeroCCCompiler *c, int dst, int size, FILE *out);
void x86_emit_param_save_int_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out);
void x86_emit_param_save_fp_asm(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out);
void x86_emit_variadic_spill_asm(ZeroCCCompiler *c, int param_count, int32_t base_offset, FILE *out);

/* FP / SSE load-store text-asm twins (x86_64_fp.c) */
void x86_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void x86_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void x86_emit_load_fp_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
void x86_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
void x86_emit_fp_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_fp_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_fp_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_fp_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
void x86_emit_fp_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out);
void x86_emit_fp_cvtsi_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out);
void x86_emit_fp_cvtsf_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out);
void x86_emit_fp_mov_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);

#endif
