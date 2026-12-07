/* AST Lowering - GCC/Clang Builtins, Intrinsics, and Atomics (AST to IR) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ast_lowering_internal.h"
#include "zero_cc/ir/ast_lowering_builtins_internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/ir/ast_lowering_sve_pred.h"














/* True when the active target implements ARM SVE. */
bool zc_simd_has_sve(const ZeroCCCompiler *c) {
    return c->has_sve && c->isa == ISA_AARCH64;
}

int64_t zc_get_imm_arg(ZeroCCASTArena *arena, ASTRef ref) {
    if (!ref) return 0;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    while (n && n->tag == NODE_CAST) {
        ref = n->left;
        n = ref ? zero_cc_ast_get(arena, ref) : NULL;
    }
    if (n && n->tag == NODE_INT) {
        return n->int_val;
    }
    return 0;
}

bool zc_simd_has_rvv(const ZeroCCCompiler *c) {
    return c->has_rvv && (c->isa == ISA_RISCV64 || c->isa == ISA_RISCV32);
}

void zc_rvv_emit_load(ZeroCCCompiler *c, int vt, int addr, int esz) {
    ir_emit(c, (Instr){.op = OP_RVV_VLE, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .imm = esz,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_rvv_emit_store(ZeroCCCompiler *c, int addr, int vt, int esz) {
    ir_emit(c, (Instr){.op = OP_RVV_VSE, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .imm = esz,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}














/* Lower `__builtin_zerocc_v*` SIMD vendor intrinsic helpers. */

/* Lower `__builtin_zerocc_v*` SIMD vendor intrinsic helpers.
 *
 * The lowering itself was split into per-family translation units
 * (ast_lowering_simd_avx512vl.c / _avx512.c / _generic.c) behind this
 * registration table, mirroring g_opt_passes: the first handler that
 * recognizes the suffix wins, in the same order as the original
 * monolithic if-chain.  A new intrinsic family is a new handler file
 * plus one table entry. */
static const ZcSimdBuiltinHandler g_simd_builtin_handlers[] = {
    zc_simd_lower_avx512vl,
    zc_simd_lower_avx512,
    zc_simd_lower_generic,
};

static bool zc_lower_simd_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                  ZeroCCASTNode *node, const char *name,
                                  int *out_temp) {
    const char *suf = name + 18; /* skip "__builtin_zerocc_v" */
    for (size_t i = 0; i < sizeof(g_simd_builtin_handlers) / sizeof(g_simd_builtin_handlers[0]); i++) {
        if (g_simd_builtin_handlers[i](c, arena, node, suf, out_temp))
            return true;
    }
    return false;
}


/* ---------------------------------------------------------------------
 * Quad-model (x86-64 __float128) support for the FP classification
 * builtins. The generic handlers below model every FP value as a
 * 64-bit double; a quad argument arrives as the ADDRESS of a 16-byte
 * object, so they would bit-test the address. These helpers compute
 * the classification from the object's two halves instead:
 *   exp  = (hi >> 48) & 0x7FFF          (biased exponent field)
 *   sig  = (hi & 0x0000FFFFFFFFFFFF) | lo   (significand, != 0 test)
 *   quiet bit = bit 47 of hi; sign = bit 63 of hi.
 * ------------------------------------------------------------------- */
int zc_f128_classify(ZeroCCCompiler *c, int addr, int which) {
    int lo = zc_f128_half(c, addr, 0);
    int hi = zc_f128_half(c, addr, 1);
    int t_exp = zc_alloc_temp(c);
    int sh = zc_alloc_temp(c); ir_emit_mov_imm(c, sh, 48);
    ir_emit_shr(c, (uint32_t)t_exp, (uint32_t)hi, (uint32_t)sh);
    int m_exp = zc_alloc_temp(c); ir_emit_mov_imm(c, m_exp, 0x7FFF);
    ir_emit_and(c, (uint32_t)t_exp, (uint32_t)t_exp, (uint32_t)m_exp);
    int exp_max = zc_ovf_cmp_set_imm(c, t_exp, 0x7FFF, CC_EQ);
    if (which == ZC_F128_CLASS_ISFINITE) {
        int r = zc_alloc_temp(c);
        ir_emit_mov_imm(c, r, 1);
        int res = zc_alloc_temp(c);
        ir_emit_xor(c, (uint32_t)res, (uint32_t)exp_max, (uint32_t)r);
        return res;
    }
    if (which == ZC_F128_CLASS_ISNORMAL) {
        int exp_zero = zc_ovf_cmp_set_imm(c, t_exp, 0, CC_EQ);
        int nz = zc_alloc_temp(c);
        ir_emit_mov_imm(c, nz, 1);
        int not_zero = zc_alloc_temp(c);
        ir_emit_xor(c, (uint32_t)not_zero, (uint32_t)exp_zero, (uint32_t)nz);
        int not_max = zc_alloc_temp(c);
        ir_emit_xor(c, (uint32_t)not_max, (uint32_t)exp_max, (uint32_t)nz);
        return zc_ovf_and(c, not_zero, not_max);
    }
    if (which == ZC_F128_CLASS_SIGNBIT) {
        int sh63 = zc_alloc_temp(c); ir_emit_mov_imm(c, sh63, 63);
        int res = zc_alloc_temp(c);
        ir_emit_shr(c, (uint32_t)res, (uint32_t)hi, (uint32_t)sh63);
        return res;
    }
    int t_sig = zc_alloc_temp(c);
    int m_sig = zc_alloc_temp(c); ir_emit_mov_imm(c, m_sig, (int64_t)0x0000FFFFFFFFFFFFULL);
    ir_emit_and(c, (uint32_t)t_sig, (uint32_t)hi, (uint32_t)m_sig);
    ir_emit_or(c, (uint32_t)t_sig, (uint32_t)t_sig, (uint32_t)lo);
    int sig_nz = zc_ovf_cmp_set_imm(c, t_sig, 0, CC_NE);
    if (which == ZC_F128_CLASS_ISNAN) {
        return zc_ovf_and(c, exp_max, sig_nz);
    }
    if (which == ZC_F128_CLASS_ISINF) {
        int sig_z = zc_ovf_cmp_set_imm(c, t_sig, 0, CC_EQ);
        return zc_ovf_and(c, exp_max, sig_z);
    }
    /* ISSIGNALING: NaN with the quiet bit clear. */
    int t_q = zc_alloc_temp(c);
    int sh47 = zc_alloc_temp(c); ir_emit_mov_imm(c, sh47, 47);
    ir_emit_shr(c, (uint32_t)t_q, (uint32_t)hi, (uint32_t)sh47);
    int m1 = zc_alloc_temp(c); ir_emit_mov_imm(c, m1, 1);
    ir_emit_and(c, (uint32_t)t_q, (uint32_t)t_q, (uint32_t)m1);
    int quiet_clear = zc_ovf_cmp_set_imm(c, t_q, 0, CC_EQ);
    return zc_ovf_and(c, zc_ovf_and(c, exp_max, sig_nz), quiet_clear);
}

/* True when the AST node ref's semantic type is a quad-model
 * __float128 (the builtin argument handlers then take the object
 * path instead of the double-model path). */
bool zc_arg_is_f128(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (!zc_f128_active(c) || ref == AST_NULL) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    return ti && ti->is_float128;
}

bool lower_expr_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                        ZeroCCASTNode *node, const char *name,
                        int *out_temp) {
    if (!name || !out_temp) return false;
    ZeroCCASTNode *callee = zero_cc_ast_get(arena, node->left);
    bool callee_is_ident = (callee && callee->tag == NODE_IDENT);
    (void)callee_is_ident;
    if (zc_lower_builtin_grp1(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp2(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }


        /* C99 complex builtins (Sprint 115l): conj/conjf/conjl,
         * creal/crealf/creall, cimag/cimagf/cimagl - with or without the
         * __builtin_ prefix. GCC attaches matching user declarations to
         * these builtins and expands them inline (even at -O0): conj
         * negates the imaginary half, creal/cimag extract a half - no libm
         * call is emitted, so user-defined trap functions (and any host
         * math library) are never referenced. The bare names require a
         * known-complex argument, so a user-defined `int conj(int)` still
         * lowers as an ordinary call. */
        {
            int cx_kind = zc_cx_builtin_kind(name);
            if (cx_kind) {
                bool has_prefix = strncmp(name, "__builtin_", 10) == 0;
                ZeroCCASTNode *cx_node = zero_cc_ast_get(arena, node->right);
                size_t esz = 8;
                bool is_elem_fp = true, is_elem_u = false, cx_known = false;
                zc_cx_elem_info(c, cx_node, name, &esz, &is_elem_fp, &is_elem_u, &cx_known);
                if (!has_prefix && !cx_known) return false; /* not complex: ordinary call */
                int addr = lower_expr(c, arena, node->right);
                if (cx_kind != 1) {
                    /* creal/cimag: the requested half is a scalar result.
                     * Load only that half (the object may be volatile). */
                    int res = zc_alloc_temp(c);
                    int base = addr;
                    if (cx_kind == 3) {
                        int off = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off, (int)esz);
                        base = zc_alloc_temp(c);
                        ir_emit_add(c, base, addr, off);
                    }
                    if (is_elem_fp) {
                        if (esz == 4) ir_emit_vloadss(c, (uint32_t)res, (uint32_t)base);
                        else ir_emit_vloadsd(c, (uint32_t)res, (uint32_t)base);
                        c->last_expr_is_float = 1;
                    } else {
                        if (esz == 1) ir_emit_load_byte(c, res, base);
                        else if (esz == 2) ir_emit_load_16(c, res, base);
                        else if (esz == 4) ir_emit_load_32(c, res, base);
                        else ir_emit_deref(c, res, base);
                        if (!is_elem_u) {
                            if (esz == 1) ir_emit_sext(c, res, 8);
                            else if (esz == 2) ir_emit_sext(c, res, 16);
                            else if (esz == 4) ir_emit_sext(c, res, 32);
                        }
                        c->last_expr_is_float = 0;
                    }
                    *out_temp = res;
                    return true;
                }
                /* conj: load both halves, negate the imaginary, store pair. */
                int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                int off = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off, (int)esz);
                int la = zc_alloc_temp(c);
                ir_emit_add(c, la, addr, off);
                if (is_elem_fp) {
                    if (esz == 4) {
                        ir_emit_vloadss(c, (uint32_t)rh, (uint32_t)addr);
                        ir_emit_vloadss(c, (uint32_t)li, (uint32_t)la);
                    } else {
                        ir_emit_vloadsd(c, (uint32_t)rh, (uint32_t)addr);
                        ir_emit_vloadsd(c, (uint32_t)li, (uint32_t)la);
                    }
                } else {
                    if (esz == 1) {
                        ir_emit_load_byte(c, rh, addr);
                        ir_emit_load_byte(c, li, la);
                    } else if (esz == 2) {
                        ir_emit_load_16(c, rh, addr);
                        ir_emit_load_16(c, li, la);
                    } else if (esz == 4) {
                        ir_emit_load_32(c, rh, addr);
                        ir_emit_load_32(c, li, la);
                    } else {
                        ir_emit_deref(c, rh, addr);
                        ir_emit_deref(c, li, la);
                    }
                }
                int neg_li = zc_alloc_temp(c);
            if (is_elem_fp) {
                int zero_i = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero_i, 0);
                int zero_f = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                ir_emit_fsub(c, (uint32_t)neg_li, (uint32_t)zero_f, (uint32_t)li);
            } else {
                ir_emit_neg(c, neg_li, li);
            }

            size_t csz = esz * 2;
            c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
            c->current_stack_frame += (int32_t)csz;
            int32_t res_off = c->current_stack_frame;
            int res_addr = zc_alloc_temp(c);
            ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
            int off_m = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_m, (int)esz);
            int res_a2 = zc_alloc_temp(c);
            ir_emit_add(c, res_a2, res_addr, off_m);
            if (is_elem_fp) {
                if (esz == 4) {
                    ir_emit_vstoress(c, (uint32_t)res_addr, (uint32_t)rh);
                    ir_emit_vstoress(c, (uint32_t)res_a2, (uint32_t)neg_li);
                } else {
                    ir_emit_vstoresd(c, (uint32_t)res_addr, (uint32_t)rh);
                    ir_emit_vstoresd(c, (uint32_t)res_a2, (uint32_t)neg_li);
                }
            } else {
                if (esz == 1) {
                    ir_emit_store_byte(c, rh, res_addr);
                    ir_emit_store_byte(c, neg_li, res_a2);
                } else if (esz == 2) {
                    ir_emit_store_16(c, rh, res_addr);
                    ir_emit_store_16(c, neg_li, res_a2);
                } else if (esz == 4) {
                    ir_emit_store_32(c, rh, res_addr);
                    ir_emit_store_32(c, neg_li, res_a2);
                } else {
                    ir_emit_store_64(c, rh, res_addr);
                    ir_emit_store_64(c, neg_li, res_a2);
                }
            }
            c->last_expr_is_float = 0;
            *out_temp = res_addr;
            return true;
            }
        }

    if (zc_lower_builtin_grp3(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp4(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp5(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp6(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp7(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp8(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (zc_lower_builtin_grp9(c, arena, node, name, callee, callee_is_ident, out_temp)) {
        return true;
    }

    if (strncmp(name, "__builtin_zerocc_v", 18) == 0 &&
        zc_lower_simd_builtin(c, arena, node, name, out_temp)) {
        return true;
    }

    if (strncmp(name, "__builtin_zerocc_sve_", 21) == 0 &&
        zc_lower_sve_builtin(c, arena, node, name + 21, out_temp)) {
        return true;
    }

    if (strncmp(name, "__builtin_zerocc_rvv_", 21) == 0 &&
        zc_lower_rvv_builtin(c, arena, node, name + 21, out_temp)) {
        return true;
    }

    if (strncmp(name, "__builtin_zerocc_k", 18) == 0 &&
        zc_lower_kmask_builtin(c, arena, node, name + 17, out_temp)) {
        return true;
    }

    return false;
}
