/* SIMD vendor-intrinsic lowering (__builtin_zerocc_v*) - shared helpers
 * and per-family handlers (SOLID refactor, 2026-12-02).
 *
 * The monolithic zc_lower_simd_builtin() dispatcher in
 * lowering/builtins/builtins.c was split into per-family translation units
 * (ast_lowering_simd_avx512vl.c / _avx512.c / _generic.c) behind the
 * g_simd_builtin_handlers registration table; the zc_simd_* helper
 * library they share lives in ast_lowering_simd_common.c.  A new
 * intrinsic family = a new handler file + one table entry, never a
 * new arm in another family's handler. */
#ifndef ZERO_CC_IR_AST_LOWERING_SIMD_H
#define ZERO_CC_IR_AST_LOWERING_SIMD_H

#include "zero_cc/ir/lowering/internal.h"

/* Shared SIMD lowering helpers (ast_lowering_simd_common.c). */
int zc_simd_alloc_res128(ZeroCCCompiler *c, int32_t *off_out);
int zc_simd_lane_addr(ZeroCCCompiler *c, int base_addr, size_t byte_off);
bool zc_simd_has_hw128(const ZeroCCCompiler *c);
void zc_simd_emit_vload(ZeroCCCompiler *c, int vt, int addr);
void zc_simd_emit_vstore(ZeroCCCompiler *c, int addr, int vt);
void zc_simd_emit_vbin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb);
void zc_simd_copy128(ZeroCCCompiler *c, int dst_addr, int src_addr);
int zc_simd_alloc_res256(ZeroCCCompiler *c, int32_t *off_out);
bool zc_simd_has_hw256(const ZeroCCCompiler *c);
void zc_simd_emit_v256_load(ZeroCCCompiler *c, int vt, int addr);
void zc_simd_emit_v256_store(ZeroCCCompiler *c, int addr, int vt);
void zc_simd_emit_v256_bin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb);
void zc_simd_copy256(ZeroCCCompiler *c, int dst_addr, int src_addr);
int zc_simd_alloc_res512(ZeroCCCompiler *c, int32_t *off_out);
bool zc_simd_has_hw512(const ZeroCCCompiler *c);
void zc_simd_emit_v512_load(ZeroCCCompiler *c, int vt, int addr);
void zc_simd_emit_v512_store(ZeroCCCompiler *c, int addr, int vt);
void zc_simd_emit_v512_bin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb);
void zc_simd_copy512(ZeroCCCompiler *c, int dst_addr, int src_addr);
void zc_simd_emul_minmax32(ZeroCCCompiler *c, int vr, int va, int vb, int alu);
void zc_simd_emul_minmax64(ZeroCCCompiler *c, int vr, int va, int vb, int alu);
void zc_simd_emul_conflict(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr);
void zc_simd_emul_expand(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr);
void zc_simd_emul_compress(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr);
void zc_simd_emul_gather(ZeroCCCompiler *c, int res_addr, int base_gpr, int idx_addr, int scale, size_t esz, int k_val, int mask_mode, int src_orig_addr);
void zc_simd_emul_scatter(ZeroCCCompiler *c, int base_gpr, int idx_addr, int data_addr, int scale, size_t esz, int k_val, int mask_mode);
void zc_simd_emul_permute32(ZeroCCCompiler *c, int res_addr, int idx_addr, int data_addr);

/* Collect the first five argument refs of a builtin call (next-chain). */
void zc_simd_builtin_args(ZeroCCASTArena *arena, ZeroCCASTNode *node, ASTRef out[5]);

/* Per-family handlers; each returns true when it recognized suf. */
typedef bool (*ZcSimdBuiltinHandler)(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                     ZeroCCASTNode *node, const char *suf,
                                     int *out_temp);
bool zc_simd_lower_avx512vl(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            ZeroCCASTNode *node, const char *suf, int *out_temp);
bool zc_simd_lower_avx512(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                          ZeroCCASTNode *node, const char *suf, int *out_temp);
bool zc_simd_lower_generic(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                           ZeroCCASTNode *node, const char *suf, int *out_temp);

#endif /* ZERO_CC_IR_AST_LOWERING_SIMD_H */
