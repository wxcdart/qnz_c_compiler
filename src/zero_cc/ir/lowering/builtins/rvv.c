/* AST lowering: RISC-V RVV and AVX-512 k-mask builtins, split out of lowering/builtins/builtins.c */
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

/* ---- Sprint 582: LMUL groups, fractional LMUL, masking, widening/narrowing.
 * Slot model: an m1 value is a 16-byte slot; m2/m4/m8 are 32/64/128-byte
 * slots, mf2/mf4/mf8 are 8/4/2-byte slots. Group arithmetic/load/store on
 * RVV targets runs as one m1 hardware op per 16-byte chunk; fractional and
 * masked/widening/narrowing forms lower to scalar lane IR (both twins). ---- */
static void zc_rvv582_cfg(ZeroCCCompiler *c, int esz, int vl) {
    int res = zc_alloc_temp(c);
    ir_emit(c, (Instr){.op = OP_RVV_VSETVLI, .temp_dest = (uint32_t)res,
                       .temp_src1 = (uint32_t)vl, .temp_src2 = TEMP_NONE,
                       .imm = esz, .imm64 = 0,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}
static int zc_rvv582_bytes(int lmul) {
    return (lmul >= 0) ? (16 << lmul) : (16 >> (-lmul));
}
static int zc_rvv582_alloc(ZeroCCCompiler *c, int bytes) {
    int align = (bytes > 16) ? bytes : 16;
    c->loc.stack_frame = (c->loc.stack_frame + bytes + align - 1) & ~(align - 1);
    int res_addr = zc_alloc_temp(c);
    ir_emit_lea(c, res_addr, BE(c)->fp_reg, -c->loc.stack_frame);
    return res_addr;
}
static int zc_rvv582_load(ZeroCCCompiler *c, int addr, int off, int elem_size) {
    int sa = zc_simd_lane_addr(c, addr, (size_t)off);
    int v = zc_alloc_temp(c);
    if (elem_size == 1)      ir_emit_load_byte(c, v, sa);
    else if (elem_size == 2) ir_emit_load_16(c, v, sa);
    else if (elem_size == 4) ir_emit_load_32(c, v, sa);
    else                     ir_emit_deref(c, v, sa);
    return v;
}
static void zc_rvv582_store(ZeroCCCompiler *c, int addr, int off, int elem_size, int v) {
    int da = zc_simd_lane_addr(c, addr, (size_t)off);
    if (elem_size == 1)      ir_emit_store_byte(c, v, da);
    else if (elem_size == 2) ir_emit_store_16(c, v, da);
    else if (elem_size == 4) ir_emit_store_32(c, v, da);
    else                     ir_emit_store_64(c, v, da);
}
static int zc_rvv582_imm(ZeroCCCompiler *c, int64_t v) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, v);
    return t;
}
/* Mask bit for lane i. On RVV targets the mask slot holds packed bits
 * (hardware vcmp result); elsewhere vcmp emulation stores one byte per
 * lane at the element stride. */
static int zc_rvv582_mask_bit(ZeroCCCompiler *c, int mask, int i, int elem_size) {
    if (zc_simd_has_rvv(c)) {
        int byte_v = zc_rvv582_load(c, mask, i / 8, 1);
        int sh = zc_rvv582_imm(c, i % 8);
        int bit = zc_alloc_temp(c);
        ir_emit_shr(c, bit, byte_v, sh);
        int one = zc_rvv582_imm(c, 1);
        int out = zc_alloc_temp(c);
        ir_emit_and(c, out, bit, one);
        return out;
    }
    return zc_rvv582_load(c, mask, i * elem_size, 1);
}
static int zc_rvv582_select(ZeroCCCompiler *c, int cond, int a, int b) {
    int res = zc_alloc_temp(c);
    uint16_t l_else = (uint16_t)c->ir.next_label++;
    uint16_t l_end = (uint16_t)c->ir.next_label++;
    ir_emit_je(c, (uint32_t)cond, l_else);
    ir_emit_mov_reg(c, res, a);
    ir_emit_jmp(c, l_end);
    ir_emit_label(c, l_else);
    ir_emit_mov_reg(c, res, b);
    ir_emit_label(c, l_end);
    return res;
}
static int zc_rvv582_lane_lt_vl(ZeroCCCompiler *c, int i, int vl) {
    int idx = zc_rvv582_imm(c, i);
    ir_emit_cmp(c, idx, vl);
    int cond = zc_alloc_temp(c);
    ir_emit_cond_set(c, cond, CC_LT);
    return cond;
}
static int zc_rvv582_extend(ZeroCCCompiler *c, int v, int bits, int is_signed) {
    if (bits >= 64) return v;
    if (is_signed) {
        int sh = zc_rvv582_imm(c, 64 - bits);
        int t = zc_alloc_temp(c);
        ir_emit_shl(c, t, v, sh);
        int out = zc_alloc_temp(c);
        ir_emit_sar(c, out, t, sh);
        return out;
    }
    int mask = zc_rvv582_imm(c, (int64_t)((1ULL << bits) - 1ULL));
    int out = zc_alloc_temp(c);
    ir_emit_and(c, out, v, mask);
    return out;
}
static int zc_rvv582_alu(ZeroCCCompiler *c, int op, int a, int b) {
    int r = zc_alloc_temp(c);
    if (op == 0)      ir_emit_add(c, r, a, b);
    else if (op == 1) ir_emit_sub(c, r, a, b);
    else              ir_emit_mul(c, r, a, b);
    return r;
}
static int zc_rvv582_falu(ZeroCCCompiler *c, int op, int a, int b) {
    int r = zc_alloc_temp(c);
    if (op == 0)      ir_emit_fadd(c, r, a, b);
    else if (op == 1) ir_emit_fsub(c, r, a, b);
    else              ir_emit_fmul(c, r, a, b);
    return r;
}
static int zc_rvv582_fload(ZeroCCCompiler *c, int addr, int off, int elem_size) {
    int sa = zc_simd_lane_addr(c, addr, (size_t)off);
    int v = zc_alloc_temp(c);
    if (elem_size == 4) ir_emit_vloadss(c, v, sa);
    else                ir_emit_vloadsd(c, v, sa);
    return v;
}
static void zc_rvv582_fstore(ZeroCCCompiler *c, int addr, int off, int elem_size, int v) {
    int da = zc_simd_lane_addr(c, addr, (size_t)off);
    if (elem_size == 4) ir_emit_vstoress(c, da, v);
    else                ir_emit_vstoresd(c, da, v);
}

