/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/x87_ext80_value.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* Materialize one ternary arm into a fresh complex result object.
 * The arm is either an address-form complex value (copied part by part,
 * converting element form) or a scalar (converted to (value, 0)). The
 * result element stride is the element type size (16 for long double,
 * whose parts hold the double model in the low 8 bytes). */
static int zc_ternary_complex_arm(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                  ASTRef arm_ref, const TypeInfo *res_ti,
                                  int res_addr) {
    const TypeInfo *res_el = res_ti->details.array.base;
    size_t res_esz = res_el ? type_size(res_el) : 8;
    bool res_fp = res_el ? type_is_floating(res_el) : true;
    ZeroCCASTNode *arm = zero_cc_ast_get(arena, arm_ref);
    TypeInfo *arm_ti = arm ? ast_node_get_typeinfo(c, arm) : NULL;
    bool arm_cx = arm_ti && arm_ti->kind == TYPE_KIND_COMPLEX;
    const TypeInfo *arm_el = arm_cx ? arm_ti->details.array.base : NULL;
    size_t arm_esz = arm_el ? type_size(arm_el) : 8;
    bool arm_fp = arm_cx ? (arm_el && type_is_floating(arm_el))
                         : (arm_ti && type_is_floating(arm_ti));
    int val = lower_expr(c, arena, arm_ref);
    if (zc_cx_f128_el_ti(c, res_el)) {
        zc_cx_f128_convert_store(c, res_addr, val, arm_ti, c->expr.is_float);
        c->expr.is_64 = 0;
        c->expr.is_128 = 0;
        return res_addr;
    }
    bool res_quad = res_fp && zc_rv_cx_quad_storage(c, res_esz);
    if (res_quad && arm_cx && arm_fp && arm_esz == res_esz) {
        zc_emit_mem_copy(c, val, res_addr, (unsigned)(2 * res_esz));
        c->expr.is_float = 0;
        c->expr.is_64 = 0;
        c->expr.is_128 = 0;
        return res_addr;
    }
    int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
    if (arm_cx) {
        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)arm_esz);
        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, val, o2);
        if (arm_fp && zc_rv_cx_quad_storage(c, arm_esz)) {
            rh = zc_cx_load_fp_part(c, val, arm_esz, 0);
            li = zc_cx_load_fp_part(c, a2, arm_esz, 0);
        } else if (arm_fp) {
            if (arm_esz == 4) {
                ir_emit_vloadss(c, rh, (uint32_t)val);
                ir_emit_vloadss(c, li, (uint32_t)a2);
            } else {
                ir_emit_vloadsd(c, rh, (uint32_t)val);
                ir_emit_vloadsd(c, li, (uint32_t)a2);
            }
        } else {
            if (arm_esz == 1) { ir_emit_load_byte(c, rh, val); ir_emit_load_byte(c, li, a2); }
            else if (arm_esz == 2) { ir_emit_load_16(c, rh, val); ir_emit_load_16(c, li, a2); }
            else if (arm_esz == 4) { ir_emit_load_32(c, rh, val); ir_emit_load_32(c, li, a2); }
            else { ir_emit_deref(c, rh, val); ir_emit_deref(c, li, a2); }
            if (arm_el) { lower_extend_narrow(c, rh, arm_el); lower_extend_narrow(c, li, arm_el); }
        }
    } else if (c->expr.is_float || zc_ti_is_quad(c, arm_ti)) {
        arm_fp = true;
        if (!c->expr.is_float) val = zc_emit_f128_to_double(c, val);
        ir_emit_fmov(c, rh, (uint32_t)val);
        ir_emit_fmov_imm(c, (uint32_t)li, (int64_t)zc_rodata_double_offset(c, 0.0));
    } else {
        arm_fp = false;
        ir_emit_mov_reg(c, rh, val);
        ir_emit_mov_imm(c, li, 0);
    }
    if (arm_fp && !res_fp) {
        int irh = zc_alloc_temp(c), ili = zc_alloc_temp(c);
        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                           .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ili,
                           .temp_src1 = li, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
        rh = irh; li = ili;
    } else if (!arm_fp && res_fp) {
        int frh = zc_alloc_temp(c), fli = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)frh, (uint32_t)rh);
        ir_emit_cvtsi2sd(c, (uint32_t)fli, (uint32_t)li);
        rh = frh; li = fli;
    } else if (!arm_fp && !res_fp && res_el) {
        lower_extend_narrow(c, rh, res_el);
        lower_extend_narrow(c, li, res_el);
    }
    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)res_esz);
    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, res_addr, o2);
    if (res_quad) {
        zc_cx_store_fp_part(c, res_addr, rh, res_esz, 0);
        zc_cx_store_fp_part(c, a2, li, res_esz, 0);
    } else if (res_fp) {
        if (res_esz == 4) {
            ir_emit_vstoress(c, (uint32_t)res_addr, (uint32_t)rh);
            ir_emit_vstoress(c, (uint32_t)a2, (uint32_t)li);
        } else {
            ir_emit_vstoresd(c, (uint32_t)res_addr, (uint32_t)rh);
            ir_emit_vstoresd(c, (uint32_t)a2, (uint32_t)li);
        }
    } else {
        if (res_esz == 1) { ir_emit_store_byte(c, rh, res_addr); ir_emit_store_byte(c, li, a2); }
        else if (res_esz == 2) { ir_emit_store_16(c, rh, res_addr); ir_emit_store_16(c, li, a2); }
        else if (res_esz == 4) { ir_emit_store_32(c, rh, res_addr); ir_emit_store_32(c, li, a2); }
        else { ir_emit_store_64(c, rh, res_addr); ir_emit_store_64(c, li, a2); }
    }
    c->expr.is_float = 0;
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;
    return res_addr;
}

