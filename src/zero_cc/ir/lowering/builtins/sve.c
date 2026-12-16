/* AST lowering: ARM SVE builtins, split out of lowering/builtins/builtins.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/builtins/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/ir/lowering/builtins/sve_pred.h"


/* Lane count for an svpattern operand, which may be a runtime enum value
 * (svcnt*_pat / svptrue_pat wrappers pass it through). The pattern encoding
 * is an immediate in hardware, so resolve it scalarly against the all-lanes
 * count: VLn patterns cap at the vector length, MUL4/MUL3 round down,
 * POW2/ALL/other keep every lane (VL is a power of two in both modes). */
static int zc_sve_pat_count(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            int esz, ASTRef pat_ref) {
    int all = zc_alloc_temp(c);
    if (zc_simd_has_sve(c)) {
        ir_emit(c, (Instr){.op = OP_SVE_CNT, .temp_dest = (uint32_t)all,
                           .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                           .imm = esz, .imm64 = 31,
                           .flags_out = 0xFF, .flags_in = 0xFF});
    } else {
        ir_emit_mov_imm(c, all, 64 / (1 << esz));
    }
    int pat = lower_expr(c, arena, pat_ref);
    int count = zc_alloc_temp(c);
    ir_emit_mov_reg(c, count, all);
    for (int p = 1; p <= 13; p++) {
        int cand_val = (p <= 8) ? p : (16 << (p - 9));
        int p_imm = zc_alloc_temp(c);
        ir_emit_mov_imm(c, p_imm, p);
        ir_emit_cmp(c, pat, p_imm);
        int is_p = zc_alloc_temp(c);
        ir_emit_cond_set(c, is_p, CC_EQ);
        uint16_t l_skip = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)is_p, l_skip);
        int cand = zc_alloc_temp(c);
        ir_emit_mov_imm(c, cand, cand_val);
        ir_emit_cmp(c, cand, all);
        int lt = zc_alloc_temp(c);
        ir_emit_cond_set(c, lt, CC_LT);
        uint16_t l_keep = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)lt, l_keep);
        ir_emit_mov_reg(c, count, cand);
        ir_emit_label(c, l_keep);
        ir_emit_label(c, l_skip);
    }
    for (int p = 29; p <= 30; p++) {
        int p_imm = zc_alloc_temp(c);
        ir_emit_mov_imm(c, p_imm, p);
        ir_emit_cmp(c, pat, p_imm);
        int is_p = zc_alloc_temp(c);
        ir_emit_cond_set(c, is_p, CC_EQ);
        uint16_t l_skip = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)is_p, l_skip);
        int tmp = zc_alloc_temp(c);
        if (p == 29) {
            int neg4 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, neg4, -4);
            ir_emit_and(c, tmp, all, neg4);
        } else {
            int three = zc_alloc_temp(c);
            ir_emit_mov_imm(c, three, 3);
            int rem = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_MOD64, .temp_dest = (uint32_t)rem,
                               .temp_src1 = (uint32_t)all, .temp_src2 = (uint32_t)three,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit_sub(c, tmp, all, rem);
        }
        ir_emit_mov_reg(c, count, tmp);
        ir_emit_label(c, l_skip);
    }
    return count;
}

/* ---- Sprint 580 core math helpers ---- */

/* Emulation result init: _m keeps the merge source, _z/_x zero. */
static void zc_sve_emu_init(ZeroCCCompiler *c, int res_addr, int merge_addr, int merge_mode) {
    if (merge_mode == 1) {
        for (size_t i = 0; i < 16; i++) {
            int sa = zc_simd_lane_addr(c, merge_addr, i * 4);
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            int tmp = zc_alloc_temp(c);
            ir_emit_load_32(c, tmp, sa);
            ir_emit_store_32(c, tmp, da);
        }
    } else {
        int zt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zt, 0);
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            ir_emit_store_32(c, zt, da);
        }
    }
}

static int zc_sve_lane_load(ZeroCCCompiler *c, int addr, int i, int esz) {
    int la = zc_simd_lane_addr(c, addr, (size_t)i * (1u << esz));
    int v = zc_alloc_temp(c);
    if (esz == 0) ir_emit_load_byte(c, v, la);
    else if (esz == 1) ir_emit_load_16(c, v, la);
    else if (esz == 2) ir_emit_load_32(c, v, la);
    else ir_emit_deref(c, v, la);
    return v;
}

static void zc_sve_lane_store(ZeroCCCompiler *c, int addr, int i, int esz, int v) {
    int la = zc_simd_lane_addr(c, addr, (size_t)i * (1u << esz));
    if (esz == 0) ir_emit_store_byte(c, v, la);
    else if (esz == 1) ir_emit_store_16(c, v, la);
    else if (esz == 2) ir_emit_store_32(c, v, la);
    else ir_emit_store_64(c, v, la);
}

static int zc_sve_lane_sext(ZeroCCCompiler *c, int v, int esz) {
    if (esz == 3) return v;
    Opcode ext = (esz == 0) ? OP_SEXT8 : (esz == 1) ? OP_SEXT16 : OP_SEXT32;
    int r = zc_alloc_temp(c);
    ir_emit(c, (Instr){.op = ext, .temp_dest = (uint32_t)r, .temp_src1 = (uint32_t)v,
                       .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
    return r;
}

static int zc_sve_imm(ZeroCCCompiler *c, int64_t v) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, v);
    return t;
}

/* Count leading zeros of the low `width` bits (width when value is 0). */
static int zc_sve_emu_clz(ZeroCCCompiler *c, int v, int width) {
    int x = zc_alloc_temp(c);
    if (width < 64) {
        int mask = zc_sve_imm(c, (int64_t)((1ULL << width) - 1ULL));
        ir_emit_and(c, x, v, mask);
    } else {
        ir_emit_mov_reg(c, x, v);
    }
    int n = zc_sve_imm(c, width);
    for (int s = 32; s >= 1; s >>= 1) {
        if (s >= width) continue;
        int y = zc_alloc_temp(c);
        ir_emit_shr(c, y, x, zc_sve_imm(c, s));
        uint16_t l_skip = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)y, l_skip);
        ir_emit_sub(c, n, n, zc_sve_imm(c, s));
        ir_emit_mov_reg(c, x, y);
        ir_emit_label(c, l_skip);
    }
    uint16_t l_done = (uint16_t)c->ir.next_label++;
    ir_emit_je(c, (uint32_t)x, l_done);
    ir_emit_sub(c, n, n, zc_sve_imm(c, 1));
    ir_emit_label(c, l_done);
    return n;
}

static int zc_sve_emu_popcnt(ZeroCCCompiler *c, int v, int width) {
    int x = zc_alloc_temp(c);
    if (width < 64) {
        int mask = zc_sve_imm(c, (int64_t)((1ULL << width) - 1ULL));
        ir_emit_and(c, x, v, mask);
    } else {
        ir_emit_mov_reg(c, x, v);
    }
    /* SWAR popcount over 64 bits. */
    int t = zc_alloc_temp(c);
    ir_emit_shr(c, t, x, zc_sve_imm(c, 1));
    ir_emit_and(c, t, t, zc_sve_imm(c, (int64_t)0x5555555555555555ULL));
    ir_emit_sub(c, x, x, t);
    ir_emit_shr(c, t, x, zc_sve_imm(c, 2));
    ir_emit_and(c, x, x, zc_sve_imm(c, (int64_t)0x3333333333333333ULL));
    ir_emit_and(c, t, t, zc_sve_imm(c, (int64_t)0x3333333333333333ULL));
    ir_emit_add(c, x, x, t);
    ir_emit_shr(c, t, x, zc_sve_imm(c, 4));
    ir_emit_add(c, x, x, t);
    ir_emit_and(c, x, x, zc_sve_imm(c, (int64_t)0x0F0F0F0F0F0F0F0FULL));
    ir_emit_mul(c, x, x, zc_sve_imm(c, (int64_t)0x0101010101010101ULL));
    int r = zc_alloc_temp(c);
    ir_emit_shr(c, r, x, zc_sve_imm(c, 56));
    return r;
}

