#ifndef ZERO_CC_ISA_BACKEND_RVV_H
#define ZERO_CC_ISA_BACKEND_RVV_H

/* ZeroCCBackendRVV: optional ISA extension vtable (split from isa_backend.h). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

typedef struct ZeroCCBackendRVV {
    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    void (*emit_rvv_vsetvli_asm)(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul, FILE *out);
    void (*emit_rvv_vle_asm)(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
    void (*emit_rvv_vse_asm)(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out);
    void (*emit_rvv_vadd_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vsub_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vmul_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vdiv_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vrem_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vand_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vor_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vxor_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vcmp_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp, FILE *out);
    void (*emit_rvv_vredsum_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vmv_v_x_asm)(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
    void (*emit_rvv_vfmv_v_f_asm)(ZeroCCCompiler *c, int vd, int fs1, int esz, FILE *out);
    void (*emit_rvv_vmv_x_s_asm)(ZeroCCCompiler *c, int rd, int vs2, int esz, FILE *out);
    void (*emit_rvv_vfmv_f_s_asm)(ZeroCCCompiler *c, int fd, int vs2, int esz, FILE *out);
    void (*emit_rvv_vlse_asm)(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz, FILE *out);
    void (*emit_rvv_vsse_asm)(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz, FILE *out);
    void (*emit_rvv_vluxei_asm)(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz, FILE *out);
    void (*emit_rvv_vsuxei_asm)(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz, FILE *out);
    void (*emit_rvv_vle_widen_asm)(ZeroCCCompiler *c, int vd, int rs1, int esz_sign, FILE *out);
    void (*emit_rvv_vse_narrow_asm)(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out);
    void (*emit_vshufps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int imm, FILE *out);
    void (*emit_vcvt_si2ss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vcvt_ss2si_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    void (*emit_rvv_vsetvli)(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul);
    void (*emit_rvv_vle)(ZeroCCCompiler *c, int vd, int rs1, int esz);
    void (*emit_rvv_vse)(ZeroCCCompiler *c, int vs3, int rs1, int esz);
    void (*emit_rvv_vadd)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vsub)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vmul)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vdiv)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vrem)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vand)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vor)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vxor)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vcmp)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp);
    void (*emit_rvv_vredsum)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vmv_v_x)(ZeroCCCompiler *c, int vd, int rs1, int esz);
    void (*emit_rvv_vfmv_v_f)(ZeroCCCompiler *c, int vd, int fs1, int esz);
    void (*emit_rvv_vmv_x_s)(ZeroCCCompiler *c, int rd, int vs2, int esz);
    void (*emit_rvv_vfmv_f_s)(ZeroCCCompiler *c, int fd, int vs2, int esz);
    void (*emit_rvv_vlse)(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz);
    void (*emit_rvv_vsse)(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz);
    void (*emit_rvv_vluxei)(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz);
    void (*emit_rvv_vsuxei)(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz);
    void (*emit_rvv_vle_widen)(ZeroCCCompiler *c, int vd, int rs1, int esz_sign);
    void (*emit_rvv_vse_narrow)(ZeroCCCompiler *c, int vs3, int rs1, int esz);
} ZeroCCBackendRVV;

#endif