static int zc_ternary_complex_result_obj(ZeroCCCompiler *c, const TypeInfo *res_ti) {
    const TypeInfo *res_el = res_ti->details.array.base;
    size_t res_esz = res_el ? type_size(res_el) : 8;
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += (int32_t)(2 * res_esz);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    return addr;
}

/* An ILP32 integer conditional with a 64-bit common type defines both
 * words on each incoming edge. Widen a 32-bit source using its own
 * signedness: unsigned int -> signed long long still zero-extends, and
 * signed int -> unsigned long long still sign-extends modulo 2^64. */
static bool zc_ternary_ilp32_i64(ZeroCCCompiler *c, const TypeInfo *t) {
    return zc_target_is_32bit(c) && t && t->kind == TYPE_KIND_LONG && type_size(t) == 8;
}

static int zc_ternary_widen_i64(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ASTRef ref, int src) {
    ZeroCCASTNode *arm = zero_cc_ast_get(arena, ref);
    const TypeInfo *t = arm ? ast_node_get_typeinfo(c, arm) : NULL;
    int dst = zc_alloc_temp(c);
    if (t && (t->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext32_64(c, dst, src);
    else ir_emit_sext32_64(c, dst, src);
    return dst;
}

/* Address of one record arm. Every record ?: yields an address (see
 * zc_record_expr_repr), but an arm such as a small call result arrives
 * in registers and has to be stored first. */
static int zc_ternary_record_arm(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ASTRef ref, const TypeInfo *res_ti) {
    int addr = zero_cc_lower_lvalue_addr(c, arena, ref);
    if (addr != TEMP_NONE) return addr;
    size_t size = res_ti ? type_size(res_ti) : 0;
    if (!size || zc_record_expr_is_addr(c, arena, ref)) return lower_expr(c, arena, ref);
    return zc_lower_record_copy(c, arena, ref, size);
}

static int zc_lower_ternary_arms(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                 ZeroCCASTNode *node);

int zc_lower_expr_ternary(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    if (node->right != AST_NULL) return zc_lower_ternary_arms(c, arena, ref, node);
    /* GNU `a ?: b`: the condition is also the first arm, evaluated once. */
    ZeroCCASTNode both = *node;
    both.right = node->left;
    struct ZcSavedOperand outer = c->expr.saved;
    c->expr.saved = (struct ZcSavedOperand){.ref = node->left};
    int t = zc_lower_ternary_arms(c, arena, ref, &both);
    c->expr.saved = outer;
    return t;
}

static int zc_ternary_addr128(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arm,
                              const ZcExprVal *v, int temp) {
    ZeroCCASTNode *n = zero_cc_ast_get(arena, arm);
    const TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    if (v->is_128 || (ti && ti->kind == TYPE_KIND_INT128)) return temp;
    return zc_w32_i128_from_scalar(c, temp, v->is_64 != 0,
                                   ti && (ti->modifiers & TYPE_MOD_UNSIGNED));
}

static int zc_lower_ternary_arms(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                 ZeroCCASTNode *node) {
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
                if (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left)))
                    cond_temp = zc_ext80_truth(c, cond_temp, false);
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
            if (qt_ti && zc_ti_is_quad(c, qt_ti)) {
                ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
                TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
                int cond_temp = lower_expr(c, arena, node->left);
                if (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left)))
                    cond_temp = zc_ext80_truth(c, cond_temp, false);
                if (qc_ti && zc_ti_is_quad(c, qc_ti)) {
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
                    zc_copy_quad_obj(c, tv, res_obj);
                }
                ir_emit_jmp(c, q_end);
                ir_emit_label(c, q_else);
                {
                    int ev = zc_f128_lower_value(c, arena, node->aux.alt);
                    zc_copy_quad_obj(c, ev, res_obj);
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
            if (tern_ti && tern_ti->kind == TYPE_KIND_COMPLEX) {
                int res_obj = zc_ternary_complex_result_obj(c, tern_ti);
                return zc_ternary_complex_arm(c, arena, chosen, tern_ti, res_obj);
            }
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
            if (!is_struct_tern && !c->expr.is_float && !c->expr.is_64 &&
                zc_ternary_ilp32_i64(c, tern_ti)) {
                res_t = zc_ternary_widen_i64(c, arena, chosen, res_t);
                c->expr.is_64 = 1;
            }
            /* Sprint 533: normalize to the common type (see the
             * non-const path below). */
            if (!is_struct_tern && tern_ti && !c->expr.is_float && !c->expr.is_128)
                lower_extend_narrow(c, res_t, tern_ti);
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
        if (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left)))
            cond_temp = zc_ext80_truth(c, cond_temp, false);
        {
            /* __float128 condition (quad model): the lowered value
             * is an object ADDRESS - test the quad value itself,
             * whatever the arms' type. */
            ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
            TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
            if (qc_ti && zc_ti_is_quad(c, qc_ti)) {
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
        }
        if (c->expr.is_128) cond_temp = zc_i128_truth(c, cond_temp);
        {
            /* Complex result: both arms convert to the common complex
             * type and materialize into a fresh address-form object.
             * The scalar path below would move the complex arm's object
             * address as if it were the value. */
            TypeInfo *cx_tern_ti = ast_node_get_typeinfo(c, node);
            if (cx_tern_ti && cx_tern_ti->kind == TYPE_KIND_COMPLEX) {
                int res_obj = zc_ternary_complex_result_obj(c, cx_tern_ti);
                uint16_t cx_else = c->ir.next_label++;
                uint16_t cx_end = c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cond_temp, cx_else);
                zc_ternary_complex_arm(c, arena, node->right, cx_tern_ti, res_obj);
                ir_emit_jmp(c, cx_end);
                ir_emit_label(c, cx_else);
                zc_ternary_complex_arm(c, arena, node->aux.alt, cx_tern_ti, res_obj);
                ir_emit_label(c, cx_end);
                c->expr.is_float = 0;
                return res_obj;
            }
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
        const bool tern_i64 = !is_struct_tern && zc_ternary_ilp32_i64(c, tern_ti);

        ZcExprVal tv = {0};
        int then_temp = is_struct_tern ? zc_ternary_record_arm(c, arena, node->right, tern_ti) : (int)TEMP_NONE;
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
        /* ILP32 __int128 values are object addresses (wide32.c): each arm
         * becomes an address and moves like a pointer. */
        const bool addr128 = zc_target_is_32bit(c) && !is_struct_tern &&
            tern_ti && tern_ti->kind == TYPE_KIND_INT128;
        bool tern_is_128 = !addr128 && !is_struct_tern && !tern_fp &&
            (then_128 || (tern_ti && tern_ti->kind == TYPE_KIND_INT128));

        if (addr128) {
            then_temp = zc_ternary_addr128(c, arena, node->right, &tv, then_temp);
            ir_emit_mov_reg(c, res_temp, then_temp);
        } else if (tern_is_128) {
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
        } else if (then_64 || tern_i64) {
            if (!then_64) then_temp = zc_ternary_widen_i64(c, arena, node->right, then_temp);
            ir_emit_mov64(c, res_temp, then_temp);
        } else {
            ir_emit_mov_reg(c, res_temp, then_temp);
        }
        ir_emit_jmp(c, end_label);

        ir_emit_label(c, else_label);
        ZcExprVal ev = {0};
        int else_temp = is_struct_tern ? zc_ternary_record_arm(c, arena, node->aux.alt, tern_ti) : (int)TEMP_NONE;
        if (else_temp == TEMP_NONE) { ev = lower_expr_val(c, arena, node->aux.alt); else_temp = ev.temp; }
        int else_fp = is_struct_tern ? 0 : ev.is_float;
        int else_64 = (zc_target_is_32bit(c) && ev.is_64);
        int else_128 = is_struct_tern ? 0 : ev.is_128;
        int fp_result = is_struct_tern ? 0 : (then_fp || else_fp || else_may_be_fp);
        int is_64_result = (tern_i64 || then_64 || else_64);
        int is_128_result = !tern_fp && (addr128 || tern_is_128 || else_128);

        if (addr128) {
            else_temp = zc_ternary_addr128(c, arena, node->aux.alt, &ev, else_temp);
            ir_emit_mov_reg(c, res_temp, else_temp);
            is_64_result = 0;
        } else if (is_128_result) {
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
                if (tern_i64) {
                    else_temp = zc_ternary_widen_i64(c, arena, node->aux.alt, else_temp);
                } else {
                    int c64 = zc_alloc_temp(c);
                    ir_emit_sext32_64(c, c64, else_temp);
                    else_temp = c64;
                }
            }
            ir_emit_mov64(c, res_temp, else_temp);
        } else {
            ir_emit_mov_reg(c, res_temp, else_temp);
        }

        ir_emit_label(c, end_label);
        /* Sprint 533 (rotating-seed fuzz find, seed 20261214209): arms
         * move into the result temp raw, so a signed arm of an
         * unsigned common type stays sign-extended in the 64-bit temp
         * and a widening consumer reads -10830 where C has the
         * unsigned-int value 4294956466.  Normalize the joined result
         * to the common type width/signedness. */
        if (!is_struct_tern && tern_ti && !fp_result && !is_128_result)
            lower_extend_narrow(c, res_temp, tern_ti);
        c->expr.is_float = fp_result;
        c->expr.is_64 = is_64_result;
        c->expr.is_128 = is_128_result;
        return res_temp;
}