/* High 64 bits of the unsigned 64x64 product, via 32-bit limbs. */
static int zc_sve_emu_umulh64(ZeroCCCompiler *c, int a, int b) {
    int m32 = zc_sve_imm(c, 0xFFFFFFFFLL);
    int a_lo = zc_alloc_temp(c), b_lo = zc_alloc_temp(c);
    int a_hi = zc_alloc_temp(c), b_hi = zc_alloc_temp(c);
    ir_emit_and(c, a_lo, a, m32);
    ir_emit_and(c, b_lo, b, m32);
    ir_emit_shr(c, a_hi, a, zc_sve_imm(c, 32));
    ir_emit_shr(c, b_hi, b, zc_sve_imm(c, 32));
    int p0 = zc_alloc_temp(c), p1 = zc_alloc_temp(c);
    int p2 = zc_alloc_temp(c), p3 = zc_alloc_temp(c);
    ir_emit_mul(c, p0, a_lo, b_lo);
    ir_emit_mul(c, p1, a_lo, b_hi);
    ir_emit_mul(c, p2, a_hi, b_lo);
    ir_emit_mul(c, p3, a_hi, b_hi);
    int carry = zc_alloc_temp(c), t = zc_alloc_temp(c);
    ir_emit_shr(c, carry, p0, zc_sve_imm(c, 32));
    ir_emit_and(c, t, p1, m32);
    ir_emit_add(c, carry, carry, t);
    ir_emit_and(c, t, p2, m32);
    ir_emit_add(c, carry, carry, t);
    int hi = zc_alloc_temp(c);
    ir_emit_shr(c, t, p1, zc_sve_imm(c, 32));
    ir_emit_add(c, hi, p3, t);
    ir_emit_shr(c, t, p2, zc_sve_imm(c, 32));
    ir_emit_add(c, hi, hi, t);
    ir_emit_shr(c, t, carry, zc_sve_imm(c, 32));
    ir_emit_add(c, hi, hi, t);
    return hi;
}

static int zc_sve_emu_isnan_bits(ZeroCCCompiler *c, int bits, int esz) {
    int exp_mask = (esz == 2) ? 0x7F800000 : 0;
    int r = zc_alloc_temp(c);
    if (esz == 2) {
        int e = zc_alloc_temp(c), m = zc_alloc_temp(c);
        ir_emit_and(c, e, bits, zc_sve_imm(c, exp_mask));
        ir_emit_cmp(c, (uint32_t)e, (uint32_t)zc_sve_imm(c, exp_mask));
        int e_all = zc_alloc_temp(c);
        ir_emit_cond_set(c, e_all, CC_EQ);
        ir_emit_and(c, m, bits, zc_sve_imm(c, 0x7FFFFF));
        ir_emit_cmp_zero(c, (uint32_t)m);
        int m_nz = zc_alloc_temp(c);
        ir_emit_cond_set(c, m_nz, CC_NE);
        ir_emit_and(c, r, e_all, m_nz);
    } else {
        int e = zc_alloc_temp(c), m = zc_alloc_temp(c);
        ir_emit_and(c, e, bits, zc_sve_imm(c, (int64_t)0x7FF0000000000000ULL));
        ir_emit_cmp(c, (uint32_t)e, (uint32_t)zc_sve_imm(c, (int64_t)0x7FF0000000000000ULL));
        int e_all = zc_alloc_temp(c);
        ir_emit_cond_set(c, e_all, CC_EQ);
        ir_emit_and(c, m, bits, zc_sve_imm(c, (int64_t)0x000FFFFFFFFFFFFFULL));
        ir_emit_cmp_zero(c, (uint32_t)m);
        int m_nz = zc_alloc_temp(c);
        ir_emit_cond_set(c, m_nz, CC_NE);
        ir_emit_and(c, r, e_all, m_nz);
    }
    return r;
}

/* Default Arm FP ordering for a reduction pair: signaling NaNs precede
 * quiet NaNs, with the left operand first within each NaN class. */
static int zc_sve_red_nan_rank(ZeroCCCompiler *c, int word, int abs_mask,
                               int inf, int quiet) {
    int abs = zc_alloc_temp(c), nan = zc_alloc_temp(c);
    ir_emit_and(c, abs, word, abs_mask);
    ir_emit_cmp(c, abs, inf);
    ir_emit_cond_set(c, nan, CC_GT);
    int q = zc_alloc_temp(c), s = zc_alloc_temp(c), rank = zc_alloc_temp(c);
    ir_emit_and(c, q, word, quiet);
    ir_emit_cmp_zero(c, q);
    ir_emit_cond_set(c, s, CC_EQ);
    ir_emit_and(c, s, s, nan);
    ir_emit_add(c, rank, nan, s);
    return rank;
}

/* A signed compare of these keys orders non-NaN IEEE values and places
 * -0 below +0. Keep all pair intermediates as bits, not widened floats. */
static int zc_sve_red_order_key(ZeroCCCompiler *c, int word, int abs_mask, int esz) {
    int signed_word = zc_sve_lane_sext(c, word, esz);
    int sign = zc_alloc_temp(c), flip = zc_alloc_temp(c), key = zc_alloc_temp(c);
    ir_emit_sar(c, sign, signed_word, zc_sve_imm(c, 63));
    ir_emit_and(c, flip, sign, abs_mask);
    ir_emit_xor(c, key, signed_word, flip);
    return key;
}

static int zc_sve_red_fp_pair(ZeroCCCompiler *c, int left, int right, int esz,
                              int abs_mask, int inf, int quiet, bool is_max) {
    int a = zc_sve_red_nan_rank(c, left, abs_mask, inf, quiet);
    int b = zc_sve_red_nan_rank(c, right, abs_mask, inf, quiet);
    int either = zc_alloc_temp(c), pick = zc_alloc_temp(c), result = zc_alloc_temp(c);
    uint16_t l_number = (uint16_t)c->ir.next_label++;
    uint16_t l_quiet = (uint16_t)c->ir.next_label++;
    uint16_t l_done = (uint16_t)c->ir.next_label++;
    ir_emit_mov_reg(c, result, left);
    ir_emit_or(c, either, a, b);
    ir_emit_je(c, either, l_number);
    ir_emit_cmp(c, b, a);
    ir_emit_cond_set(c, pick, CC_GT);
    ir_emit_je(c, pick, l_quiet);
    ir_emit_mov_reg(c, result, right);
    ir_emit_label(c, l_quiet);
    ir_emit_or(c, result, result, quiet);
    ir_emit_jmp(c, l_done);
    ir_emit_label(c, l_number);
    int ka = zc_sve_red_order_key(c, left, abs_mask, esz);
    int kb = zc_sve_red_order_key(c, right, abs_mask, esz);
    ir_emit_cmp(c, kb, ka);
    ir_emit_cond_set(c, pick, is_max ? CC_GT : CC_LT);
    ir_emit_je(c, pick, l_done);
    ir_emit_mov_reg(c, result, right);
    ir_emit_label(c, l_done);
    return result;
}

