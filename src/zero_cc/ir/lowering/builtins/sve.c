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

    if (strcmp(sve_name, "plog") == 0) return zc_sve_plog_lower(c, arena, (int)zc_get_imm_arg(arena, arg0_ref), arg1_ref, arg2_ref, arg3_ref, out_temp);

    if (strcmp(sve_name, "ptrue") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int pat = (int)zc_get_imm_arg(arena, arg1_ref);
        int res = zc_alloc_temp(c);
        int elem_size = 1 << esz;
        int max_lanes = 64 / elem_size;
        int count = max_lanes;
        if (pat >= 1 && pat <= 8) count = pat;
        else if (pat == 9) count = 16;
        else if (pat == 10) count = 32;
        else if (pat == 11) count = 64;
        if (count > max_lanes) count = max_lanes;
        uint64_t mask = (count >= 64) ? ~0ULL : ((1ULL << count) - 1);
        ir_emit_mov_imm(c, res, (int64_t)mask);
        if (zc_simd_has_sve(c)) {
            ir_emit(c, (Instr){.op = OP_SVE_PTRUE, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                               .imm = esz, .imm64 = pat, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = zc_sve_pred_spill(c, 1);
            return true;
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
        int res = zc_alloc_temp(c);
        if (zc_simd_has_sve(c)) {
            ir_emit(c, (Instr){.op = OP_SVE_CNT, .temp_dest = (uint32_t)res, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                               .imm = esz, .imm64 = 31,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            ir_emit_mov_imm(c, res, lanes);
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "whilelt") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int t1 = lower_expr(c, arena, arg1_ref);
        int t2 = lower_expr(c, arena, arg2_ref);
        if (zc_simd_has_sve(c)) {
            ir_emit(c, (Instr){.op = OP_SVE_WHILELT, .temp_dest = TEMP_NONE,
                               .temp_src1 = (uint32_t)t1, .temp_src2 = (uint32_t)t2,
                               .imm = esz, .cond = 1, .flags_out = 0xFF, .flags_in = 0xFF});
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
            int c_lt = zc_alloc_temp(c);
            ir_emit_cond_set(c, c_lt, CC_LT);
            uint16_t l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)c_lt, l_skip);
            int bit_val = zc_alloc_temp(c);
            ir_emit_mov_imm(c, bit_val, 1ULL << i);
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
                        if (alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        else          ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = vr, .temp_src1 = va, .temp_src2 = vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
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

    if (strcmp(sve_name, "and") == 0 || strcmp(sve_name, "orr") == 0 || strcmp(sve_name, "eor") == 0) {
        Opcode op = (strcmp(sve_name, "and") == 0) ? OP_SVE_AND :
                    (strcmp(sve_name, "orr") == 0) ? OP_SVE_ORR : OP_SVE_EOR;
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res512(c, NULL);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_sve_emit_load(c, va, a_addr, 2);
            zc_sve_emit_load(c, vb, b_addr, 2);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            zc_sve_emit_store(c, res_addr, vr, 2);
        } else {
            for (size_t i = 0; i < 16; i++) {
                int sa = zc_simd_lane_addr(c, a_addr, i * 4);
                int sb = zc_simd_lane_addr(c, b_addr, i * 4);
                int sr = zc_simd_lane_addr(c, res_addr, i * 4);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                ir_emit_load_32(c, va, sa);
                ir_emit_load_32(c, vb, sb);
                if (op == OP_SVE_AND)      ir_emit_and(c, vr, va, vb);
                else if (op == OP_SVE_ORR) ir_emit_or(c, vr, va, vb);
                else                       ir_emit_xor(c, vr, va, vb);
                ir_emit_store_32(c, vr, sr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    if (strcmp(sve_name, "cmp") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int cond = (int)zc_get_imm_arg(arena, arg1_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg2_ref);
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
                               .imm = esz, .imm64 = (int64_t)(cond | (is_fp << 8)),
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
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int lb = zc_simd_lane_addr(c, b_addr, (size_t)i * elem_size);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                int c_res = zc_alloc_temp(c);
                if (is_fp) {
                    if (elem_size == 4) {
                        ir_emit_vloadss(c, va, la); ir_emit_vloadss(c, vb, lb);
                    } else {
                        ir_emit_vloadsd(c, va, la); ir_emit_vloadsd(c, vb, lb);
                    }
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    ir_emit_cond_set(c, c_res, (cond == 0) ? CC_EQ : CC_FLT_GT);
                } else {
                    if (elem_size == 4) {
                        ir_emit_load_32(c, va, la); ir_emit_load_32(c, vb, lb);
                        ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)va, .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)vb, .temp_src1 = (uint32_t)vb, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                    } else {
                        ir_emit_deref(c, va, la); ir_emit_deref(c, vb, lb);
                    }
                    ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    ir_emit_cond_set(c, c_res, (cond == 0) ? CC_EQ : CC_GT);
                }
                ir_emit_je(c, (uint32_t)c_res, l_skip);
                ir_emit_or(c, res, res, mask_t);
                ir_emit_label(c, l_skip);
            }
        }
        *out_temp = res;
        return true;
    }

    if (strcmp(sve_name, "addv") == 0) {
        int esz = (int)zc_get_imm_arg(arena, arg0_ref);
        int is_fp = (int)zc_get_imm_arg(arena, arg1_ref);
        int pg = lower_expr(c, arena, arg2_ref);
        int a_addr = lower_expr(c, arena, arg3_ref);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c);
            int vr = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load_p(c, va, a_addr, esz, 1);
            ir_emit(c, (Instr){.op = OP_SVE_ADDV, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .imm = esz, .imm64 = is_fp, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            if (is_fp) {
                c->expr.is_float = 1;
                *out_temp = vr;
            } else {
                int slot = zc_simd_alloc_res128(c, NULL);
                ir_emit_vstoresd(c, slot, vr);
                int gpr_res = zc_alloc_temp(c);
                if (esz == 3) ir_emit_deref(c, gpr_res, slot);
                else ir_emit_load_32(c, gpr_res, slot);
                *out_temp = gpr_res;
            }
        } else {
            int res = zc_alloc_temp(c);
            ir_emit_mov_imm(c, res, 0);
            int elem_size = 1 << esz;
            int lanes = 64 / elem_size;
            for (int i = 0; i < lanes; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * elem_size);
                int val_t = zc_alloc_temp(c);
                if (elem_size == 4) {
                    ir_emit_load_32(c, val_t, la);
                    ir_emit(c, (Instr){.op = OP_SEXT32, .temp_dest = (uint32_t)val_t, .temp_src1 = (uint32_t)val_t, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                } else {
                    ir_emit_deref(c, val_t, la);
                }
                ir_emit_add(c, res, res, val_t);
                ir_emit_label(c, l_skip);
            }
            *out_temp = res;
        }
        return true;
    }

    if (strcmp(sve_name, "addv_f32") == 0) {
        int pg = lower_expr(c, arena, arg0_ref);
        int a_addr = lower_expr(c, arena, arg1_ref);
        int res = zc_alloc_temp(c);
        if (zc_simd_has_sve(c)) {
            int va = zc_alloc_temp(c);
            zc_sve_pred_begin(c, pg);
            zc_sve_emit_load_p(c, va, a_addr, 2, 1);
            ir_emit(c, (Instr){.op = OP_SVE_ADDV, .temp_dest = (uint32_t)res,
                               .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .imm = 2, .imm64 = 1, .cond = 1,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            int zero_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_i, 0);
            int zero_addr = zc_simd_alloc_res128(c, NULL);
            ir_emit_store_32(c, zero_i, zero_addr);
            ir_emit_vloadss(c, res, zero_addr);
            for (int i = 0; i < 16; i++) {
                int mask_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_t, 1ULL << i);
                int bit_t = zc_alloc_temp(c);
                ir_emit_and(c, bit_t, pg, mask_t);
                uint16_t l_skip = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)bit_t, l_skip);
                int la = zc_simd_lane_addr(c, a_addr, (size_t)i * 4);
                int val_t = zc_alloc_temp(c);
                ir_emit_vloadss(c, val_t, la);
                ir_emit_fadd(c, res, res, val_t);
                ir_emit_label(c, l_skip);
            }
        }
        c->expr.is_float = 1;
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
