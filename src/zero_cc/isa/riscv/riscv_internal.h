#ifndef ZERO_CC_RISCV_INTERNAL_H
#define ZERO_CC_RISCV_INTERNAL_H
/* Shared declarations for the RISC-V text-emitter files:
 * riscv_asm.c (included by riscv64.c) and riscv_asm_vec.c.
 * Private to src/zero_cc/isa/riscv. */

#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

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
void riscv_emit_rvv_vadd_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vsub_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vmul_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vdiv_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vand_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vxor_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
void riscv_emit_rvv_vcmp_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp, FILE *out);
void riscv_emit_rvv_vredsum_asm(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
void riscv_emit_v128_hadd_asm(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
void riscv_emit_v128_load_strided_asm(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
void riscv_emit_v128_store_strided_asm(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
void riscv_emit_v128_gather_asm(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
void riscv_emit_v128_scatter_asm(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
void riscv_emit_v128_select_asm(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
void riscv_emit_v128_cmp_asm(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
void riscv_emit_rvv_vmv_v_x_asm(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
void riscv_emit_rvv_vfmv_v_f_asm(ZeroCCCompiler *c, int vd, int fs1, int esz, FILE *out);
void riscv_emit_rvv_vmv_x_s_asm(ZeroCCCompiler *c, int rd, int vs2, int esz, FILE *out);
void riscv_emit_rvv_vfmv_f_s_asm(ZeroCCCompiler *c, int fd, int vs2, int esz, FILE *out);

#endif
