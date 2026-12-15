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
    (void)arg3; (void)arg4; (void)arg5_ref;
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
        for (int i = 0; i < max_lanes; i++) {
            int t_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, t_i, i);
            int sum_t = zc_alloc_temp(c);
            ir_emit_add(c, sum_t, t1, t_i);
            ir_emit_cmp(c, sum_t, t2);
            int cc = (kind == 0) ? CC_LT : (kind == 1) ? CC_LE :
                     (kind == 2) ? CC_GT : (kind == 3) ? CC_GE :
                     (kind == 4) ? CC_FLT_LT : (kind == 5) ? CC_FLT_LE :
                     (kind == 6) ? CC_FLT_GT : CC_FLT_GE;
            int c_res = zc_alloc_temp(c);
            ir_emit_cond_set(c, c_res, cc);
            uint16_t l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)c_res, l_skip);
            int bit_val = zc_alloc_temp(c);
            ir_emit_mov_imm(c, bit_val, (int64_t)(1ULL << i));
            ir_emit_or(c, res, res, bit_val);
            ir_emit_label(c, l_skip);
        }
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
        /* Emulation over the 64-bit lane mask, reduction identities for
         * empty predicates. */
        int elem_size = 1 << esz;
        int lanes = 64 / elem_size;
        int res = zc_alloc_temp(c);
        if (is_fp) {
            int zero_i = zc_alloc_temp(c);
            int slot = zc_simd_alloc_res128(c, NULL);
            if (kind == 6) {
                ir_emit_mov_imm(c, zero_i, 0);
                ir_emit_store_64(c, zero_i, slot);
            } else {
                ir_emit_mov_imm(c, zero_i, (int64_t)(kind == 7 ? 0xFFF0000000000000ULL
                                                                : 0x7FF0000000000000ULL));
                ir_emit_store_64(c, zero_i, slot);
            }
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
                if (kind == 6) {
                    ir_emit_fadd(c, res, res, val_t);
                } else {
                    ir_emit_cmp(c, (uint32_t)val_t, (uint32_t)res);
                    int c_res = zc_alloc_temp(c);
                    ir_emit_cond_set(c, c_res, kind == 7 ? CC_FLT_GT : CC_FLT_LT);
                    uint16_t l_keep = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)c_res, l_keep);
                    ir_emit_fmov(c, (uint32_t)res, (uint32_t)val_t);
                    ir_emit_label(c, l_keep);
                }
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

    return false;
}
