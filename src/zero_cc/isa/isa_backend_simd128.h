#ifndef ZERO_CC_ISA_BACKEND_SIMD128_H
#define ZERO_CC_ISA_BACKEND_SIMD128_H

/* ZeroCCBackendSIMD128: optional ISA extension vtable (split from isa_backend.h). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

typedef struct ZeroCCBackendSIMD128 {

    /* Vector instruction emission (SSE2/NEON/RVV) */
    void (*emit_vload_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_vstore_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_vaddss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpmullw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpmulld_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmovss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovsd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovaps_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovapd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vandps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vxorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* Scalar single<->double conversions (GNU vector per-lane lowering) */
    void (*emit_cvtss2sd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_cvtsd2ss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vcmpss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
    void (*emit_vcmpsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
    /* Horizontal SIMD Vector Reductions (Sprint 210) */
    void (*emit_v128_hadd_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    void (*emit_v128_hmin_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    void (*emit_v128_hmax_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    /* Strided & Indexed Gather/Scatter SIMD Vector Operations */
    void (*emit_v128_load_strided_asm)(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
    void (*emit_v128_store_strided_asm)(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
    void (*emit_v128_load_widen_asm)(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign, FILE *out);
    void (*emit_v128_store_narrow_asm)(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
    void (*emit_v128_gather_asm)(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
    void (*emit_v128_scatter_asm)(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
    /* Conditional Vectorization (Predication / Blend) (Sprint 219) */
    void (*emit_v128_cmp_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
    void (*emit_v128_select_asm)(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
    void (*emit_v128_mulhi_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned, FILE *out);
    void (*emit_v128_shr_imm_asm)(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith, FILE *out);
    void (*emit_mov128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_mov128_imm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);
    void (*emit_mov128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_mov128_imm_asm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
    void (*emit_zext64_128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_sext64_128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);

    /* Vector operations for binary JIT emission */
    void (*emit_vload)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_vstore)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    /* Scalar single<->double conversions (GNU vector per-lane lowering),
     * raw byte-emitter form (JIT / raw AOT). */
    void (*emit_cvtss2sd)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_cvttsd2ss)(ZeroCCCompiler *c, int dst, int src);  /* Sprint 115m: model double -> ABI float (in-register narrow) */
    void (*emit_cvtsi2ss)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_cvtsd2ss)(ZeroCCCompiler *c, int dst, int src);
    /* Horizontal SIMD Vector Reductions (Sprint 210) */
    void (*emit_v128_hadd)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    void (*emit_v128_hmin)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    void (*emit_v128_hmax)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    /* Strided & Indexed Gather/Scatter SIMD Vector Operations */
    void (*emit_v128_load_strided)(ZeroCCCompiler *c, int dst, int base, int stride, int esz);
    void (*emit_v128_store_strided)(ZeroCCCompiler *c, int src, int base, int stride, int esz);
    void (*emit_v128_load_widen)(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign);
    void (*emit_v128_store_narrow)(ZeroCCCompiler *c, int src, int base, int stride, int esz);
    void (*emit_v128_gather)(ZeroCCCompiler *c, int dst, int base, int idx, int esz);
    void (*emit_v128_scatter)(ZeroCCCompiler *c, int src, int base, int idx, int esz);
    /* Conditional Vectorization (Predication / Blend) (Sprint 219) */
    void (*emit_v128_cmp)(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp);
    void (*emit_v128_select)(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz);
    void (*emit_v128_mulhi)(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned);
    void (*emit_v128_shr_imm)(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith);

    size_t (*patch_jmp)(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset);
    void (*resolve_labels)(ZeroCCCompiler *c);  /* Resolve all label patches */
} ZeroCCBackendSIMD128;

#endif