/* Lower `__builtin_zerocc_rvv_*` RISC-V Vector Extension (RVV 1.0) intrinsic helpers. */
bool zc_lower_rvv_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCASTNode *node, const char *rvv_name,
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
    (void)arg3; (void)arg4; (void)arg5; (void)arg6;
    c->expr.is_float = 0;

    if (strcmp(rvv_name, "vsetvl") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int lmul = (int)zc_get_imm_arg(arena, arg1_ref) - 3; /* biased +3 in header */
        int avl0 = lower_expr(c, arena, arg2_ref);
        int res = zc_alloc_temp(c);
        /* Vector values live in 16-byte slots, so VL is capped at 128 bits worth
         * of lanes on every target VLEN. AVL is unsigned: vsetvlmax passes -1.
         * Keep AVL when 0 <= AVL <= max_lanes, otherwise use max_lanes. */
        int elem_size = 1 << esz;
        int max_lanes = zc_rvv582_bytes(lmul) / elem_size;
        int max_t = zc_alloc_temp(c);
        ir_emit_mov_imm(c, max_t, max_lanes);
        int avl = zc_alloc_temp(c);
        ir_emit_mov_reg(c, avl, max_t);
        {
            ir_emit_cmp(c, avl0, max_t);
            int c_le = zc_alloc_temp(c);
            ir_emit_cond_set(c, c_le, CC_LE);
            int zero_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_t, 0);
            ir_emit_cmp(c, avl0, zero_t);
            int c_ge = zc_alloc_temp(c);
            ir_emit_cond_set(c, c_ge, CC_GE);
            int both = zc_alloc_temp(c);
            ir_emit_and(c, both, c_le, c_ge);
            uint16_t l_big = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)both, l_big);
            ir_emit_mov_reg(c, avl, avl0);
            ir_emit_label(c, l_big);
        }
        if (zc_simd_has_rvv(c)) {
            ir_emit(c, (Instr){.op = OP_RVV_VSETVLI, .temp_dest = (uint32_t)res,
                               .temp_src1 = (uint32_t)avl, .temp_src2 = TEMP_NONE, .imm = esz, .imm64 = lmul,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            ir_emit_mov_reg(c, res, avl);
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(rvv_name, "vle") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg2_ref));
            int vt = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vt, base, esz);
            zc_rvv_emit_store(c, res_addr, vt, esz);
        } else {
            int vl = lower_expr(c, arena, arg2_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);
                int sa = zc_simd_lane_addr(c, base, (size_t)i * elem_size);
                int da = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vse") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int val = lower_expr(c, arena, arg2_ref);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg3_ref));
            int vt = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vt, val, esz);
            zc_rvv_emit_store(c, base, vt, esz);
        } else {
            int vl = lower_expr(c, arena, arg3_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);
                int sa = zc_simd_lane_addr(c, val, (size_t)i * elem_size);
                int da = zc_simd_lane_addr(c, base, (size_t)i * elem_size);
                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = zc_alloc_temp(c);
        return true;
    }

    if (strcmp(rvv_name, "vlse") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int stride = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg3_ref));
            int vr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_RVV_VLSE, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)base, .temp_src2 = (uint32_t)stride,
                               .imm = esz, .imm64 = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int vl = lower_expr(c, arena, arg3_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);

                int off_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_t, i);
                int byte_off = zc_alloc_temp(c);
                ir_emit_mul(c, byte_off, off_t, stride);
                int sa = zc_alloc_temp(c);
                ir_emit_add(c, sa, base, byte_off);

                int da = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vsse") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int stride = lower_expr(c, arena, arg2_ref);
        int val = lower_expr(c, arena, arg3_ref);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg4_ref));
            int vt = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vt, val, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VSSE, .temp_dest = (uint32_t)vt,
                               .temp_src1 = (uint32_t)base, .temp_src2 = (uint32_t)stride,
                               .imm = esz, .imm64 = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int vl = lower_expr(c, arena, arg4_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);

                int sa = zc_simd_lane_addr(c, val, (size_t)i * elem_size);
                int off_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_t, i);
                int byte_off = zc_alloc_temp(c);
                ir_emit_mul(c, byte_off, off_t, stride);
                int da = zc_alloc_temp(c);
                ir_emit_add(c, da, base, byte_off);

                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = zc_alloc_temp(c);
        return true;
    }

    if (strcmp(rvv_name, "vluxei") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int bindex = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg3_ref));
            int vidx = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vidx, bindex, esz);
            int vr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_RVV_VLUXEI, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)base, .temp_src2 = (uint32_t)vidx,
                               .imm = esz, .imm64 = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int vl = lower_expr(c, arena, arg3_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);

                int idx_addr = zc_simd_lane_addr(c, bindex, (size_t)i * elem_size);
                int byte_off = zc_alloc_temp(c);
                if (elem_size == 4)      ir_emit_load_32(c, byte_off, idx_addr);
                else if (elem_size == 8) ir_emit_deref(c, byte_off, idx_addr);
                else if (elem_size == 2) ir_emit_load_16(c, byte_off, idx_addr);
                else                     ir_emit_load_byte(c, byte_off, idx_addr);

                int sa = zc_alloc_temp(c);
                ir_emit_add(c, sa, base, byte_off);

                int da = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vsuxei") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int base = lower_expr(c, arena, arg1_ref);
        int bindex = lower_expr(c, arena, arg2_ref);
        int val = lower_expr(c, arena, arg3_ref);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg4_ref));
            int vidx = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vidx, bindex, esz);
            int vt = zc_alloc_temp(c);
            zc_rvv_emit_load(c, vt, val, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VSUXEI, .temp_dest = (uint32_t)vt,
                               .temp_src1 = (uint32_t)base, .temp_src2 = (uint32_t)vidx,
                               .imm = esz, .imm64 = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int vl = lower_expr(c, arena, arg4_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond, l_skip);

                int sa = zc_simd_lane_addr(c, val, (size_t)i * elem_size);
                int idx_addr = zc_simd_lane_addr(c, bindex, (size_t)i * elem_size);
                int byte_off = zc_alloc_temp(c);
                if (elem_size == 4)      ir_emit_load_32(c, byte_off, idx_addr);
                else if (elem_size == 8) ir_emit_deref(c, byte_off, idx_addr);
                else if (elem_size == 2) ir_emit_load_16(c, byte_off, idx_addr);
                else                     ir_emit_load_byte(c, byte_off, idx_addr);

                int da = zc_alloc_temp(c);
                ir_emit_add(c, da, base, byte_off);

                int tmp = zc_alloc_temp(c);
                if (elem_size == 1)      { ir_emit_load_byte(c, tmp, sa); ir_emit_store_byte(c, tmp, da); }
                else if (elem_size == 2) { ir_emit_load_16(c, tmp, sa); ir_emit_store_16(c, tmp, da); }
                else if (elem_size == 4) { ir_emit_load_32(c, tmp, sa); ir_emit_store_32(c, tmp, da); }
                else                     { ir_emit_deref(c, tmp, sa); ir_emit_store_64(c, tmp, da); }
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = zc_alloc_temp(c);
        return true;
    }

    if (strcmp(rvv_name, "vadd") == 0 || strcmp(rvv_name, "vsub") == 0 ||
        strcmp(rvv_name, "vmul") == 0 || strcmp(rvv_name, "vdiv") == 0) {
        Opcode op = (strcmp(rvv_name, "vadd") == 0) ? OP_RVV_VADD :
                    (strcmp(rvv_name, "vsub") == 0) ? OP_RVV_VSUB :
                    (strcmp(rvv_name, "vmul") == 0) ? OP_RVV_VMUL : OP_RVV_VDIV;
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg1_ref);
        int a_addr = lower_expr(c, arena, arg2_ref);
        int b_addr = lower_expr(c, arena, arg3_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);

        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg4_ref));
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, a_addr, esz);
            zc_rvv_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = is_fp,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int sa = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int sb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int sr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                if (is_fp) {
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (elem_size == 4) {
                        ir_emit_vloadss(c, va, sa);
                        ir_emit_vloadss(c, vb, sb);
                    } else {
                        ir_emit_vloadsd(c, va, sa);
                        ir_emit_vloadsd(c, vb, sb);
                    }
                    if (op == OP_RVV_VADD)      ir_emit_fadd(c, vr, va, vb);
                    else if (op == OP_RVV_VSUB) ir_emit_fsub(c, vr, va, vb);
                    else if (op == OP_RVV_VMUL) ir_emit_fmul(c, vr, va, vb);
                    else                        ir_emit_fdiv(c, vr, va, vb);

                    if (elem_size == 4) ir_emit_vstoress(c, sr, vr);
                    else                ir_emit_vstoresd(c, sr, vr);
                } else {
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (elem_size == 4) {
                        ir_emit_load_32(c, va, sa);
                        ir_emit_load_32(c, vb, sb);
                    } else if (elem_size == 8) {
                        ir_emit_deref(c, va, sa);
                        ir_emit_deref(c, vb, sb);
                    } else if (elem_size == 2) {
                        ir_emit_load_16(c, va, sa);
                        ir_emit_load_16(c, vb, sb);
                    } else {
                        ir_emit_load_byte(c, va, sa);
                        ir_emit_load_byte(c, vb, sb);
                    }
                    if (op == OP_RVV_VADD)      ir_emit_add(c, vr, va, vb);
                    else if (op == OP_RVV_VSUB) ir_emit_sub(c, vr, va, vb);
                    else if (op == OP_RVV_VMUL) ir_emit_mul(c, vr, va, vb);
                    else                        ir_emit_div(c, vr, va, vb);

                    if (elem_size == 4)      ir_emit_store_32(c, vr, sr);
                    else if (elem_size == 8) ir_emit_store_64(c, vr, sr);
                    else if (elem_size == 2) ir_emit_store_16(c, vr, sr);
                    else                     ir_emit_store_byte(c, vr, sr);
                }
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vand") == 0 || strcmp(rvv_name, "vor") == 0 || strcmp(rvv_name, "vxor") == 0) {
        Opcode op = (strcmp(rvv_name, "vand") == 0) ? OP_RVV_VAND :
                    (strcmp(rvv_name, "vor") == 0)  ? OP_RVV_VOR  : OP_RVV_VXOR;
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, a_addr, 2);
            zc_rvv_emit_load(c, vb, b_addr, 2);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, 2);
        } else {
            for (size_t i = 0; i < 4; i++) {
                int sa = zc_simd_lane_addr(c, a_addr, i * 4);
                int sb = zc_simd_lane_addr(c, b_addr, i * 4);
                int sr = zc_simd_lane_addr(c, res_addr, i * 4);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                ir_emit_load_32(c, va, sa);
                ir_emit_load_32(c, vb, sb);
                if (op == OP_RVV_VAND)     ir_emit_and(c, vr, va, vb);
                else if (op == OP_RVV_VOR) ir_emit_or(c, vr, va, vb);
                else                       ir_emit_xor(c, vr, va, vb);
                ir_emit_store_32(c, vr, sr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vcmp") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg1_ref);
        int cond = (int)zc_get_imm_arg(arena, arg2_ref);
        int a_addr = lower_expr(c, arena, arg3_ref);
        int b_addr = lower_expr(c, arena, arg4_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg5_ref));
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, a_addr, esz);
            zc_rvv_emit_load(c, vb, b_addr, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VCMP, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = esz, .imm64 = (int64_t)(cond | (is_fp << 8)),
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int sa = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int sb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int sr = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                if (is_fp) {
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    ir_emit_vloadss(c, va, sa);
                    ir_emit_vloadss(c, vb, sb);
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    int c_set = zc_alloc_temp(c);
                    ir_emit_cond_set(c, c_set, (cond == 0) ? CC_EQ : CC_FLT_LT);
                    ir_emit_store_byte(c, c_set, sr);
                } else {
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    ir_emit_load_32(c, va, sa);
                    ir_emit_load_32(c, vb, sb);
                    ir_emit_cmp(c, va, vb);
                    int c_set = zc_alloc_temp(c);
                    ir_emit_cond_set(c, c_set, (cond == 0) ? CC_EQ : CC_LT);
                    ir_emit_store_byte(c, c_set, sr);
                }
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vredsum") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg1_ref);
        int a_addr = lower_expr(c, arena, arg2_ref);
        int init_addr = lower_expr(c, arena, arg3_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        {
            /* The reduction covers only the first vl lanes. The hardware emitter
             * and the fallback both sum a full 128-bit slot, so zero lanes >= vl
             * first (tail lanes are undefined in RVV, so clobbering them is fine). */
            int vl = lower_expr(c, arena, arg4_ref);
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 1; i < lanes; i++) {
                int idx_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, idx_t, i);
                ir_emit_cmp(c, idx_t, vl);
                int cond = zc_alloc_temp(c);
                ir_emit_cond_set(c, cond, CC_LT);
                uint16_t l_in = (uint16_t)c->ir.next_label++;
                ir_emit_jne(c, (uint32_t)cond, l_in);
                int zt = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zt, 0);
                int da = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                if (elem_size == 1) ir_emit_store_byte(c, zt, da);
                else if (elem_size == 2) ir_emit_store_16(c, zt, da);
                else if (elem_size == 4) ir_emit_store_32(c, zt, da);
                else ir_emit_store_64(c, zt, da);
                ir_emit_label(c, l_in);
            }
        }
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg4_ref));
            int va = zc_alloc_temp(c), vi = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, a_addr, esz);
            zc_rvv_emit_load(c, vi, init_addr, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VREDSUM, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vi,
                               .imm = esz, .imm64 = is_fp,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            if (is_fp) {
                int sum = zc_alloc_temp(c);
                ir_emit_vloadss(c, sum, init_addr);
                for (int i = 0; i < lanes; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                    int val = zc_alloc_temp(c);
                    ir_emit_vloadss(c, val, sa);
                    ir_emit_fadd(c, sum, sum, val);
                }
                ir_emit_vstoress(c, res_addr, sum);
            } else {
                int sum = zc_alloc_temp(c);
                ir_emit_load_32(c, sum, init_addr);
                for (int i = 0; i < lanes; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                    int val = zc_alloc_temp(c);
                    ir_emit_load_32(c, val, sa);
                    ir_emit_add(c, sum, sum, val);
                }
                ir_emit_store_32(c, sum, res_addr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vmv_v_x") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int val = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg2_ref));
            int vr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_RVV_VMV_V_X, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)val, .temp_src2 = TEMP_NONE, .imm = esz,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int da = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                if (elem_size == 4)      ir_emit_store_32(c, val, da);
                else if (elem_size == 8) ir_emit_store_64(c, val, da);
                else if (elem_size == 2) ir_emit_store_16(c, val, da);
                else                     ir_emit_store_byte(c, val, da);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vfmv_v_f") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int val = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_rvv(c)) {
            zc_rvv582_cfg(c, esz, lower_expr(c, arena, arg2_ref));
            int vr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_RVV_VFMV_V_F, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)val, .temp_src2 = TEMP_NONE, .imm = esz,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_rvv_emit_store(c, res_addr, vr, esz);
        } else {
            int elem_size = 1 << esz;
            int lanes = 16 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int da = zc_simd_lane_addr(c, res_addr, (size_t)i * elem_size);
                if (elem_size == 4) ir_emit_vstoress(c, da, val);
                else                ir_emit_vstoresd(c, da, val);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(rvv_name, "vmv_x_s") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int src = lower_expr(c, arena, arg1_ref);
        int res = zc_alloc_temp(c);
        if (zc_simd_has_rvv(c)) {
            int va = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, src, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VMV_X_S, .temp_dest = (uint32_t)res,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .imm = esz,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int elem_size = 1 << esz;
            if (elem_size == 4)      ir_emit_load_32(c, res, src);
            else if (elem_size == 8) ir_emit_deref(c, res, src);
            else if (elem_size == 2) ir_emit_load_16(c, res, src);
            else                     ir_emit_load_byte(c, res, src);
        }
        c->expr.is_float = 0;
        *out_temp = res;
        return true;
    }

    if (strcmp(rvv_name, "vfmv_f_s") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int src = lower_expr(c, arena, arg1_ref);
        int res = zc_alloc_temp(c);
        if (zc_simd_has_rvv(c)) {
            int va = zc_alloc_temp(c);
            zc_rvv_emit_load(c, va, src, esz);
            ir_emit(c, (Instr){.op = OP_RVV_VFMV_F_S, .temp_dest = (uint32_t)res,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .imm = esz,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            if (esz == 3) ir_emit_vloadsd(c, res, src);
            else          ir_emit_vloadss(c, res, src);
        }
        c->expr.is_float = 1;
        *out_temp = res;
        return true;
    }

    /* Sprint 582 group load/store/arith: gl(esz,lmul,base,vl),
     * gs(esz,lmul,base,val,vl), gop(op,esz,is_fp,lmul,a,b,vl). */
    if (strcmp(rvv_name, "gl") == 0 || strcmp(rvv_name, "gs") == 0 ||
        strcmp(rvv_name, "gop") == 0) {
        int is_op = (strcmp(rvv_name, "gop") == 0);
        int is_store = (strcmp(rvv_name, "gs") == 0);
        int op = is_op ? (int)zc_get_imm_arg(arena, arg0_ref) : 0;
        int esz = (int)zc_get_imm_arg(arena, is_op ? arg1_ref : arg0_ref);
        int is_fp = is_op ? (int)zc_get_imm_arg(arena, arg2_ref) : 0;
        int lmul = (int)zc_get_imm_arg(arena, is_op ? arg3_ref : arg1_ref) - 3;
        int bytes = zc_rvv582_bytes(lmul);
        int elem_size = 1 << esz;
        int lanes = bytes / elem_size;
        int a_addr = lower_expr(c, arena, is_op ? arg4_ref : arg2_ref);
        int b_addr = (is_op || is_store) ? lower_expr(c, arena, is_op ? arg5_ref : arg3_ref) : 0;
        int vl = lower_expr(c, arena, is_op ? arg6_ref : (is_store ? arg4_ref : arg3_ref));
        int res_addr = is_store ? 0 : zc_rvv582_alloc(c, bytes);
        if (zc_simd_has_rvv(c) && bytes >= 16) {
            /* Chunk ops are m1 ops: reset vtype/vl to the full m1 slot so a
             * preceding group vsetvli (LMUL>1) does not turn a chunk vle into
             * a register-group load at an unaligned vd. */
            int cfg_avl = zc_rvv582_imm(c, 16 / elem_size);
            int cfg_res = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_RVV_VSETVLI, .temp_dest = (uint32_t)cfg_res,
                               .temp_src1 = (uint32_t)cfg_avl, .temp_src2 = TEMP_NONE,
                               .imm = esz, .imm64 = 0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            for (int off = 0; off < bytes; off += 16) {
                if (is_store) {
                    int vv = zc_alloc_temp(c);
                    zc_rvv_emit_load(c, vv, zc_simd_lane_addr(c, b_addr, (size_t)off), esz);
                    zc_rvv_emit_store(c, zc_simd_lane_addr(c, a_addr, (size_t)off), vv, esz);
                    continue;
                }
                int va = zc_alloc_temp(c);
                zc_rvv_emit_load(c, va, zc_simd_lane_addr(c, a_addr, (size_t)off), esz);
                if (is_op) {
                    int vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    zc_rvv_emit_load(c, vb, zc_simd_lane_addr(c, b_addr, (size_t)off), esz);
                    Opcode opc = (op == 0) ? OP_RVV_VADD : (op == 1) ? OP_RVV_VSUB : OP_RVV_VMUL;
                    ir_emit(c, (Instr){.op = opc, .temp_dest = (uint32_t)vr,
                                       .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                                       .imm = esz, .imm64 = is_fp,
                                       .flags_out = 0xFF, .flags_in = 0xFF});
                    zc_rvv_emit_store(c, zc_simd_lane_addr(c, res_addr, (size_t)off), vr, esz);
                } else {
                    zc_rvv_emit_store(c, zc_simd_lane_addr(c, res_addr, (size_t)off), va, esz);
                }
            }
        } else {
            for (int i = 0; i < lanes; i++) {
                int off = i * elem_size;
                if (is_store) {
                    int v = zc_rvv582_load(c, b_addr, off, elem_size);
                    int cond = zc_rvv582_lane_lt_vl(c, i, vl);
                    uint16_t l_skip = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)cond, l_skip);
                    zc_rvv582_store(c, a_addr, off, elem_size, v);
                    ir_emit_label(c, l_skip);
                } else if (is_op) {
                    if (is_fp) {
                        int va = zc_rvv582_fload(c, a_addr, off, elem_size);
                        int vb = zc_rvv582_fload(c, b_addr, off, elem_size);
                        zc_rvv582_fstore(c, res_addr, off, elem_size,
                                         zc_rvv582_falu(c, op, va, vb));
                    } else {
                        int va = zc_rvv582_load(c, a_addr, off, elem_size);
                        int vb = zc_rvv582_load(c, b_addr, off, elem_size);
                        zc_rvv582_store(c, res_addr, off, elem_size,
                                        zc_rvv582_alu(c, op, va, vb));
                    }
                } else {
                    int v = zc_rvv582_load(c, a_addr, off, elem_size);
                    int cond = zc_rvv582_lane_lt_vl(c, i, vl);
                    int zero = zc_rvv582_imm(c, 0);
                    zc_rvv582_store(c, res_addr, off, elem_size,
                                    zc_rvv582_select(c, cond, v, zero));
                }
            }
        }
        *out_temp = is_store ? zc_rvv582_imm(c, 0) : res_addr;
        return true;
    }

    /* Sprint 582 masking: vmerge(esz,mask,a,b,vl) = mask ? a : b;
     * gmop(op,esz,is_fp,mask,a,b,vl) zero inactive;
     * gmopu(op,esz,is_fp,pass,mask,a,b,vl) passthru inactive;
     * gml(esz,mask,base,vl) / gmlu(esz,pass,mask,base,vl) / gms(esz,mask,base,val,vl). */
    if (strcmp(rvv_name, "vmerge") == 0 || strcmp(rvv_name, "gmop") == 0 ||
        strcmp(rvv_name, "gmopu") == 0 || strcmp(rvv_name, "gml") == 0 ||
        strcmp(rvv_name, "gmlu") == 0 || strcmp(rvv_name, "gms") == 0) {
        int is_merge = (strcmp(rvv_name, "vmerge") == 0);
        int is_mop = (strcmp(rvv_name, "gmop") == 0);
        int is_mopu = (strcmp(rvv_name, "gmopu") == 0);
        int is_ml = (strcmp(rvv_name, "gml") == 0);
        int is_mlu = (strcmp(rvv_name, "gmlu") == 0);
        int is_ms = (strcmp(rvv_name, "gms") == 0);
        int op = (is_mop || is_mopu) ? (int)zc_get_imm_arg(arena, arg0_ref) : 0;
        int esz = (int)zc_get_imm_arg(arena, (is_mop || is_mopu) ? arg1_ref : arg0_ref);
        int is_fp = (is_mop || is_mopu) ? (int)zc_get_imm_arg(arena, arg2_ref) : 0;
        int elem_size = 1 << esz;
        int lanes = 16 / elem_size;
        int pass_addr = 0, mask_addr, a_addr, b_addr = 0, vl;
        if (is_mopu) {
            pass_addr = lower_expr(c, arena, arg3_ref);
            mask_addr = lower_expr(c, arena, arg4_ref);
            a_addr = lower_expr(c, arena, arg5_ref);
            b_addr = lower_expr(c, arena, arg6_ref);
            vl = lower_expr(c, arena, arg7_ref);
        } else if (is_mop) {
            mask_addr = lower_expr(c, arena, arg3_ref);
            a_addr = lower_expr(c, arena, arg4_ref);
            b_addr = lower_expr(c, arena, arg5_ref);
            vl = lower_expr(c, arena, arg6_ref);
        } else if (is_mlu) {
            pass_addr = lower_expr(c, arena, arg1_ref);
            mask_addr = lower_expr(c, arena, arg2_ref);
            a_addr = lower_expr(c, arena, arg3_ref);
            vl = lower_expr(c, arena, arg4_ref);
        } else if (is_ms) {
            mask_addr = lower_expr(c, arena, arg1_ref);
            a_addr = lower_expr(c, arena, arg2_ref);
            b_addr = lower_expr(c, arena, arg3_ref);
            vl = lower_expr(c, arena, arg4_ref);
        } else { /* vmerge, gml */
            mask_addr = lower_expr(c, arena, arg1_ref);
            a_addr = lower_expr(c, arena, arg2_ref);
            b_addr = is_merge ? lower_expr(c, arena, arg3_ref) : 0;
            vl = lower_expr(c, arena, is_merge ? arg4_ref : arg3_ref);
        }
        int res_addr = is_ms ? 0 : zc_rvv582_alloc(c, 16);
        for (int i = 0; i < lanes; i++) {
            int off = i * elem_size;
            int bit = zc_rvv582_mask_bit(c, mask_addr, i, elem_size);
            int in_vl = zc_rvv582_lane_lt_vl(c, i, vl);
            int active = zc_alloc_temp(c);
            ir_emit_and(c, active, bit, in_vl);
            if (is_ms) {
                int v = zc_rvv582_load(c, b_addr, off, elem_size);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)active, l_skip);
                zc_rvv582_store(c, a_addr, off, elem_size, v);
                ir_emit_label(c, l_skip);
                continue;
            }
            int inactive = pass_addr ? zc_rvv582_load(c, pass_addr, off, elem_size)
                                     : zc_rvv582_imm(c, 0);
            int chosen;
            if (is_merge) {
                int va = zc_rvv582_load(c, a_addr, off, elem_size);
                int vb = zc_rvv582_load(c, b_addr, off, elem_size);
                chosen = zc_rvv582_select(c, active, va, vb);
            } else if (is_ml || is_mlu) {
                int va = zc_rvv582_load(c, a_addr, off, elem_size);
                chosen = zc_rvv582_select(c, active, va, inactive);
            } else if (is_fp) {
                int va = zc_rvv582_fload(c, a_addr, off, elem_size);
                int vb = zc_rvv582_fload(c, b_addr, off, elem_size);
                int vr = zc_rvv582_falu(c, op, va, vb);
                /* select on bits: spill vr to res lane, reload as int */
                zc_rvv582_fstore(c, res_addr, off, elem_size, vr);
                int bits = zc_rvv582_load(c, res_addr, off, elem_size);
                chosen = zc_rvv582_select(c, active, bits, inactive);
            } else {
                int va = zc_rvv582_load(c, a_addr, off, elem_size);
                int vb = zc_rvv582_load(c, b_addr, off, elem_size);
                int vr = zc_rvv582_alu(c, op, va, vb);
                chosen = zc_rvv582_select(c, active, vr, inactive);
            }
            zc_rvv582_store(c, res_addr, off, elem_size, chosen);
        }
        *out_temp = is_ms ? zc_rvv582_imm(c, 0) : res_addr;
        return true;
    }

    /* Sprint 582 widening: gwiden(op,esz_in,sign_a,sign_b,a,b,vl) m1->m2;
     * gwidenf(op,esz_in,a,b,vl) f32m1->f64m2. */
    if (strcmp(rvv_name, "gwiden") == 0 || strcmp(rvv_name, "gwidenf") == 0) {
        int is_fp = (strcmp(rvv_name, "gwidenf") == 0);
        int op = (int)zc_get_imm_arg(arena, arg0_ref);
        int esz_in = (int)zc_get_imm_arg(arena, arg1_ref);
        int elem_in = 1 << esz_in;
        int elem_out = elem_in * 2;
        int lanes = 16 / elem_in;
        int sign_a = is_fp ? 0 : (int)zc_get_imm_arg(arena, arg2_ref);
        int sign_b = is_fp ? 0 : (int)zc_get_imm_arg(arena, arg3_ref);
        int a_addr = lower_expr(c, arena, is_fp ? arg2_ref : arg4_ref);
        int b_addr = lower_expr(c, arena, is_fp ? arg3_ref : arg5_ref);
        int vl = lower_expr(c, arena, is_fp ? arg4_ref : arg6_ref);
        int res_addr = zc_rvv582_alloc(c, 32);
        for (int i = 0; i < lanes; i++) {
            int in_vl = zc_rvv582_lane_lt_vl(c, i, vl);
            if (is_fp) {
                int va = zc_rvv582_fload(c, a_addr, i * elem_in, elem_in);
                int vb = zc_rvv582_fload(c, b_addr, i * elem_in, elem_in);
                /* vloadss already yields a double-model temp */
                int vr = zc_rvv582_falu(c, op, va, vb);
                zc_rvv582_fstore(c, res_addr, i * elem_out, elem_out, vr);
                int bits = zc_rvv582_load(c, res_addr, i * elem_out, elem_out);
                int zero = zc_rvv582_imm(c, 0);
                zc_rvv582_store(c, res_addr, i * elem_out, elem_out,
                                zc_rvv582_select(c, in_vl, bits, zero));
            } else {
                int va = zc_rvv582_extend(c, zc_rvv582_load(c, a_addr, i * elem_in, elem_in),
                                          elem_in * 8, sign_a);
                int vb = zc_rvv582_extend(c, zc_rvv582_load(c, b_addr, i * elem_in, elem_in),
                                          elem_in * 8, sign_b);
                int vr = zc_rvv582_alu(c, op, va, vb);
                int zero = zc_rvv582_imm(c, 0);
                zc_rvv582_store(c, res_addr, i * elem_out, elem_out,
                                zc_rvv582_select(c, in_vl, vr, zero));
            }
        }
        *out_temp = res_addr;
        return true;
    }

    /* Sprint 582 narrowing: gnarrow(kind,esz_out,signed,a,shift,vl) and
     * gnarrowv(kind,esz_out,signed,a,shift_vec_u8,vl); wide m2 -> m1.
     * kind 0 vnsrl, 1 vnsra, 2 vnclip (round+saturate signed),
     * 3 vnclipu (round+saturate unsigned). */
    if (strcmp(rvv_name, "gnarrow") == 0 || strcmp(rvv_name, "gnarrowv") == 0) {
        int is_vec = (strcmp(rvv_name, "gnarrowv") == 0);
        int kind = (int)zc_get_imm_arg(arena, arg0_ref);
        int esz_out = (int)zc_get_imm_arg(arena, arg1_ref);
        int elem_out = 1 << esz_out;
        int elem_in = elem_out * 2;
        int lanes = 16 / elem_out;
        int a_addr = lower_expr(c, arena, arg3_ref);
        int sh_addr = lower_expr(c, arena, arg4_ref);
        int vl = lower_expr(c, arena, arg5_ref);
        int res_addr = zc_rvv582_alloc(c, 16);
        int sh_mask = zc_rvv582_imm(c, elem_in * 8 - 1);
        for (int i = 0; i < lanes; i++) {
            int raw = zc_rvv582_load(c, a_addr, i * elem_in, elem_in);
            if (kind != 0) raw = zc_rvv582_extend(c, raw, elem_in * 8, 1);
            int sh = is_vec ? zc_rvv582_load(c, sh_addr, i, 1) : sh_addr;
            int shm = zc_alloc_temp(c);
            ir_emit_and(c, shm, sh, sh_mask);
            int v = raw;
            if (kind == 2 || kind == 3) {
                /* rounding increment (1<<sh)>>1, then arithmetic shift */
                int one = zc_rvv582_imm(c, 1);
                int p = zc_alloc_temp(c);
                ir_emit_shl(c, p, one, shm);
                int half = zc_alloc_temp(c);
                ir_emit_shr(c, half, p, one);
                int rounded = zc_alloc_temp(c);
                ir_emit_add(c, rounded, raw, half);
                v = zc_alloc_temp(c);
                ir_emit_sar(c, v, rounded, shm);
                int bits = elem_out * 8;
                if (kind == 2) {
                    int hi = zc_rvv582_imm(c, (int64_t)((1ULL << (bits - 1)) - 1ULL));
                    int lo = zc_rvv582_imm(c, -(int64_t)(1ULL << (bits - 1)));
                    ir_emit_cmp(c, v, hi);
                    int gt = zc_alloc_temp(c);
                    ir_emit_cond_set(c, gt, CC_GT);
                    v = zc_rvv582_select(c, gt, hi, v);
                    ir_emit_cmp(c, v, lo);
                    int lt = zc_alloc_temp(c);
                    ir_emit_cond_set(c, lt, CC_LT);
                    v = zc_rvv582_select(c, lt, lo, v);
                } else {
                    int hi = zc_rvv582_imm(c, (int64_t)((1ULL << bits) - 1ULL));
                    int zero = zc_rvv582_imm(c, 0);
                    ir_emit_cmp(c, v, zero);
                    int lt = zc_alloc_temp(c);
                    ir_emit_cond_set(c, lt, CC_LT);
                    v = zc_rvv582_select(c, lt, zero, v);
                    ir_emit_cmp(c, v, hi);
                    int gt = zc_alloc_temp(c);
                    ir_emit_cond_set(c, gt, CC_GT);
                    v = zc_rvv582_select(c, gt, hi, v);
                }
            } else if (kind == 1) {
                v = zc_alloc_temp(c);
                ir_emit_sar(c, v, raw, shm);
            } else {
                v = zc_alloc_temp(c);
                ir_emit_shr(c, v, raw, shm);
            }
            int in_vl = zc_rvv582_lane_lt_vl(c, i, vl);
            int zero = zc_rvv582_imm(c, 0);
            zc_rvv582_store(c, res_addr, i * elem_out, elem_out,
                            zc_rvv582_select(c, in_vl, v, zero));
        }
        *out_temp = res_addr;
        return true;
    }

    /* Sprint 582 subvector get/set: gget(lmul,a,i), gset(lmul,a,i,b). */
    if (strcmp(rvv_name, "gget") == 0 || strcmp(rvv_name, "gset") == 0) {
        int is_set = (strcmp(rvv_name, "gset") == 0);
        int lmul = (int)zc_get_imm_arg(arena, arg0_ref) - 3;
        int bytes = zc_rvv582_bytes(lmul);
        int a_addr = lower_expr(c, arena, arg1_ref);
        int idx = lower_expr(c, arena, arg2_ref);
        int b_addr = is_set ? lower_expr(c, arena, arg3_ref) : 0;
        int res_addr = zc_rvv582_alloc(c, is_set ? bytes : 16);
        if (is_set) {
            for (int off = 0; off < bytes; off += 8)
                zc_rvv582_store(c, res_addr, off, 8, zc_rvv582_load(c, a_addr, off, 8));
        }
        int sixteen = zc_rvv582_imm(c, 16);
        int byte_off = zc_alloc_temp(c);
        ir_emit_mul(c, byte_off, idx, sixteen);
        int chunk = zc_alloc_temp(c);
        ir_emit_add(c, chunk, is_set ? res_addr : a_addr, byte_off);
        for (int off = 0; off < 16; off += 8) {
            if (is_set)
                zc_rvv582_store(c, chunk, off, 8, zc_rvv582_load(c, b_addr, off, 8));
            else
                zc_rvv582_store(c, res_addr, off, 8, zc_rvv582_load(c, chunk, off, 8));
        }
        *out_temp = res_addr;
        return true;
    }

    return false;
}

