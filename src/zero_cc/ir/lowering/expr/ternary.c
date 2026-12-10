/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

int zc_lower_expr_ternary(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        /* C23 decimal ternary: both arms convert to the result
         * width's value form; the selected arm moves into the
         * result (D128: copied into a fresh object). */
        {
            TypeInfo *dt_ti = ast_node_get_typeinfo(c, node);
            int dw = zc_dec_width_ti(dt_ti);
            if (dw && zc_dec_active(c)) {
                ZeroCCASTNode *dc_node = zero_cc_ast_get(arena, node->left);
                TypeInfo *dc_ti = dc_node ? ast_node_get_typeinfo(c, dc_node) : NULL;
                int cond_temp = lower_expr(c, arena, node->left);
                if (dc_ti && dc_ti->is_decimal) {
                    cond_temp = zc_emit_dec_to_bool(c, cond_temp, zc_dec_width_ti(dc_ti));
                } else if (dc_ti && dc_ti->kind == TYPE_KIND_COMPLEX) {
                    cond_temp = zc_lower_complex_truth(c, dc_ti, cond_temp);
                } else if (c->expr.is_float) {
                    int zero_i = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, (uint32_t)zero_i, 0);
                    int zero_f = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                    int cmp_i = zc_alloc_temp(c);
                    ir_emit_cmp(c, (uint32_t)cond_temp, (uint32_t)zero_f);
                    ir_emit_cond_set(c, (uint32_t)cmp_i, CC_NE);
                    cond_temp = cmp_i;
                }
                c->expr.is_float = 0;
                int res_obj = (dw == 128) ? zc_f128_new_obj(c) : zc_alloc_temp(c);
                uint16_t d_else = (uint16_t)c->ir.next_label++;
                uint16_t d_end = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond_temp, d_else);
                {
                    int tv = zc_dec_lower_value(c, arena, node->right, dw);
                    if (dw == 128) {
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, (uint32_t)t128, (uint32_t)tv);
                        ir_emit_store128(c, (uint32_t)t128, (uint32_t)res_obj);
                    } else if (dw == 64) {
                        ir_emit_fmov(c, (uint32_t)res_obj, (uint32_t)tv);
                    } else {
                        ir_emit_mov_reg(c, (uint32_t)res_obj, (uint32_t)tv);
                    }
                }
                ir_emit_jmp(c, d_end);
                ir_emit_label(c, d_else);
                {
                    int ev = zc_dec_lower_value(c, arena, node->aux.alt, dw);
                    if (dw == 128) {
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, (uint32_t)t128, (uint32_t)ev);
                        ir_emit_store128(c, (uint32_t)t128, (uint32_t)res_obj);
                    } else if (dw == 64) {
                        ir_emit_fmov(c, (uint32_t)res_obj, (uint32_t)ev);
                    } else {
                        ir_emit_mov_reg(c, (uint32_t)res_obj, (uint32_t)ev);
                    }
                }
                ir_emit_label(c, d_end);
                c->expr.is_float = (dw == 64);
                return res_obj;
            }
        }
        /* __float128 ternary (quad model): both arms convert to
         * address-form quad objects; the selected arm is copied
         * into a fresh result object. */
        {
            TypeInfo *qt_ti = ast_node_get_typeinfo(c, node);
            if (qt_ti && qt_ti->is_float128 && zc_f128_active(c)) {
                ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
                TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
                int cond_temp = lower_expr(c, arena, node->left);
                if (qc_ti && qc_ti->is_float128 && zc_f128_active(c)) {
                    cond_temp = zc_emit_f128_to_bool(c, cond_temp);
                } else if (qc_ti && qc_ti->kind == TYPE_KIND_COMPLEX) {
                    cond_temp = zc_lower_complex_truth(c, qc_ti, cond_temp);
                } else if (c->expr.is_float) {
                    int zero_i = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zero_i, 0);
                    int zero_f = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                    int cmp_i = zc_alloc_temp(c);
                    ir_emit_cmp(c, (uint32_t)cond_temp, (uint32_t)zero_f);
                    ir_emit_cond_set(c, (uint32_t)cmp_i, CC_NE);
                    cond_temp = cmp_i;
                }
                c->expr.is_float = 0;
                int res_obj = zc_f128_new_obj(c);
                uint16_t q_else = c->ir.next_label++;
                uint16_t q_end = c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond_temp, q_else);
                {
                    int tv = zc_f128_lower_value(c, arena, node->right);
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, tv);
                    ir_emit_store128(c, t128, res_obj);
                }
                ir_emit_jmp(c, q_end);
                ir_emit_label(c, q_else);
                {
                    int ev = zc_f128_lower_value(c, arena, node->aux.alt);
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, ev);
                    ir_emit_store128(c, t128, res_obj);
                }
                ir_emit_label(c, q_end);
                c->expr.is_float = 0;
                return res_obj;
            }
        }
        int64_t tern_const_cond = 0;
        if (c->lto_mode && zc_ast_const_eval(c, arena, node->left, &tern_const_cond)) {
            ASTRef chosen = tern_const_cond ? node->right : node->aux.alt;
            ASTRef untaken = tern_const_cond ? node->aux.alt : node->right;
            TypeInfo *tern_ti = ast_node_get_typeinfo(c, node);
            bool is_struct_tern = type_is_struct_or_union(tern_ti);
            if (!is_struct_tern) {
                ZeroCCASTNode *cn = zero_cc_ast_get(arena, chosen);
                TypeInfo *cti = cn ? ast_node_get_typeinfo(c, cn) : NULL;
                if (type_is_struct_or_union(cti)) is_struct_tern = true;
            }
            int other_is_fp = is_struct_tern ? 0 : ast_expr_is_fp(c, arena, untaken);
            int res_t = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, chosen) : (int)TEMP_NONE;
            if (res_t == TEMP_NONE) res_t = lower_expr(c, arena, chosen);
            if (!is_struct_tern && other_is_fp && !c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                conv = zc_emit_int_to_double_node(c, arena, chosen, res_t, zc_node_is_f32(c, node));
                res_t = conv;
                c->expr.is_float = 1;
            }
            if (!is_struct_tern && tern_ti && !c->expr.is_float &&
                zc_target_is_32bit(c) &&
                (tern_ti->kind == TYPE_KIND_LONG && type_size(tern_ti) == 8) && !c->expr.is_64) {
                int c64 = zc_alloc_temp(c);
                if (tern_ti->modifiers & TYPE_MOD_UNSIGNED) ir_emit_zext32_64(c, c64, res_t);
                else ir_emit_sext32_64(c, c64, res_t);
                res_t = c64;
                c->expr.is_64 = 1;
            }
            return res_t;
        }
        /* Ternary (cond ? then : else) using standard IR.
         *
         * FP arms (Sprint 40): the result temp must be XMM-class, so
         * it must be DEFINED by an FP op (the allocator derives a
         * temp's register class from its defining opcode).  The
         * pre-Sprint-40 code always emitted a GPR MOV_REG and marked
         * the result non-float, so `c ? fa : fb` read an uninitialized
         * GPR and a trailing `(int)` cast lowered to SEXT32 instead
         * of CVTTSD2SI.  Mixed int/FP arms follow the C usual
         * arithmetic conversion: the int arm is cvtsi2sd'd.  The
         * then-arm move is emitted before the else arm is lowered, so
         * the else arm's floatness is predicted with ast_expr_is_fp
         * (conservative: unknown shapes stay on the old int path). */
        int cond_temp = lower_expr(c, arena, node->left);
        {
            /* __float128 condition (quad model): the lowered value
             * is an object ADDRESS - test the quad value itself,
             * whatever the arms' type. */
            ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
            TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
            if (qc_ti && qc_ti->is_float128 && zc_f128_active(c)) {
                cond_temp = zc_emit_f128_to_bool(c, cond_temp);
                c->expr.is_float = 0;
            }
            if (qc_ti && qc_ti->is_decimal && zc_dec_active(c)) {
                /* Decimal condition: test the BID value itself. */
                cond_temp = zc_emit_dec_to_bool(c, cond_temp, zc_dec_width_ti(qc_ti));
                c->expr.is_float = 0;
            }
            if (qc_ti && qc_ti->kind == TYPE_KIND_COMPLEX) {
                /* Complex condition (Sprint 482): nonzero iff either part is. */
                cond_temp = zc_lower_complex_truth(c, qc_ti, cond_temp);
            }
        }
        if (c->expr.is_float) {
            int zero_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_i, 0);
            int zero_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
            int cmp_i = zc_alloc_temp(c);
            ir_emit_cmp(c, cond_temp, zero_f);
            ir_emit_cond_set(c, cmp_i, CC_NE);
            cond_temp = cmp_i;
            c->expr.is_float = 0;
        } else if (zc_target_is_32bit(c) && c->expr.is_64) {
            int zero64 = zc_alloc_temp(c);
            ir_emit_mov64_imm(c, zero64, 0);
            ir_emit_cmp64(c, cond_temp, zero64);
            int cmp_i = zc_alloc_temp(c);
            ir_emit_cond_set(c, cmp_i, CC_NE);
            cond_temp = cmp_i;
            c->expr.is_64 = 0;
        } else if (c->expr.is_128) {
            /* Bare __int128 condition: nonzero iff either half is
             * nonzero - reduce to lo|hi so the branch below tests
             * both halves, not just the low one. */
            int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, cond_temp);
            int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, cond_temp);
            int both = zc_alloc_temp(c); ir_emit_or(c, both, lo, hi);
            cond_temp = both;
            c->expr.is_128 = 0;
        }
        int res_temp = zc_alloc_temp(c);
        uint16_t else_label = c->ir.next_label++;
        uint16_t end_label = c->ir.next_label++;

        int else_may_be_fp = ast_expr_is_fp(c, arena, node->aux.alt);

        ir_emit_je(c, (uint32_t)cond_temp, else_label);

        TypeInfo *tern_ti = ast_node_get_typeinfo(c, node);
        bool is_struct_tern = type_is_struct_or_union(tern_ti);
        if (!is_struct_tern) {
            ZeroCCASTNode *rn = zero_cc_ast_get(arena, node->right);
            TypeInfo *rti = rn ? ast_node_get_typeinfo(c, rn) : NULL;
            if (type_is_struct_or_union(rti)) is_struct_tern = true;
        }

        ZcExprVal tv = {0};
        int then_temp = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, node->right) : (int)TEMP_NONE;
        if (then_temp == TEMP_NONE) { tv = lower_expr_val(c, arena, node->right); then_temp = tv.temp; }
        int then_fp = is_struct_tern ? 0 : tv.is_float;
        int then_64 = (zc_target_is_32bit(c) && tv.is_64);
        int then_128 = is_struct_tern ? 0 : tv.is_128;
        /* __int128 ternary: an arm that is a GPR128 value must move
         * into the result with a 128-bit move (the plain mov_reg
         * below copied only the low half) and the result must carry
         * expr.is_128. The result type decides: both arms
         * convert to it under the usual arithmetic conversions. */
        bool tern_fp = tern_ti && type_is_floating(tern_ti) && !zc_target_is_32bit(c);
        bool tern_is_128 = !is_struct_tern && !tern_fp &&
            (then_128 || (tern_ti && tern_ti->kind == TYPE_KIND_INT128));

        if (tern_is_128) {
            if (!then_128) {
                ZeroCCASTNode *tn = zero_cc_ast_get(arena, node->right);
                const TypeInfo *tti = tn ? ast_node_get_typeinfo(c, tn) : NULL;
                int w = zc_alloc_temp(c);
                if (tti && (tti->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext64_128(c, w, then_temp);
                else ir_emit_sext64_128(c, w, then_temp);
                then_temp = w;
            }
            ir_emit_mov128(c, res_temp, then_temp);
        } else if (then_fp || else_may_be_fp) {
            if (then_fp) {
                ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)then_temp);
            } else {
                int conv = zc_alloc_temp(c);
                conv = zc_emit_int_to_double_node(c, arena, node->right, then_temp, zc_node_is_f32(c, node));
                ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)conv);
            }
        } else if (then_64) {
            ir_emit_mov64(c, res_temp, then_temp);
        } else {
            ir_emit_mov_reg(c, res_temp, then_temp);
        }
        ir_emit_jmp(c, end_label);

        ir_emit_label(c, else_label);
        ZcExprVal ev = {0};
        int else_temp = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, node->aux.alt) : (int)TEMP_NONE;
        if (else_temp == TEMP_NONE) { ev = lower_expr_val(c, arena, node->aux.alt); else_temp = ev.temp; }
        int else_fp = is_struct_tern ? 0 : ev.is_float;
        int else_64 = (zc_target_is_32bit(c) && ev.is_64);
        int else_128 = is_struct_tern ? 0 : ev.is_128;
        int fp_result = is_struct_tern ? 0 : (then_fp || else_fp || else_may_be_fp);
        int is_64_result = (then_64 || else_64);
        int is_128_result = !tern_fp && (tern_is_128 || else_128);

        if (is_128_result) {
            if (!else_128) {
                ZeroCCASTNode *en = zero_cc_ast_get(arena, node->aux.alt);
                const TypeInfo *eti = en ? ast_node_get_typeinfo(c, en) : NULL;
                int w = zc_alloc_temp(c);
                if (eti && (eti->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext64_128(c, w, else_temp);
                else ir_emit_sext64_128(c, w, else_temp);
                else_temp = w;
            }
            ir_emit_mov128(c, res_temp, else_temp);
        } else if (fp_result) {
            if (else_fp) {
                ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)else_temp);
            } else {
                int conv = zc_alloc_temp(c);
                conv = zc_emit_int_to_double_node(c, arena, node->aux.alt, else_temp, zc_node_is_f32(c, node));
                ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)conv);
            }
        } else if (is_64_result) {
            if (!else_64) {
                int c64 = zc_alloc_temp(c);
                ir_emit_sext32_64(c, c64, else_temp);
                else_temp = c64;
            }
            ir_emit_mov64(c, res_temp, else_temp);
        } else {
            ir_emit_mov_reg(c, res_temp, else_temp);
        }

        ir_emit_label(c, end_label);
        c->expr.is_float = fp_result;
        c->expr.is_64 = is_64_result;
        c->expr.is_128 = is_128_result;
        return res_temp;
}