static int zc_sve_emu_fp_minmaxv(ZeroCCCompiler *c, int pg, int addr, int esz,
                                 bool is_max) {
    int lanes = 64 >> esz;
    uint64_t inf_bits = esz == 2 ? 0x7f800000ULL : 0x7ff0000000000000ULL;
    uint64_t sign = esz == 2 ? 0x80000000ULL : 0x8000000000000000ULL;
    int abs_mask = zc_sve_imm(c, (int64_t)(sign - 1));
    int inf = zc_sve_imm(c, (int64_t)inf_bits);
    int quiet = zc_sve_imm(c, esz == 2 ? 0x400000 : (1LL << 51));
    int identity = zc_sve_imm(c, (int64_t)(inf_bits | (is_max ? sign : 0)));
    int words[16];
    for (int i = 0; i < lanes; i++) {
        int bit = zc_alloc_temp(c);
        ir_emit_and(c, bit, pg, zc_sve_imm(c, 1LL << i));
        words[i] = zc_alloc_temp(c);
        ir_emit_mov_reg(c, words[i], identity);
        uint16_t l_masked = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, bit, l_masked);
        ir_emit_mov_reg(c, words[i], zc_sve_lane_load(c, addr, i, esz));
        ir_emit_label(c, l_masked);
    }
    /* FMINV/FMAXV reduce adjacent pairs recursively; a serial fold can
     * select a different payload when multiple lanes contain NaNs. */
    for (int step = 1; step < lanes; step *= 2) {
        for (int i = 0; i < lanes; i += 2 * step) {
            words[i] = zc_sve_red_fp_pair(c, words[i], words[i + step], esz,
                                          abs_mask, inf, quiet, is_max);
        }
    }
    int slot = zc_simd_alloc_res128(c, NULL);
    int res = zc_alloc_temp(c);
    if (esz == 2) {
        ir_emit_store_32(c, words[0], slot);
        ir_emit_vloadss(c, res, slot);
    } else {
        ir_emit_store_64(c, words[0], slot);
        ir_emit_vloadsd(c, res, slot);
    }
    return res;
}

