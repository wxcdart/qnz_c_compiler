#ifndef ZERO_CC_ISA_BACKEND_SIMD256_H
#define ZERO_CC_ISA_BACKEND_SIMD256_H

/* ZeroCCBackendSIMD256: optional ISA extension vtable (split from isa_backend.h). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

typedef struct ZeroCCBackendSIMD256 {
    /* 256-bit AVX vector instruction emission (x86-64 VEX) */
    void (*emit_v256_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_v256_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_v256_addps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_subps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_mulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_divps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_addpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_subpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_mulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_divpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_andps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_vorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_vxorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_zeroupper_asm)(ZeroCCCompiler *c, FILE *out);
    void (*emit_v256_paddb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pmullw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pmulld_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pand_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_por_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pxor_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* 256-bit AVX vector raw binary emission (x86-64 VEX) */
    void (*emit_v256_load)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_v256_store)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    void (*emit_v256_addps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_subps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_mulps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_divps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_addpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_subpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_mulpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_divpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_andps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_vorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_vxorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_zeroupper)(ZeroCCCompiler *c);
    void (*emit_v256_paddb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pmullw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pmulld)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddq)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubq)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pand)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_por)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pxor)(ZeroCCCompiler *c, int dst, int src1, int src2);
} ZeroCCBackendSIMD256;

#endif