/* Lower AVX-512 Opmask / Predication builtins (Sprint 205 - Phase 11) */
bool zc_lower_kmask_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                   ZeroCCASTNode *node, const char *kname,
                                   int *out_temp) {
    if (!kname || !node) return false;
    ASTRef arg0_ref = node->right;
    ZeroCCASTNode *arg0 = arg0_ref ? zero_cc_ast_get(arena, arg0_ref) : NULL;
    ASTRef arg1_ref = arg0 ? arg0->next : AST_NULL;
    c->expr.is_float = 0;

    bool is_8 = (strstr(kname, "8") != NULL);
    uint32_t mask_val = is_8 ? 0xFF : 0xFFFF;

    /* 1. Mask test operations: kortestz, kortestc */
    if (strncmp(kname, "kortest", 7) == 0) {
        if (!arg0_ref || !arg1_ref) return false;
        bool is_c = (strstr(kname, "kortestc") != NULL);
        int ta = lower_expr(c, arena, arg0_ref);
        int tb = lower_expr(c, arena, arg1_ref);
        int res = zc_alloc_temp(c);

        if (zc_simd_has_hw512(c)) {
            c->tgt.used_avx512 = true;
            c->tgt.used_avx = true;
            ir_emit(c, (Instr){.op = OP_KMOVW_TO_K, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ta, .temp_src2 = TEMP_NONE, .imm = 1, .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KMOVW_TO_K, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)tb, .temp_src2 = TEMP_NONE, .imm = 2, .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KORTESTW, .temp_dest = (uint32_t)res, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                               .imm = 1 | (2 << 4) | ((is_c ? 1 : 0) << 8) | ((is_8 ? 1 : 0) << 9), .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int tor = zc_alloc_temp(c);
            ir_emit_or(c, tor, ta, tb);
            int tm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, tm, mask_val);
            int tval = zc_alloc_temp(c);
            ir_emit_and(c, tval, tor, tm);
            if (!is_c) {
                int zero = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero, 0);
                ir_emit_cmp(c, tval, zero);
                ir_emit_cond_set(c, res, CC_EQ);
            } else {
                ir_emit_cmp(c, tval, tm);
                ir_emit_cond_set(c, res, CC_EQ);
            }
        }
        *out_temp = res;
        return true;
    }

    /* 2. Binary mask operations: kand, kor, kxor */
    if (strncmp(kname, "kand", 4) == 0 ||
        (strncmp(kname, "kor", 3) == 0 && strncmp(kname, "kortest", 7) != 0) ||
        strncmp(kname, "kxor", 4) == 0) {
        if (!arg0_ref || !arg1_ref) return false;
        int ta = lower_expr(c, arena, arg0_ref);
        int tb = lower_expr(c, arena, arg1_ref);
        int res = zc_alloc_temp(c);

        if (zc_simd_has_hw512(c)) {
            c->tgt.used_avx512 = true;
            c->tgt.used_avx = true;
            ir_emit(c, (Instr){.op = OP_KMOVW_TO_K, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ta, .temp_src2 = TEMP_NONE, .imm = 1, .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KMOVW_TO_K, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)tb, .temp_src2 = TEMP_NONE, .imm = 2, .flags_out = 0xFF, .flags_in = 0xFF});
            Opcode op = (strncmp(kname, "kand", 4) == 0) ? OP_KANDW : (strncmp(kname, "kor", 3) == 0 ? OP_KORW : OP_KXORW);
            ir_emit(c, (Instr){.op = op, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                               .imm = 3 | (1 << 4) | (2 << 8), .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KMOVW_FROM_K, .temp_dest = (uint32_t)res, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm = 3, .flags_out = 0xFF, .flags_in = 0xFF});
            if (is_8) {
                int tm = zc_alloc_temp(c);
                ir_emit_mov_imm(c, tm, 0xFF);
                ir_emit_and(c, res, res, tm);
            }
        } else {
            if (strncmp(kname, "kand", 4) == 0) ir_emit_and(c, res, ta, tb);
            else if (strncmp(kname, "kor", 3) == 0) ir_emit_or(c, res, ta, tb);
            else ir_emit_xor(c, res, ta, tb);
            int tm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, tm, mask_val);
            ir_emit_and(c, res, res, tm);
        }
        *out_temp = res;
        return true;
    }

    /* 3. Unary mask operation: knot */
    if (strncmp(kname, "knot", 4) == 0) {
        if (!arg0_ref) return false;
        int ta = lower_expr(c, arena, arg0_ref);
        int res = zc_alloc_temp(c);

        if (zc_simd_has_hw512(c)) {
            c->tgt.used_avx512 = true;
            c->tgt.used_avx = true;
            ir_emit(c, (Instr){.op = OP_KMOVW_TO_K, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ta, .temp_src2 = TEMP_NONE, .imm = 1, .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KNOTW, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                               .imm = 2 | (1 << 4), .flags_out = 0xFF, .flags_in = 0xFF});
            ir_emit(c, (Instr){.op = OP_KMOVW_FROM_K, .temp_dest = (uint32_t)res, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm = 2, .flags_out = 0xFF, .flags_in = 0xFF});
            int tm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, tm, mask_val);
            ir_emit_and(c, res, res, tm);
        } else {
            int tm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, tm, mask_val);
            ir_emit_xor(c, res, ta, tm);
        }
        *out_temp = res;
        return true;
    }

    return false;
}