/* Lower `__builtin_zerocc_sve_*` ARM SVE / SVE2 intrinsic helpers. */
bool zc_lower_sve_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCASTNode *node, const char *sve_name,
                                 int *out_temp) {
    ASTRef arg0_ref = node->right;
    ZeroCCASTNode *arg0 = arg0_ref ? zero_cc_ast_get(arena, arg0_ref) : NULL;
    ASTRef arg1_ref = arg0 ? arg0->next : AST_NULL;
    ZeroCCASTNode *arg1 = arg1_ref ? zero_cc_ast_get(arena, arg1_ref) : NULL;
    ASTRef arg2_ref = arg1 ? arg1->next : AST_NULL;
    ZeroCCASTNode *arg2 = arg2_ref ? zero_cc_ast_get(arena, arg2_ref) : NULL;
    ASTRef arg3_ref = arg2 ? arg2->next : AST_NULL;
    ZeroCCASTNode *arg3 = arg3_ref ? zero_cc_ast_get(arena, arg3_ref) : NULL;
    ASTRef arg4_ref = arg3 ? arg3->next : AST_NULL;
    ZeroCCASTNode *arg4 = arg4_ref ? zero_cc_ast_get(arena, arg4_ref) : NULL;
    ASTRef arg5_ref = arg4 ? arg4->next : AST_NULL;
    ZeroCCASTNode *arg5 = arg5_ref ? zero_cc_ast_get(arena, arg5_ref) : NULL;
    ASTRef arg6_ref = arg5 ? arg5->next : AST_NULL;
    ZeroCCASTNode *arg6 = arg6_ref ? zero_cc_ast_get(arena, arg6_ref) : NULL;
    ASTRef arg7_ref = arg6 ? arg6->next : AST_NULL;
    (void)arg3; (void)arg4;
    c->expr.is_float = 0;

    if (strcmp(sve_name, "plog") == 0) return zc_sve_plog_lower(c, arena, (int)zc_get_imm_arg(arena, arg0_ref), (int)zc_get_imm_arg(arena, arg1_ref), arg2_ref, arg3_ref, arg4_ref, out_temp);

    if (strcmp(sve_name, "ptrue") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int count = zc_sve_pat_count(c, arena, esz, arg1_ref);
        if (zc_simd_has_sve(c)) {
            int zero = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero, 0);
            ir_emit(c, (Instr){.op = OP_SVE_WHILELT, .temp_dest = TEMP_NONE,
                               .temp_src1 = (uint32_t)zero, .temp_src2 = (uint32_t)count,
                               .imm = esz, .imm64 = 0 | (3 << 8),
                               .cond = 1, .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = zc_sve_pred_spill(c, 1);
            return true;
        }
        int res = zc_alloc_temp(c);
        ir_emit_mov_imm(c, res, 0);
        int max_lanes = 64 / (1 << esz);
        for (int i = 0; i < max_lanes; i++) {
            int i_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, i_t, i);
            ir_emit_cmp(c, i_t, count);
            int lt = zc_alloc_temp(c);
            ir_emit_cond_set(c, lt, CC_LT);
            uint16_t l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)lt, l_skip);
            int bit = zc_alloc_temp(c);
            ir_emit_mov_imm(c, bit, (int64_t)(1ULL << i));
            ir_emit_or(c, res, res, bit);
            ir_emit_label(c, l_skip);
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "pfalse") == 0) {
        int res = zc_alloc_temp(c);
        ir_emit_mov_imm(c, res, 0);
        if (zc_simd_has_sve(c)) {
            ir_emit(c, (Instr){.op = OP_SVE_PFALSE, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = zc_sve_pred_spill(c, 1);
            return true;
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "cnt") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        *out_temp = zc_sve_pat_count(c, arena, esz, arg1_ref);
        return true;
    }

    if (strcmp(sve_name, "while") == 0) {
        /* (esz, kind, opw, a, b): kind 0 lt, 1 le, 2 gt, 3 ge, 4 lo, 5 ls,
         * 6 hi, 7 hs; opw 2 = 32-bit operands, 3 = 64-bit. Lane i is active
         * when a + i <cmp> b. gt/ge/hi/hs emit as NOT of le/lt/ls/lo so only
         * SVE1 encodings are used (whilege/gt are SVE2 forms). */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int kind = (int)zc_get_imm_arg(arena, arg1_ref);
        int opw = (int)zc_get_imm_arg(arena, arg2_ref);
        int t1 = lower_expr(c, arena, arg3_ref);
        int t2 = lower_expr(c, arena, arg4_ref);
        if (zc_simd_has_sve(c)) {
            if (kind == 2 || kind == 3 || kind == 6 || kind == 7) zc_sve_all_true(c);
            ir_emit(c, (Instr){.op = OP_SVE_WHILELT, .temp_dest = TEMP_NONE,
                               .temp_src1 = (uint32_t)t1, .temp_src2 = (uint32_t)t2,
                               .imm = esz, .imm64 = kind | (opw << 8),
                               .cond = 1, .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = zc_sve_pred_spill(c, 1);
            return true;
        }
        int res = zc_alloc_temp(c);
        int max_lanes = 64 / (1 << esz);
        ir_emit_mov_imm(c, res, 0);
        /* Up-counting W forms wrap at 32 bits and stop at the first false
         * comparison, even if a later lane would compare true after wrap. */
        bool prefix_w = opw == 2 && (kind == 0 || kind == 1 || kind == 4 || kind == 5);
        int word_mask = prefix_w && kind >= 4 ? zc_sve_imm(c, UINT32_MAX) : TEMP_NONE;
        uint16_t l_done = prefix_w ? (uint16_t)c->ir.next_label++ : 0;
        for (int i = 0; i < max_lanes; i++) {
            int t_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, t_i, i);
            int sum_t = zc_alloc_temp(c);
            ir_emit_add(c, sum_t, t1, t_i);
            if (prefix_w) {
                if (kind >= 4) ir_emit_and(c, sum_t, sum_t, word_mask);
                else sum_t = zc_sve_lane_sext(c, sum_t, 2);
            }
            ir_emit_cmp(c, sum_t, t2);
            int cc = (kind == 0) ? CC_LT : (kind == 1) ? CC_LE :
                     (kind == 2) ? CC_GT : (kind == 3) ? CC_GE :
                     (kind == 4) ? CC_FLT_LT : (kind == 5) ? CC_FLT_LE :
                     (kind == 6) ? CC_FLT_GT : CC_FLT_GE;
            int c_res = zc_alloc_temp(c);
            ir_emit_cond_set(c, c_res, cc);
            uint16_t l_skip = prefix_w ? l_done : (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)c_res, l_skip);
            int bit_val = zc_alloc_temp(c);
            ir_emit_mov_imm(c, bit_val, (int64_t)(1ULL << i));
            ir_emit_or(c, res, res, bit_val);
            if (!prefix_w) ir_emit_label(c, l_skip);
        }
        if (prefix_w) ir_emit_label(c, l_done);
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "ld1") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int pg = lower_expr(c, arena, arg1_ref);
        int ptr = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int vt = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load_p(c, vt, ptr, esz, 1);
            zc_sve_emit_store(c, res_addr, vt, esz);
        } else {
            int zt = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zt, 0);
            for (size_t i = 0; i < 16; i++) {
                int da = zc_simd_lane_addr(c, res_addr, i * 4);
                ir_emit_store_32(c, zt, da);
            }
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int src_elem = zc_simd_lane_addr(c, ptr, (size_t)i * elem_size);
                int dst_elem = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int val_t = zc_alloc_temp(c);
                if (elem_size == 1) { ir_emit_load_byte(c, val_t, src_elem); ir_emit_store_byte(c, val_t, dst_elem); }
                else if (elem_size == 2) { ir_emit_load_16(c, val_t, src_elem); ir_emit_store_16(c, val_t, dst_elem); }
                else if (elem_size == 4) { ir_emit_load_32(c, val_t, src_elem); ir_emit_store_32(c, val_t, dst_elem); }
                else { ir_emit_deref(c, val_t, src_elem); ir_emit_store_64(c, val_t, dst_elem); }
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "st1") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int pg = lower_expr(c, arena, arg1_ref);
        int ptr = lower_expr(c, arena, arg2_ref);
        int data_addr = lower_expr(c, arena, arg3_ref);
        if (zc_simd_has_sve(c)) {
            int vt = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load(c, vt, data_addr, esz);
            zc_sve_emit_store_p(c, ptr, vt, esz, 1);
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int src_elem = zc_simd_lane_addr(c, data_addr, (size_t)i * elem_size);
                int dst_elem = zc_simd_lane_addr(c, ptr, (size_t)i * elem_size);
                int val_t = zc_alloc_temp(c);
                if (elem_size == 1) { ir_emit_load_byte(c, val_t, src_elem); ir_emit_store_byte(c, val_t, dst_elem); }
                else if (elem_size == 2) { ir_emit_load_16(c, val_t, src_elem); ir_emit_store_16(c, val_t, dst_elem); }
                else if (elem_size == 4) { ir_emit_load_32(c, val_t, src_elem); ir_emit_store_32(c, val_t, dst_elem); }
                else { ir_emit_deref(c, val_t, src_elem); ir_emit_store_64(c, val_t, dst_elem); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = 0;
        return true;
    }

    if (strcmp(sve_name, "dup") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int val_t = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        int elem_size = 1 << esz;
        int lanes = 64 / elem_size;
        for (int i = 0; i < lanes; i++) {
            int dst_elem = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
            if (elem_size == 1) ir_emit_store_byte(c, val_t, dst_elem);
            else if (elem_size == 2) ir_emit_store_16(c, val_t, dst_elem);
            else if (elem_size == 4) ir_emit_store_32(c, val_t, dst_elem);
            else ir_emit_store_64(c, val_t, dst_elem);
        }
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "dup_f32") == 0) {
        int val_t = lower_expr(c, arena, arg0_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        for (int i = 0; i < 16; i++) {
            int dst_elem = zc_simd_lane_addr(c, res_addr, (size_t)i * 4);
            ir_emit_vstoress(c, dst_elem, val_t);
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "dup_f64") == 0) {
        int val_t = lower_expr(c, arena, arg0_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        for (int i = 0; i < 8; i++) {
            int dst_elem = zc_simd_lane_addr(c, res_addr, (size_t)i * 8);
            ir_emit_vstoresd(c, dst_elem, val_t);
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "add") == 0 || strcmp(sve_name, "sub") == 0 ||
        strcmp(sve_name, "mul") == 0 || strcmp(sve_name, "div") == 0) {
        Opcode op = (strcmp(sve_name, "add") == 0) ? OP_SVE_ADD :
                    (strcmp(sve_name, "sub") == 0) ? OP_SVE_SUB :
                    (strcmp(sve_name, "mul") == 0) ? OP_SVE_MUL : OP_SVE_DIV;
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg1_ref);
        int merge_mode = (int)zc_get_imm_arg(arena, arg2_ref);
        int pg = lower_expr(c, arena, arg3_ref);
        int a_addr = lower_expr(c, arena, arg4_ref);
        int b_addr = lower_expr(c, arena, arg5_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);

        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            /* Zeroing form: a zeroing load of the first operand leaves inactive lanes 0. */
            if (merge_mode == 1) zc_sve_emit_load(c, va, a_addr, esz);
            else zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            zc_sve_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = is_fp, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            if (merge_mode == 1) {
                for (size_t i = 0; i < 16; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, i * 4);
                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                    int tmp = zc_alloc_temp(c);
                    ir_emit_load_32(c, tmp, sa);
                    ir_emit_store_32(c, tmp, da);
                }
            } else {
                int zt = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zt, 0);
                for (size_t i = 0; i < 16; i++) {
                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                    ir_emit_store_32(c, zt, da);
                }
            }
            int alu = (op == OP_SVE_ADD) ? 0 : (op == OP_SVE_SUB) ? 1 : (op == OP_SVE_MUL) ? 2 : 3;
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                if (is_fp) {
                    if (elem_size == 4) {
                        ir_emit_vloadss(c, va, la); ir_emit_vloadss(c, vb, lb);
                        if (alu == 0)      ir_emit_fadd(c, vr, va, vb);
                        else if (alu == 1) ir_emit_fsub(c, vr, va, vb);
                        else if (alu == 2) ir_emit_fmul(c, vr, va, vb);
                        else               ir_emit_fdiv(c, vr, va, vb);
                        ir_emit_vstoress(c, lr, vr);
                    } else {
                        ir_emit_vloadsd(c, va, la); ir_emit_vloadsd(c, vb, lb);
                        if (alu == 0)      ir_emit_fadd(c, vr, va, vb);
                        else if (alu == 1) ir_emit_fsub(c, vr, va, vb);
                        else if (alu == 2) ir_emit_fmul(c, vr, va, vb);
                        else               ir_emit_fdiv(c, vr, va, vb);
                        ir_emit_vstoresd(c, lr, vr);
                    }
                } else {
                    if (elem_size == 1) {
                        ir_emit_load_byte(c, va, la); ir_emit_load_byte(c, vb, lb);
                        if (alu == 0)      ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        else               ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_byte(c, vr, lr);
                    } else if (elem_size == 2) {
                        ir_emit_load_16(c, va, la); ir_emit_load_16(c, vb, lb);
                        if (alu == 0)      ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else               ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_16(c, vr, lr);
                    } else if (elem_size == 4) {
                        ir_emit_load_32(c, va, la); ir_emit_load_32(c, vb, lb);
                        if (alu == 0)      ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else               ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_32(c, vr, lr);
                    } else {
                        ir_emit_deref(c, va, la); ir_emit_deref(c, vb, lb);
                        if (alu == 0)      ir_emit_add(c, vr, va, vb);
                        else if (alu == 1) ir_emit_sub(c, vr, va, vb);
                        else               ir_emit_mul(c, vr, va, vb);
                        ir_emit_store_64(c, vr, lr);
                    }
                }
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "and") == 0 || strcmp(sve_name, "orr") == 0 ||
        strcmp(sve_name, "eor") == 0 || strcmp(sve_name, "bic") == 0) {
        /* (esz, merge_mode, pg, a, b), same shape as the arithmetic builtins. */
        Opcode op = (strcmp(sve_name, "and") == 0) ? OP_SVE_AND :
                    (strcmp(sve_name, "orr") == 0) ? OP_SVE_ORR :
                    (strcmp(sve_name, "eor") == 0) ? OP_SVE_EOR : OP_SVE_BIC;
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int merge_mode = (int)zc_get_imm_arg(arena, arg1_ref);
        int pg = lower_expr(c, arena, arg2_ref);
        int a_addr = lower_expr(c, arena, arg3_ref);
        int b_addr = lower_expr(c, arena, arg4_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            if (merge_mode == 1) zc_sve_emit_load(c, va, a_addr, esz);
            else zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            zc_sve_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = 2, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            if (merge_mode == 1) {
                for (size_t i = 0; i < 16; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, i * 4);
                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                    int tmp = zc_alloc_temp(c);
                    ir_emit_load_32(c, tmp, sa);
                    ir_emit_store_32(c, tmp, da);
                }
            } else {
                int zt = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zt, 0);
                for (size_t i = 0; i < 16; i++) {
                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                    ir_emit_store_32(c, zt, da);
                }
            }
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                if (elem_size == 1) { ir_emit_load_byte(c, va, la); ir_emit_load_byte(c, vb, lb); }
                else if (elem_size == 2) { ir_emit_load_16(c, va, la); ir_emit_load_16(c, vb, lb); }
                else if (elem_size == 4) { ir_emit_load_32(c, va, la); ir_emit_load_32(c, vb, lb); }
                else { ir_emit_deref(c, va, la); ir_emit_deref(c, vb, lb); }
                if (op == OP_SVE_AND)      ir_emit_and(c, vr, va, vb);
                else if (op == OP_SVE_ORR) ir_emit_or(c, vr, va, vb);
                else if (op == OP_SVE_EOR) ir_emit_xor(c, vr, va, vb);
                else { int nb = zc_alloc_temp(c); ir_emit_not(c, nb, vb); ir_emit_and(c, vr, va, nb); }
                if (elem_size == 1) ir_emit_store_byte(c, vr, lr);
                else if (elem_size == 2) ir_emit_store_16(c, vr, lr);
                else if (elem_size == 4) ir_emit_store_32(c, vr, lr);
                else ir_emit_store_64(c, vr, lr);
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "sel") == 0) {
        /* (esz, pg, a, b): active lanes from a, inactive from b. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int pg = lower_expr(c, arena, arg1_ref);
        int a_addr = lower_expr(c, arena, arg2_ref);
        int b_addr = lower_expr(c, arena, arg3_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load(c, va, a_addr, esz);
            zc_sve_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = OP_SVE_SEL, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (size_t i = 0; i < 16; i++) {
                int sb = zc_simd_lane_addr(c, b_addr, i * 4);
                int da = zc_simd_lane_addr(c, res_addr, i * 4);
                int tmp = zc_alloc_temp(c);
                ir_emit_load_32(c, tmp, sb);
                ir_emit_store_32(c, tmp, da);
            }
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c);
                if (elem_size == 1) { ir_emit_load_byte(c, va, la); ir_emit_store_byte(c, va, lr); }
                else if (elem_size == 2) { ir_emit_load_16(c, va, la); ir_emit_store_16(c, va, lr); }
                else if (elem_size == 4) { ir_emit_load_32(c, va, la); ir_emit_store_32(c, va, lr); }
                else { ir_emit_deref(c, va, la); ir_emit_store_64(c, va, lr); }
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "cmp") == 0) {
        /* (esz, cond, kind, pg, a, b): cond 0 eq, 1 gt, 2 ne, 3 ge, 4 lt,
         * 5 le; kind 0 signed, 1 float, 2 unsigned. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int cond = (int)zc_get_imm_arg(arena, arg1_ref);
        int kind = (int)zc_get_imm_arg(arena, arg2_ref);
        int pg = lower_expr(c, arena, arg3_ref);
        int a_addr = lower_expr(c, arena, arg4_ref);
        int b_addr = lower_expr(c, arena, arg5_ref);
        int res = zc_alloc_temp(c);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load(c, va, a_addr, esz);
            zc_sve_emit_load(c, vb, b_addr, esz);
            /* Governing predicate P1, result predicate P2 (cond = pg | pd << 4). */
            ir_emit(c, (Instr){.op = OP_SVE_CMP, .temp_dest = (uint32_t)res,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz,
                               .imm64 = (int64_t)(cond | ((kind == 1) << 8) | ((kind == 2) << 9)),
                               .cond = (uint8_t)(1 | (2 << 4)),
                               .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = zc_sve_pred_spill(c, 2);
            return true;
        } else {
            ir_emit_mov_imm(c, res, 0);
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                int c_res = zc_alloc_temp(c);
                if (kind == 1) {
                    if (elem_size == 4) {
                        ir_emit_vloadss(c, va, la); ir_emit_vloadss(c, vb, lb);
                    } else {
                        ir_emit_vloadsd(c, va, la); ir_emit_vloadsd(c, vb, lb);
                    }
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    int cc = (cond == 0) ? CC_EQ : (cond == 2) ? CC_NE :
                             (cond == 1) ? CC_FLT_GT : (cond == 3) ? CC_FLT_GE :
                             (cond == 4) ? CC_FLT_LT : CC_FLT_LE;
                    ir_emit_cond_set(c, c_res, cc);
                } else {
                    if (elem_size == 1) { ir_emit_load_byte(c, va, la); ir_emit_load_byte(c, vb, lb); }
                    else if (elem_size == 2) { ir_emit_load_16(c, va, la); ir_emit_load_16(c, vb, lb); }
                    else if (elem_size == 4) { ir_emit_load_32(c, va, la); ir_emit_load_32(c, vb, lb); }
                    else { ir_emit_deref(c, va, la); ir_emit_deref(c, vb, lb); }
                    if (kind == 0 && elem_size < 8) {
                        Opcode ext = (elem_size == 1) ? OP_SEXT8 :
                                     (elem_size == 2) ? OP_SEXT16 : OP_SEXT32;
                        ir_emit(c, (Instr){.op = ext, .temp_dest = (uint32_t)va, .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit(c, (Instr){.op = ext, .temp_dest = (uint32_t)vb, .temp_src1 = (uint32_t)vb, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                    }
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    int cc;
                    if (kind == 2) {
                        cc = (cond == 0) ? CC_EQ : (cond == 2) ? CC_NE :
                             (cond == 1) ? CC_FLT_GT : (cond == 3) ? CC_FLT_GE :
                             (cond == 4) ? CC_FLT_LT : CC_FLT_LE;
                    } else {
                        cc = (cond == 0) ? CC_EQ : (cond == 2) ? CC_NE :
                             (cond == 1) ? CC_GT : (cond == 3) ? CC_GE :
                             (cond == 4) ? CC_LT : CC_LE;
                    }
                    ir_emit_cond_set(c, c_res, cc);
                }
                ir_emit_je(c, (uint32_t)c_res, l_skip);
                ir_emit_or(c, res, res, mask_t);
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "red") == 0) {
        /* (esz, kind, pg, a): kind 0 saddv, 1 uaddv, 2 smaxv, 3 sminv,
         * 4 umaxv, 5 uminv, 6 faddv, 7 fmaxv, 8 fminv. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int kind = (int)zc_get_imm_arg(arena, arg1_ref);
        int pg = lower_expr(c, arena, arg2_ref);
        int a_addr = lower_expr(c, arena, arg3_ref);
        int is_fp = kind >= 6;
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c);
            int vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            if (kind <= 1 || kind == 6) {
                ir_emit(c, (Instr){.op = OP_SVE_ADDV, .temp_dest = (uint32_t)vr,
                                   .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE,
                                   .imm = esz, .imm64 = is_fp,
                                   .cond = (uint8_t)(1 | ((kind == 1) << 4)),
                                   .flags_out = 0xFF, .flags_in = 0xFF});
            } else {
                Opcode op = (kind == 2) ? OP_SVE_SMAXV : (kind == 3) ? OP_SVE_SMINV :
                            (kind == 4) ? OP_SVE_UMAXV : (kind == 5) ? OP_SVE_UMINV :
                            (kind == 7) ? OP_SVE_FMAXV : OP_SVE_FMINV;
                ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                                   .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE,
                                   .imm = esz, .imm64 = is_fp, .cond = 1,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
            }
            if (is_fp) {
                c->expr.is_float = 1;
                *out_temp = vr;
            } else {
                int slot = zc_simd_alloc_res128(c, NULL);
                ir_emit_vstoresd(c, slot, vr);
                int gpr_res = zc_alloc_temp(c);
                if (kind <= 1 || esz == 3) {
                    ir_emit_deref(c, gpr_res, slot);
                } else if (esz == 0) {
                    ir_emit_load_byte(c, gpr_res, slot);
                    if (kind <= 3) ir_emit(c, (Instr){.op = OP_SEXT8, .temp_dest = (uint32_t)gpr_res, .temp_src1 = (uint32_t)gpr_res, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                } else if (esz == 1) {
                    ir_emit_load_16(c, gpr_res, slot);
                    if (kind <= 3) ir_emit(c, (Instr){.op = OP_SEXT16, .temp_dest = (uint32_t)gpr_res, .temp_src1 = (uint32_t)gpr_res, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                } else {
                    ir_emit_load_32(c, gpr_res, slot);
                    if (kind <= 3) ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)gpr_res, .temp_src1 = (uint32_t)gpr_res, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                }
                *out_temp = gpr_res;
            }
            return true;
        }
        if (kind == 7 || kind == 8) {
            *out_temp = zc_sve_emu_fp_minmaxv(c, pg, a_addr, esz, kind == 7);
            c->expr.is_float = 1;
            return true;
        }
        /* Emulation over the 64-bit lane mask, reduction identities for
         * empty predicates. */
        int elem_size = 1 << esz;
        int lanes = 64 / elem_size;
        int res = zc_alloc_temp(c);
        if (is_fp) {
            int slot = zc_simd_alloc_res128(c, NULL);
            ir_emit_store_64(c, zc_sve_imm(c, 0), slot);
            ir_emit_vloadsd(c, res, slot);
            if (esz == 2) {
                int cvt = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op = OP_CVTSD2SS, .temp_dest = (uint32_t)cvt, .temp_src1 = (uint32_t)res, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                res = cvt;
            }
        } else if (kind == 2) {
            ir_emit_mov_imm(c, res, (elem_size == 8) ? INT64_MIN :
                            (elem_size == 4) ? -2147483648LL :
                            (elem_size == 2) ? -32768 : -128);
        } else if (kind == 3) {
            ir_emit_mov_imm(c, res, (elem_size == 8) ? INT64_MAX :
                            (elem_size == 4) ? 2147483647LL :
                            (elem_size == 2) ? 32767 : 127);
        } else if (kind == 5) {
            ir_emit_mov_imm(c, res, (elem_size == 8) ? -1 :
                            (elem_size == 4) ? 4294967295LL :
                            (elem_size == 2) ? 65535 : 255);
        } else {
            ir_emit_mov_imm(c, res, 0);
        }
        for (int i = 0; i < lanes; i++) {
            int mask_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, mask_t, (int64_t)(1ULL << i));
            int bit_t = zc_alloc_temp(c);
            ir_emit_and(c, bit_t, pg, mask_t);
            uint16_t l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)bit_t, l_skip);
            int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
            int val_t = zc_alloc_temp(c);
            if (is_fp) {
                if (elem_size == 4) ir_emit_vloadss(c, val_t, la);
                else ir_emit_vloadsd(c, val_t, la);
                ir_emit_fadd(c, res, res, val_t);
            } else {
                if (elem_size == 1) ir_emit_load_byte(c, val_t, la);
                else if (elem_size == 2) ir_emit_load_16(c, val_t, la);
                else if (elem_size == 4) ir_emit_load_32(c, val_t, la);
                else ir_emit_deref(c, val_t, la);
                if ((kind == 0 || kind == 2 || kind == 3) && elem_size < 8) {
                    Opcode ext = (elem_size == 1) ? OP_SEXT8 :
                                 (elem_size == 2) ? OP_SEXT16 : OP_SEXT32;
                    ir_emit(c, (Instr){.op = ext, .temp_dest = (uint32_t)val_t, .temp_src1 = (uint32_t)val_t, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                }
                if (kind <= 1) {
                    ir_emit_add(c, res, res, val_t);
                } else {
                    ir_emit_cmp(c, (uint32_t)val_t, (uint32_t)res);
                    int cc = (kind == 2) ? CC_GT : (kind == 3) ? CC_LT :
                             (kind == 4) ? CC_FLT_GT : CC_FLT_LT;
                    int c_res = zc_alloc_temp(c);
                    ir_emit_cond_set(c, c_res, cc);
                    uint16_t l_keep = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)c_res, l_keep);
                    ir_emit_mov_reg(c, res, val_t);
                    ir_emit_label(c, l_keep);
                }
            }
            ir_emit_label(c, l_skip);
        }
        c->expr.is_float = is_fp;
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "qadd") == 0 || strcmp(sve_name, "qsub") == 0) {
        Opcode op = (strcmp(sve_name, "qadd") == 0) ? OP_SVE_QADD : OP_SVE_QSUB;
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int a_addr = lower_expr(c, arena, arg1_ref);
        int b_addr = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_emit_load(c, va, a_addr, esz);
            zc_sve_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                ir_emit_load_32(c, va, la);
                ir_emit_load_32(c, vb, lb);
                ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)va, .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)vb, .temp_src1 = (uint32_t)vb, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                int vres = zc_alloc_temp(c);
                if (op == OP_SVE_QADD) ir_emit_add(c, vres, va, vb);
                else                   ir_emit_sub(c, vres, va, vb);

                int max_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, max_t, 0x7FFFFFFFLL);
                ir_emit_cmp(c, vres, max_t);
                int c_gt = zc_alloc_temp(c);
                ir_emit_cond_set(c, c_gt, CC_GT);
                uint16_t l_not_max = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)c_gt, l_not_max);
                ir_emit_mov_imm(c, vres, 0x7FFFFFFFLL);
                ir_emit_label(c, l_not_max);

                int min_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, min_t, -0x80000000LL);
                ir_emit_cmp(c, vres, min_t);
                int c_lt = zc_alloc_temp(c);
                ir_emit_cond_set(c, c_lt, CC_LT);
                uint16_t l_not_min = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)c_lt, l_not_min);
                ir_emit_mov_imm(c, vres, -0x80000000LL);
                ir_emit_label(c, l_not_min);

                ir_emit_store_32(c, vres, lr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

        if (strcmp(sve_name, "shift") == 0 || strcmp(sve_name, "minmax") == 0 ||
        strcmp(sve_name, "mulh") == 0) {
        /* (esz, kind, merge_mode, pg, a, b). Shift kind 0 lsl 1 lsr 2 asr
         * (+4 wide, b is .d lanes); minmax kind 0..7; mulh kind 0/1. */
        Opcode op = (strcmp(sve_name, "shift") == 0) ? OP_SVE_SHIFT :
                    (strcmp(sve_name, "minmax") == 0) ? OP_SVE_MINMAX : OP_SVE_MULH;
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int kind = (int)zc_get_imm_arg(arena, arg1_ref);
        int merge_mode = (int)zc_get_imm_arg(arena, arg2_ref);
        int pg = lower_expr(c, arena, arg3_ref);
        int a_addr = lower_expr(c, arena, arg4_ref);
        int b_addr = lower_expr(c, arena, arg5_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        int width = 8 << esz;
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            if (merge_mode == 1) zc_sve_emit_load(c, va, a_addr, esz);
            else zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            zc_sve_emit_load(c, vb, b_addr, (op == OP_SVE_SHIFT && (kind & 4)) ? 3 : esz);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = kind, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            zc_sve_emu_init(c, res_addr, a_addr, merge_mode);
            int lanes = 64 / (1 << esz);
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_sve_imm(c, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int vr = zc_alloc_temp(c);
                if (op == OP_SVE_SHIFT) {
                    int va = zc_sve_lane_load(c, a_addr, i, esz);
                    int vb = (kind & 4) ? zc_sve_lane_load(c, b_addr, i, 3)
                                        : zc_sve_lane_load(c, b_addr, i, esz);
                    if ((kind & 3) == 2) va = zc_sve_lane_sext(c, va, esz);
                    ir_emit_cmp(c, (uint32_t)vb, (uint32_t)zc_sve_imm(c, width));
                    int ge = zc_alloc_temp(c);
                    ir_emit_cond_set(c, ge, CC_FLT_GE);
                    uint16_t l_sat = (uint16_t)c->ir.next_label++;
                    uint16_t l_done = (uint16_t)c->ir.next_label++;
                    ir_emit_jne(c, (uint32_t)ge, l_sat);
                    if ((kind & 3) == 0) ir_emit_shl(c, vr, va, vb);
                    else if ((kind & 3) == 1) ir_emit_shr(c, vr, va, vb);
                    else ir_emit_sar(c, vr, va, vb);
                    ir_emit_jmp(c, l_done);
                    ir_emit_label(c, l_sat);
                    if ((kind & 3) == 2) {
                        int neg = zc_alloc_temp(c);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)zc_sve_imm(c, 0));
                        ir_emit_cond_set(c, neg, CC_LT);
                        ir_emit_mov_imm(c, vr, 0);
                        uint16_t l_keep = (uint16_t)c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)neg, l_keep);
                        ir_emit_mov_imm(c, vr, -1);
                        ir_emit_label(c, l_keep);
                    } else {
                        ir_emit_mov_imm(c, vr, 0);
                    }
                    ir_emit_label(c, l_done);
                    zc_sve_lane_store(c, res_addr, i, esz, vr);
                } else if (op == OP_SVE_MULH) {
                    int va = zc_sve_lane_load(c, a_addr, i, esz);
                    int vb = zc_sve_lane_load(c, b_addr, i, esz);
                    if (esz < 3) {
                        if (kind == 0) {
                            va = zc_sve_lane_sext(c, va, esz);
                            vb = zc_sve_lane_sext(c, vb, esz);
                            ir_emit_mul(c, vr, va, vb);
                            ir_emit_sar(c, vr, vr, zc_sve_imm(c, width));
                        } else {
                            ir_emit_mul(c, vr, va, vb);
                            ir_emit_shr(c, vr, vr, zc_sve_imm(c, width));
                        }
                    } else if (kind == 1) {
                        vr = zc_sve_emu_umulh64(c, va, vb);
                    } else {
                        vr = zc_sve_emu_umulh64(c, va, vb);
                        int a_neg = zc_alloc_temp(c), b_neg = zc_alloc_temp(c);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)zc_sve_imm(c, 0));
                        ir_emit_cond_set(c, a_neg, CC_LT);
                        uint16_t l1 = (uint16_t)c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)a_neg, l1);
                        ir_emit_sub(c, vr, vr, vb);
                        ir_emit_label(c, l1);
                        ir_emit_cmp(c, (uint32_t)vb, (uint32_t)zc_sve_imm(c, 0));
                        ir_emit_cond_set(c, b_neg, CC_LT);
                        uint16_t l2 = (uint16_t)c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)b_neg, l2);
                        ir_emit_sub(c, vr, vr, va);
                        ir_emit_label(c, l2);
                    }
                    zc_sve_lane_store(c, res_addr, i, esz, vr);
                } else if (kind >= 4) {
                    /* Float min/max: fmax/fmin propagate NaN, fmaxnm/fminnm
                     * return the number; -0/+0 pick +0 for max, -0 for min. */
                    int la = zc_simd_lane_addr(c, a_addr, (size_t)i * (1u << esz));
                    int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * (1u << esz));
                    int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * (1u << esz));
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    int a_bits = zc_sve_lane_load(c, a_addr, i, esz);
                    int b_bits = zc_sve_lane_load(c, b_addr, i, esz);
                    if (esz == 2) { ir_emit_vloadss(c, va, la); ir_emit_vloadss(c, vb, lb); }
                    else { ir_emit_vloadsd(c, va, la); ir_emit_vloadsd(c, vb, lb); }
                    int is_max = (kind == 4 || kind == 6);
                    int nm = (kind >= 6);
                    if (esz == 2) ir_emit_vstoress(c, lr, va);
                    else ir_emit_vstoresd(c, lr, va);
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    int take_b = zc_alloc_temp(c);
                    ir_emit_cond_set(c, take_b, is_max ? CC_FLT_LT : CC_FLT_GT);
                    if (nm) {
                        int a_nan = zc_sve_emu_isnan_bits(c, a_bits, esz);
                        ir_emit_or(c, take_b, take_b, a_nan);
                    } else {
                        int b_nan = zc_sve_emu_isnan_bits(c, b_bits, esz);
                        ir_emit_or(c, take_b, take_b, b_nan);
                    }
                    uint16_t l_keep = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)take_b, l_keep);
                    if (esz == 2) ir_emit_vstoress(c, lr, vb);
                    else ir_emit_vstoresd(c, lr, vb);
                    ir_emit_label(c, l_keep);
                    /* Equal values (incl. -0 vs +0): AND bits for max (+0),
                     * OR bits for min (-0). NaN compares unequal, untouched. */
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    int eq = zc_alloc_temp(c);
                    ir_emit_cond_set(c, eq, CC_EQ);
                    uint16_t l_noeq = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)eq, l_noeq);
                    int comb = zc_alloc_temp(c);
                    if (is_max) ir_emit_and(c, comb, a_bits, b_bits);
                    else ir_emit_or(c, comb, a_bits, b_bits);
                    zc_sve_lane_store(c, res_addr, i, esz, comb);
                    ir_emit_label(c, l_noeq);
                } else {
                    int va = zc_sve_lane_load(c, a_addr, i, esz);
                    int vb = zc_sve_lane_load(c, b_addr, i, esz);
                    if (kind <= 1) {
                        va = zc_sve_lane_sext(c, va, esz);
                        vb = zc_sve_lane_sext(c, vb, esz);
                    }
                    ir_emit_cmp(c, (uint32_t)vb, (uint32_t)va);
                    int take_b = zc_alloc_temp(c);
                    int cc = (kind == 0) ? CC_GT : (kind == 1) ? CC_LT :
                             (kind == 2) ? CC_FLT_GT : CC_FLT_LT;
                    ir_emit_cond_set(c, take_b, cc);
                    ir_emit_mov_reg(c, vr, va);
                    uint16_t l_keep = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)take_b, l_keep);
                    ir_emit_mov_reg(c, vr, vb);
                    ir_emit_label(c, l_keep);
                    zc_sve_lane_store(c, res_addr, i, esz, vr);
                }
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "unary") == 0) {
        /* (esz, kind, merge_mode, pg, a): kind 0 abs 1 neg 2 fabs 3 fneg
         * 4 cls 5 clz 6 cnt. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int kind = (int)zc_get_imm_arg(arena, arg1_ref);
        int merge_mode = (int)zc_get_imm_arg(arena, arg2_ref);
        int pg = lower_expr(c, arena, arg3_ref);
        int a_addr = lower_expr(c, arena, arg4_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        int width = 8 << esz;
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            if (merge_mode == 1) zc_sve_emit_load(c, va, a_addr, esz);
            else zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            ir_emit(c, (Instr){.op = OP_SVE_UNARY, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE,
                               .imm = esz, .imm64 = kind, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            zc_sve_emu_init(c, res_addr, a_addr, merge_mode);
            int lanes = 64 / (1 << esz);
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_sve_imm(c, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int va = zc_sve_lane_load(c, a_addr, i, esz);
                int vr = zc_alloc_temp(c);
                if (kind == 0) {
                    int sv = zc_sve_lane_sext(c, va, esz);
                    ir_emit_mov_reg(c, vr, sv);
                    ir_emit_cmp(c, (uint32_t)sv, (uint32_t)zc_sve_imm(c, 0));
                    int neg = zc_alloc_temp(c);
                    ir_emit_cond_set(c, neg, CC_LT);
                    uint16_t l_keep = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)neg, l_keep);
                    ir_emit_sub(c, vr, zc_sve_imm(c, 0), sv);
                    ir_emit_label(c, l_keep);
                } else if (kind == 1) {
                    ir_emit_sub(c, vr, zc_sve_imm(c, 0), va);
                } else if (kind == 2) {
                    int64_t sign = (esz == 2) ? 0x80000000LL : (int64_t)0x8000000000000000ULL;
                    int not_sign = zc_alloc_temp(c);
                    ir_emit_not(c, not_sign, zc_sve_imm(c, sign));
                    ir_emit_and(c, vr, va, not_sign);
                } else if (kind == 3) {
                    int64_t sign = (esz == 2) ? 0x80000000LL : (int64_t)0x8000000000000000ULL;
                    ir_emit_xor(c, vr, va, zc_sve_imm(c, sign));
                } else if (kind == 4) {
                    int sv = zc_sve_lane_sext(c, va, esz);
                    int sh = zc_alloc_temp(c), x = zc_alloc_temp(c);
                    ir_emit_sar(c, sh, sv, zc_sve_imm(c, 1));
                    ir_emit_xor(c, x, sv, sh);
                    vr = zc_sve_emu_clz(c, x, width);
                    ir_emit_sub(c, vr, vr, zc_sve_imm(c, 1));
                } else if (kind == 5) {
                    vr = zc_sve_emu_clz(c, va, width);
                } else {
                    vr = zc_sve_emu_popcnt(c, va, width);
                }
                zc_sve_lane_store(c, res_addr, i, esz, vr);
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "mla") == 0) {
        /* (esz, kind, merge_mode, pg, acc, a, b, merge_src): kind 0 mla
         * 1 mls 2 fmla 3 fmls. svmla acc is op1; svmad/svmsb pass acc=op3
         * and merge_src=op1, so inactive _m lanes keep op1. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int kind = (int)zc_get_imm_arg(arena, arg1_ref);
        int merge_mode = (int)zc_get_imm_arg(arena, arg2_ref);
        int pg = lower_expr(c, arena, arg3_ref);
        int acc_addr = lower_expr(c, arena, arg4_ref);
        int a_addr = lower_expr(c, arena, arg5_ref);
        int b_addr = lower_expr(c, arena, arg6_ref);
        int merge_addr = lower_expr(c, arena, arg7_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        int is_fp = kind >= 2;
        int is_sub = (kind & 1) != 0;
        if (zc_simd_has_sve(c)) {
            int vacc = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
            int vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            if (merge_mode == 1) {
                int vmerge = zc_alloc_temp(c);
                zc_sve_emit_load(c, vacc, acc_addr, esz);
                zc_sve_emit_load(c, vmerge, merge_addr, esz);
                ir_emit(c, (Instr){.op = OP_SVE_SEL, .temp_dest = (uint32_t)vr,
                                   .temp_src1 = (uint32_t)vacc, .temp_src2 = (uint32_t)vmerge,
                                   .imm = esz, .cond = 1,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
            } else if (merge_mode == 0) {
                zc_sve_emit_load_p(c, vr, acc_addr, esz, 1);
            } else {
                zc_sve_emit_load(c, vr, acc_addr, esz);
            }
            zc_sve_emit_load(c, va, a_addr, esz);
            zc_sve_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = OP_SVE_MLA, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = kind, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            zc_sve_emu_init(c, res_addr, merge_addr, merge_mode);
            int lanes = 64 / (1 << esz);
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_sve_imm(c, (int64_t)(1ULL << i));
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                if (is_fp) {
                    /* Emulation is unfused (product rounds before the add);
                     * hardware fmla/fmls fuse. Recorded divergence. */
                    int lacc = zc_simd_lane_addr(c, acc_addr, (size_t)i * (1u << esz));
                    int la = zc_simd_lane_addr(c, a_addr, (size_t)i * (1u << esz));
                    int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * (1u << esz));
                    int lr = zc_simd_lane_addr(c, res_addr, (size_t)i * (1u << esz));
                    int vacc = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    int prod = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (esz == 2) {
                        ir_emit_vloadss(c, vacc, lacc);
                        ir_emit_vloadss(c, va, la);
                        ir_emit_vloadss(c, vb, lb);
                    } else {
                        ir_emit_vloadsd(c, vacc, lacc);
                        ir_emit_vloadsd(c, va, la);
                        ir_emit_vloadsd(c, vb, lb);
                    }
                    ir_emit_fmul(c, prod, va, vb);
                    if (is_sub) ir_emit_fsub(c, vr, vacc, prod);
                    else ir_emit_fadd(c, vr, vacc, prod);
                    if (esz == 2) ir_emit_vstoress(c, lr, vr);
                    else ir_emit_vstoresd(c, lr, vr);
                } else {
                    int vacc = zc_sve_lane_load(c, acc_addr, i, esz);
                    int va = zc_sve_lane_load(c, a_addr, i, esz);
                    int vb = zc_sve_lane_load(c, b_addr, i, esz);
                    int prod = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    ir_emit_mul(c, prod, va, vb);
                    if (is_sub) ir_emit_sub(c, vr, vacc, prod);
                    else ir_emit_add(c, vr, vacc, prod);
                    zc_sve_lane_store(c, res_addr, i, esz, vr);
                }
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "rev") == 0) {
        /* (esz, a): reverse lanes within the vector. Emulation reverses
         * within its fixed 512-bit model, consistent with svcnt* there. */
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int a_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_all_true(c);
            zc_sve_emit_load(c, va, a_addr, esz);
            ir_emit(c, (Instr){.op = OP_SVE_REV, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE,
                               .imm = esz, .cond = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, esz);
        } else {
            int lanes = 64 / (1 << esz);
            for (int i = 0; i < lanes; i++) {
                int v = zc_sve_lane_load(c, a_addr, lanes - 1 - i, esz);
                zc_sve_lane_store(c, res_addr, i, esz, v);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    return false;
}
