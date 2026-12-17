#ifndef ZERO_CC_ISA_BACKEND_SVE_H
#define ZERO_CC_ISA_BACKEND_SVE_H

/* ZeroCCBackendSVE: optional ISA extension vtable (split from isa_backend.h). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

typedef struct ZeroCCBackendSVE {
    /* ARM SVE Scalable Vector Extension (Sprint 203) */
    void (*emit_sve_ptrue_asm)(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out);
    void (*emit_sve_pfalse_asm)(ZeroCCCompiler *c, int pd, FILE *out);
    void (*emit_sve_pstr_asm)(ZeroCCCompiler *c, int pn, int base, FILE *out);
    void (*emit_sve_pldr_asm)(ZeroCCCompiler *c, int pn, int base, FILE *out);
    void (*emit_sve_whilelt_asm)(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2, FILE *out);
    void (*emit_sve_cnt_asm)(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out);
    void (*emit_sve_ld1_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
    void (*emit_sve_st1_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
    void (*emit_sve_add_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_sub_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_mul_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_div_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_and_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
    void (*emit_sve_orr_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
    void (*emit_sve_eor_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
    void (*emit_sve_cmp_asm)(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned, FILE *out);
    void (*emit_sve_addv_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned, FILE *out);
    void (*emit_sve_qadd_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
    void (*emit_sve_qsub_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
    void (*emit_sve_bic_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated, FILE *out);
    void (*emit_sve_sel_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, FILE *out);
    void (*emit_sve_red_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out);
    void (*emit_sve_shift_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
    void (*emit_sve_minmax_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
    void (*emit_sve_mla_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
    void (*emit_sve_unary_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind, FILE *out);
    void (*emit_sve_mulh_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind, FILE *out);
    void (*emit_sve_rev_asm)(ZeroCCCompiler *c, int zd, int zn, int esz, FILE *out);
    void (*emit_sve_dup_asm)(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp, FILE *out);
    void (*emit_sve_ld1_widen_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign, FILE *out);
    void (*emit_sve_st1_narrow_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int esz, FILE *out);
    /* ARM SVE Scalable Vector Extension (Sprint 203) */
    void (*emit_sve_ptrue)(ZeroCCCompiler *c, int pd, int esz, int pat);
    void (*emit_sve_pfalse)(ZeroCCCompiler *c, int pd);
    void (*emit_sve_pstr)(ZeroCCCompiler *c, int pn, int base);
    void (*emit_sve_pldr)(ZeroCCCompiler *c, int pn, int base);
    void (*emit_sve_whilelt)(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2);
    void (*emit_sve_cnt)(ZeroCCCompiler *c, int rd, int esz, int pat);
    void (*emit_sve_ld1)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
    void (*emit_sve_st1)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
    void (*emit_sve_add)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_sub)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_mul)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_div)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_and)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
    void (*emit_sve_orr)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
    void (*emit_sve_eor)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
    void (*emit_sve_cmp)(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned);
    void (*emit_sve_addv)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned);
    void (*emit_sve_qadd)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
    void (*emit_sve_qsub)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
    void (*emit_sve_bic)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated);
    void (*emit_sve_sel)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz);
    void (*emit_sve_red)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind);
    void (*emit_sve_shift)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
    void (*emit_sve_minmax)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
    void (*emit_sve_mla)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
    void (*emit_sve_unary)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind);
    void (*emit_sve_mulh)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind);
    void (*emit_sve_rev)(ZeroCCCompiler *c, int zd, int zn, int esz);
    void (*emit_sve_dup)(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp);
    void (*emit_sve_ld1_widen)(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign);
    void (*emit_sve_st1_narrow)(ZeroCCCompiler *c, int zt, int pg, int base, int esz);
} ZeroCCBackendSVE;

#endif
