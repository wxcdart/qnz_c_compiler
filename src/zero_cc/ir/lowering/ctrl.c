/* AST Lowering - Control Flow Statement Lowering (if/while/for/switch/goto)
 *
 * Extracted from lowering/stmt.c.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "zero_cc/ir/lowering/x87_ext80_complex.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/opt/opt_pgo.h"

/* Truth value of a complex object (address form in cond_temp): nonzero iff
 * either part is nonzero. Float parts compare against 0.0; integer parts are
 * loaded at their own width and or-ed (Sprint 482: they used to be read as
 * float bit patterns, so a part of 0x80000000 looked like -0.0, and the ternary
 * operator had no complex test at all). */
int zc_lower_complex_truth(ZeroCCCompiler *c, const TypeInfo *cond_ti, int cond_temp) {
    const TypeInfo *cbase = cond_ti->details.array.base;
    if (zc_cx_f128_el_ti(c, cbase)) return zc_cx_f128_truth(c, cond_temp);
    if (zc_ext80_exp_type(c, cbase)) {
        int real = zc_ext80_truth(c, cond_temp, false);
        int imag = zc_ext80_truth(c, zc_ext80_part_addr(c, cond_temp, 16), false);
        int res = zc_alloc_temp(c);
        ir_emit_or(c, res, real, imag);
        return res;
    }
    size_t esz = cbase ? type_size(cbase) : 8;
    int half = zc_cx_elem_half_ti(cbase);
    bool is_fp = cbase ? zc_cx_elem_fp_ti(cbase) : true;
    if (is_fp && half == 0 && esz != 4 && esz != 8 && esz != 16) esz = 8; /* LD stride 16 */
    if (!is_fp && esz != 1 && esz != 2 && esz != 4 && esz != 8) esz = 4;
    zc_reject_wide_complex_op32(c, is_fp, esz);
    int rh = zc_alloc_temp(c);
    int li = zc_alloc_temp(c);
    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)esz);
    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, cond_temp, o2);
    if (!is_fp) {
        if (esz == 1) { ir_emit_load_byte(c, rh, cond_temp); ir_emit_load_byte(c, li, a2); }
        else if (esz == 2) { ir_emit_load_16(c, rh, cond_temp); ir_emit_load_16(c, li, a2); }
        else if (esz == 4) { ir_emit_load_32(c, rh, cond_temp); ir_emit_load_32(c, li, a2); }
        else { ir_emit_deref(c, rh, cond_temp); ir_emit_deref(c, li, a2); }
        int res = zc_alloc_temp(c);
        ir_emit_or(c, res, rh, li);
        c->expr.is_float = 0;
        c->expr.is_64 = 0;
        return res;
    }
    rh = zc_cx_load_fp_part(c, cond_temp, esz, half);
    li = zc_cx_load_fp_part(c, a2, esz, half);
    int zf = zc_alloc_temp(c);
    ir_emit_fmov_imm(c, (uint32_t)zf, (int64_t)zc_rodata_double_offset(c, 0.0));
    int cr = zc_alloc_temp(c);
    ir_emit_cmp(c, rh, zf);
    ir_emit_cond_set(c, cr, CC_NE);
    int ci = zc_alloc_temp(c);
    ir_emit_cmp(c, li, zf);
    ir_emit_cond_set(c, ci, CC_NE);
    int res = zc_alloc_temp(c);
    ir_emit_or(c, res, cr, ci);
    c->expr.is_float = 0;
    return res;
}

int zc_complex_to_scalar(ZeroCCCompiler *c, int addr, const TypeInfo *src_ti,
                         bool dst_is_fp, bool dst_is_bool,
                         size_t dst_size, bool dst_unsigned) {
    if (dst_is_bool) {
        int truth = zc_lower_complex_truth(c, src_ti, addr);
        /* For integer complex, the truth helper returns the OR of the
         * components. A C _Bool value must be exactly 0 or 1. */
        const TypeInfo *elem = src_ti->details.array.base;
        if (elem && !zc_cx_elem_fp_ti(elem)) lower_bool_normalize(c, truth);
        return truth;
    }
    const TypeInfo *cbase = src_ti ? src_ti->details.array.base : NULL;
    if (zc_cx_f128_el_ti(c, cbase)) {
        /* Real part, converted exactly from binary128. A quad
         * destination is the part object itself. */
        if (dst_is_fp && dst_size == 16) {
            c->expr.is_float = 0;
            return zc_emit_f128_copy(c, addr);
        }
        return zc_f128_convert_from(c, addr,
                                    dst_is_fp ? (dst_size == 4 ? TYPE_KIND_FLOAT
                                                               : TYPE_KIND_DOUBLE)
                                              : TYPE_KIND_LONG,
                                    dst_size, dst_unsigned, false, false);
    }
    if (zc_ext80_exp_type(c, cbase)) {
        if (dst_is_fp) return dst_size == 16 ? addr : zc_ext80_to_scalar(c, addr, dst_size == 4);
        return zc_ext80_to_int(c, addr, dst_size, dst_unsigned);
    }
    size_t esz = cbase ? type_size(cbase) : 8;
    int half = zc_cx_elem_half_ti(cbase);
    bool is_fp = cbase ? zc_cx_elem_fp_ti(cbase) : true;
    if (!is_fp && esz != 1 && esz != 2 && esz != 4 && esz != 8) esz = 4;
    zc_reject_wide_complex_op32(c, is_fp, esz);
    int rh = zc_alloc_temp(c);
    if (is_fp) {
        rh = zc_cx_load_fp_part(c, addr, esz, half);
    } else {
        if (esz == 1) ir_emit_load_byte(c, rh, addr);
        else if (esz == 2) ir_emit_load_16(c, rh, addr);
        else if (esz == 4) ir_emit_load_32(c, rh, addr);
        else ir_emit_deref(c, rh, addr);
        if (cbase) lower_extend_narrow(c, rh, cbase);
    }
    if (dst_is_fp) {
        if (!is_fp) {
            int f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)rh);
            rh = f;
        }
        c->expr.is_float = 1;
        c->expr.is_64 = 0;
        return rh;
    }
    if (is_fp) {
        int it = zc_alloc_temp(c);
        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = it,
                           .temp_src1 = rh, .temp_src2 = TEMP_NONE,
                           .imm = 0, .label_idx = 0});
        rh = it;
    }
    if (dst_size > 0 && dst_size < 8) {
        if (dst_unsigned) ir_emit_zext(c, rh, (int)dst_size);
        else ir_emit_sext(c, rh, (int)dst_size);
    }
    c->expr.is_float = 0;
    c->expr.is_64 = (dst_size == 8 && zc_target_is_32bit(c)) ? 1 : 0;
    return rh;
}

/* A __float128 / binary128 long double or decimal operand is an object
 * address or a BID pattern: test the value, not the bits. */
static int zc_lower_wide_fp_truth(ZeroCCCompiler *c, const TypeInfo *ti, int temp) {
    if (zc_ti_is_quad(c, ti)) temp = zc_emit_f128_to_bool(c, temp);
    else if (ti && ti->is_decimal && zc_dec_active(c))
        temp = zc_emit_dec_to_bool(c, temp, zc_dec_width_ti(ti));
    else return TEMP_NONE;
    c->expr.is_float = 0;
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;
    return temp;
}

/* Logical AND (&&) / OR (||): C99 6.5.13/6.5.14 short-circuit
 * evaluation. The right operand is evaluated ONLY if the left
 * operand does not determine the result (`p && *p` must not
 * dereference a null `p`). */
int zc_lower_short_circuit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    int result_temp = zc_alloc_temp(c);
    uint16_t rhs_label = c->ir.next_label++;
    uint16_t end_label = c->ir.next_label++;
    ZcExprVal lcv = lower_expr_val(c, arena, node->left);
    int lc = lcv.temp;
    {
        const ZeroCCASTNode *lcx = zero_cc_ast_get(arena, node->left);
        TypeInfo *lcx_ti = lcx ? ast_node_get_typeinfo(c, lcx) : NULL;
        int wide = zc_lower_wide_fp_truth(c, lcx_ti, lc);
        if (wide != TEMP_NONE) {
            lc = wide;
            lcv.is_float = false; lcv.is_64 = false; lcv.is_128 = false;
        } else if (zc_ext80_exp_type(c, lcx_ti)) {
            lc = zc_ext80_truth(c, lc, false);
        } else if (lcx_ti && lcx_ti->kind == TYPE_KIND_COMPLEX) {
            /* Sprint 482: a complex operand is true when either part is. */
            lc = zc_lower_complex_truth(c, lcx_ti, lc);
            lcv.is_float = false; lcv.is_64 = false; lcv.is_128 = false;
        }
    }
    if (lcv.is_128) {
        lc = zc_i128_truth(c, lc);
    } else if (lcv.is_float) {
        int zero_f = zc_alloc_temp(c);
        ir_emit_fmov_imm(c, (uint32_t)zero_f, (int64_t)zc_rodata_double_offset(c, 0.0));
        int cmp_i = zc_alloc_temp(c);
        ir_emit_cmp(c, lc, zero_f);
        ir_emit_cond_set(c, cmp_i, CC_NE);
        lc = cmp_i;
        c->expr.is_float = 0;
    } else if (zc_target_is_32bit(c) && lcv.is_64) {
        int zero64 = zc_alloc_temp(c);
        ir_emit_mov64_imm(c, zero64, 0);
        ir_emit_cmp64(c, lc, zero64);
        int cmp_i = zc_alloc_temp(c);
        ir_emit_cond_set(c, cmp_i, CC_NE);
        lc = cmp_i;
        c->expr.is_64 = 0;
    }
    if (node->aux.op == TK_LOGAND) {
        ir_emit_mov_imm(c, result_temp, 0);
        ir_emit_je(c, (uint32_t)lc, end_label);
    } else {
        ir_emit_mov_imm(c, result_temp, 1);
        ir_emit_jne(c, (uint32_t)lc, end_label);
    }
    ir_emit_label(c, rhs_label);
    ZcExprVal rcv = lower_expr_val(c, arena, node->right);
    int rc = rcv.temp;
    int rt = zc_alloc_temp(c);
    {
        const ZeroCCASTNode *rcx = zero_cc_ast_get(arena, node->right);
        TypeInfo *rcx_ti = rcx ? ast_node_get_typeinfo(c, rcx) : NULL;
        int wide = zc_lower_wide_fp_truth(c, rcx_ti, rc);
        if (wide != TEMP_NONE) {
            rc = wide;
            rcv.is_float = false; rcv.is_64 = false; rcv.is_128 = false;
        } else if (zc_ext80_exp_type(c, rcx_ti)) {
            rc = zc_ext80_truth(c, rc, false);
        } else if (rcx_ti && rcx_ti->kind == TYPE_KIND_COMPLEX) {
            rc = zc_lower_complex_truth(c, rcx_ti, rc);
            rcv.is_float = false; rcv.is_64 = false; rcv.is_128 = false;
        }
    }
    if (rcv.is_128) {
        ir_emit_mov_reg(c, rt, zc_i128_truth(c, rc));
    } else if (rcv.is_float) {
        int zero_f = zc_alloc_temp(c);
        ir_emit_fmov_imm(c, (uint32_t)zero_f, (int64_t)zc_rodata_double_offset(c, 0.0));
        ir_emit_cmp(c, rc, zero_f);
        ir_emit_cond_set(c, rt, CC_NE);
        c->expr.is_float = 0;
    } else if (zc_target_is_32bit(c) && rcv.is_64) {
        int zero64 = zc_alloc_temp(c);
        ir_emit_mov64_imm(c, zero64, 0);
        ir_emit_cmp64(c, rc, zero64);
        ir_emit_cond_set(c, rt, CC_NE);
        c->expr.is_64 = 0;
    } else {
        ir_emit_cmp_zero(c, rc);
        ir_emit_cond_set(c, rt, CC_NE);
    }
    ir_emit_mov_reg(c, result_temp, rt);
    ir_emit_label(c, end_label);
    c->expr.is_float = 0;
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;  /* the result is a plain int */
    return result_temp;
}

int zc_lower_condition_as_int(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef expr_ref) {
    TypeInfo *cond_ti = (expr_ref != AST_NULL) ? ast_node_get_typeinfo(c, zero_cc_ast_get(arena, expr_ref)) : NULL;
    int cond_temp = lower_expr(c, arena, expr_ref);
    if (zc_ext80_exp_type(c, cond_ti)) return zc_ext80_truth(c, cond_temp, false);
    if (zc_ti_is_quad(c, cond_ti)) {
        /* __float128 condition (quad model): the lowered value is an
         * address-form object; truth is the exact nonzero test. */
        int b = zc_emit_f128_to_bool(c, cond_temp);
        c->expr.is_float = 0;
        return b;
    }
    if (cond_ti && cond_ti->is_decimal && zc_dec_active(c)) {
        /* Decimal condition: truth is the exact BID nonzero test
         * (a decimal zero's pattern is a nonzero double bit pattern,
         * so the FP path below would call 0.00dd true). */
        int b = zc_emit_dec_to_bool(c, cond_temp, zc_dec_width_ti(cond_ti));
        c->expr.is_float = 0;
        return b;
    }
    if (cond_ti && cond_ti->kind == TYPE_KIND_COMPLEX) return zc_lower_complex_truth(c, cond_ti, cond_temp);
    if (c->expr.is_128 || (cond_ti && cond_ti->kind == TYPE_KIND_INT128))
        return zc_i128_truth(c, cond_temp);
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
    return cond_temp;
}

/* Only prove conditions that need no runtime evaluation. In particular a
 * known left operand can decide && or || without visiting its right side. */
static bool zc_if_literal_truth(ZeroCCASTArena *arena, ASTRef ref, unsigned depth, bool *out) {
    if (depth > 64 || ref == AST_NULL) return false;
    const ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (n->tag == NODE_INT || n->tag == NODE_BOOL) {
        *out = n->int_val != 0;
        return true;
    }
    if (n->tag == NODE_UNOP && n->aux.op == TK_BANG) {
        if (!zc_if_literal_truth(arena, n->left, depth + 1, out)) return false;
        *out = !*out;
        return true;
    }
    if (n->tag != NODE_BINOP || (n->aux.op != TK_LOGAND && n->aux.op != TK_LOGOR)) return false;
    if (!zc_if_literal_truth(arena, n->left, depth + 1, out)) return false;
    if ((n->aux.op == TK_LOGAND && !*out) || (n->aux.op == TK_LOGOR && *out)) return true;
    return zc_if_literal_truth(arena, n->right, depth + 1, out);
}

void lower_stmt_if(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (!node) return;
    bool truth;
    if (!c->opts.profile_generate && !c->opts.profile_use &&
        zc_if_literal_truth(arena, node->left, 0, &truth)) {
        ASTRef dead = truth ? node->aux.alt : node->right;
        /* goto and an enclosing switch can enter a constant-dead arm. */
        if (!zc_stmt_has_external_entry(arena, dead)) {
            ASTRef taken = truth ? node->right : node->aux.alt;
            if (taken != AST_NULL) lower_node(c, arena, taken);
            return;
        }
    }
    int64_t const_cond = 0;
    if (c->lto_mode && zc_ast_const_eval(c, arena, node->left, &const_cond)) {
        ASTRef taken = const_cond ? node->right : node->aux.alt;
        ASTRef dead = const_cond ? node->aux.alt : node->right;
        if (dead == AST_NULL || (!zero_cc_ast_has_label_goto(arena, dead) &&
                                 !zc_stmt_has_external_entry(arena, dead))) {
            if (taken != AST_NULL) lower_node(c, arena, taken);
            return;
        }
    }
    int cond_temp = zc_lower_condition_as_int(c, arena, node->left);
    uint16_t else_label = c->ir.next_label++;
    uint16_t end_label = c->ir.next_label++;
    uint32_t then_block = ++c->opts.pgo_block_seq;
    uint32_t else_block = ++c->opts.pgo_block_seq;
    const char *fn_name = zero_cc_get_current_fn(c) ? zero_cc_get_current_fn(c)->name : NULL;

    ir_emit_je(c, (uint32_t)cond_temp, else_label);
    zc_pgo_emit_hit(c, fn_name, then_block);
    lower_node(c, arena, node->right);
    ir_emit_jmp(c, end_label);
    ir_emit_label(c, else_label);
    zc_pgo_emit_hit(c, fn_name, else_block);
    if (node->aux.alt != AST_NULL) {
        lower_node(c, arena, node->aux.alt);
    }
    ir_emit_label(c, end_label);
}

void lower_stmt_while(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    c->lowering.vla.loop_depth++;
    if (!node) return;
    uint16_t loop_start = c->ir.next_label++;
    uint16_t loop_exit = c->ir.next_label++;
    uint32_t body_block = ++c->opts.pgo_block_seq;
    const char *fn_name = zero_cc_get_current_fn(c) ? zero_cc_get_current_fn(c)->name : NULL;
    label_patcher_enter_loop(&c->label_patcher, loop_exit, loop_start);
    ir_emit_label(c, loop_start);
    int cond_temp = zc_lower_condition_as_int(c, arena, node->left);
    ir_emit_je(c, (uint32_t)cond_temp, loop_exit);
    zc_pgo_emit_hit(c, fn_name, body_block);
    lower_node(c, arena, node->right);
    ir_emit_jmp(c, loop_start);
    ir_emit_label(c, loop_exit);
    label_patcher_exit_loop(&c->label_patcher);
    c->lowering.vla.loop_depth--;
}

void lower_stmt_do_while(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    c->lowering.vla.loop_depth++;
    if (!node) return;
    uint16_t loop_start = c->ir.next_label++;
    uint16_t loop_cond = c->ir.next_label++;
    uint16_t loop_exit = c->ir.next_label++;
    label_patcher_enter_loop(&c->label_patcher, loop_exit, loop_cond);
    ir_emit_label(c, loop_start);
    uint32_t body_block = ++c->opts.pgo_block_seq;
    const char *fn_name = zero_cc_get_current_fn(c) ? zero_cc_get_current_fn(c)->name : NULL;
    zc_pgo_emit_hit(c, fn_name, body_block);
    lower_node(c, arena, node->right);
    ir_emit_label(c, loop_cond);
    int cond_temp = zc_lower_condition_as_int(c, arena, node->left);
    ir_emit_jne(c, (uint32_t)cond_temp, loop_start);
    ir_emit_label(c, loop_exit);
    label_patcher_exit_loop(&c->label_patcher);
    c->lowering.vla.loop_depth--;
}

void lower_stmt_for(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    c->lowering.vla.loop_depth++;
    if (!node) return;
    int32_t saved_for_bound = c->loc.lookup_bound;
    size_t for_entry = node->desig_idx ? node->desig_idx - 1 : 0;
    size_t for_end = node->desig_idx && node->aux.op ? node->aux.op - 1 : 0;
    if (node->aux.op != 0) c->loc.lookup_bound = (int32_t)(node->aux.op - 1);
    /* Init: `for (int i = 0, j = 5; ...)` chains its declarators through
     * ->next, so lower every declarator, not just the first. */
    for (ASTRef init_ref = node->left; init_ref != AST_NULL; ) {
        ZeroCCASTNode *init_n = zero_cc_ast_get(arena, init_ref);
        if (!init_n) break;
        ASTRef next_ref = init_n->next;
        lower_node(c, arena, init_ref);
        init_ref = next_ref;
    }
    uint16_t loop_start = c->ir.next_label++;
    uint16_t loop_step = c->ir.next_label++;
    uint16_t loop_exit = c->ir.next_label++;
    uint32_t body_block = ++c->opts.pgo_block_seq;
    const char *fn_name = zero_cc_get_current_fn(c) ? zero_cc_get_current_fn(c)->name : NULL;
    label_patcher_enter_loop(&c->label_patcher, loop_exit, loop_step);
    ir_emit_label(c, loop_start);
    if (node->right != AST_NULL) {
        int cond_temp = zc_lower_condition_as_int(c, arena, node->right);
        ir_emit_je(c, (uint32_t)cond_temp, loop_exit);
    }
    zc_pgo_emit_hit(c, fn_name, body_block);
    if (node->aux.alt != AST_NULL) {
        lower_node(c, arena, node->aux.alt);
    }
    ir_emit_label(c, loop_step);
    if (node->aux.step != AST_NULL) {
        lower_expr(c, arena, node->aux.step);
    }
    ir_emit_jmp(c, loop_start);
    ir_emit_label(c, loop_exit);
    label_patcher_exit_loop(&c->label_patcher);
    c->loc.lookup_bound = saved_for_bound;
    /* C11 6.8.5: the init declarations end with the loop. */
    if (c->lowering.inlining.active_depth == 0) zc_end_local_scope(c, for_entry, for_end);
    c->lowering.vla.loop_depth--;
}

static void zc_switch_promote_temp(ZeroCCCompiler *c, int temp, int promote_mode) {
    if (promote_mode == 1) {
        ir_emit_zext(c, temp, 4);
    } else if (promote_mode == 2) {
        ir_emit_sext(c, temp, 4);
    }
}

static void collect_switch_cases(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                 int cond_temp, uint16_t *default_label,
                                 int promote_mode, int cond_unsigned) {
    while (ref != AST_NULL) {
        ZeroCCASTNode *sn = zero_cc_ast_get(arena, ref);
        if (!sn) break;
        if (sn->tag == NODE_SWITCH) {
            ref = sn->next;
            continue;
        }
        if (sn->tag == NODE_CASE) {
            sn->aux.alt = c->ir.next_label++;
            uint16_t case_label = (uint32_t)sn->aux.alt;
            if (sn->aux.step != 0) {
                ZeroCCASTNode *low_n = zero_cc_ast_get(arena, sn->left);
                ZeroCCASTNode *high_n = zero_cc_ast_get(arena, (ASTRef)sn->aux.step);
                bool range_unsigned = (cond_unsigned != 0) ||
                                      zero_cc_binop_is_unsigned(c, arena, sn->left, (ASTRef)sn->aux.step) ||
                                      (low_n && high_n && low_n->tag == NODE_INT &&
                                       high_n->tag == NODE_INT &&
                                       low_n->int_val >= 0 && high_n->int_val < 0);
                int low_temp = lower_expr(c, arena, sn->left);
                zc_switch_promote_temp(c, low_temp, promote_mode);
                int high_temp = lower_expr(c, arena, (ASTRef)sn->aux.step);
                zc_switch_promote_temp(c, high_temp, promote_mode);
                int flag_low = zc_alloc_temp(c);
                ir_emit_cmp(c, cond_temp, low_temp);
                ir_emit_cond_set(c, flag_low, range_unsigned ? CC_FLT_GE : CC_GE);
                int flag_high = zc_alloc_temp(c);
                ir_emit_cmp(c, cond_temp, high_temp);
                ir_emit_cond_set(c, flag_high, range_unsigned ? CC_FLT_LE : CC_LE);
                int in_range = zc_alloc_temp(c);
                ir_emit_and(c, in_range, flag_low, flag_high);
                ir_emit_jne(c, (uint32_t)in_range, case_label);
            } else {
                int val_temp = lower_expr(c, arena, sn->left);
                zc_switch_promote_temp(c, val_temp, promote_mode);
                int flag_temp = zc_alloc_temp(c);
                ir_emit_cmp(c, cond_temp, val_temp);
                ir_emit_cond_set(c, flag_temp, CC_EQ);
                ir_emit_jne(c, (uint32_t)flag_temp, case_label);
            }
            if (sn->right != AST_NULL) {
                collect_switch_cases(c, arena, sn->right, cond_temp, default_label, promote_mode, cond_unsigned);
            }
        } else if (sn->tag == NODE_DEFAULT) {
            sn->aux.alt = c->ir.next_label++;
            *default_label = (uint32_t)sn->aux.alt;
            if (sn->left != AST_NULL) {
                collect_switch_cases(c, arena, sn->left, cond_temp, default_label, promote_mode, cond_unsigned);
            }
        } else if (sn->tag == NODE_BLOCK) {
            collect_switch_cases(c, arena, sn->left, cond_temp, default_label, promote_mode, cond_unsigned);
        } else if (sn->tag == NODE_IF) {
            collect_switch_cases(c, arena, sn->right, cond_temp, default_label, promote_mode, cond_unsigned);
            if (sn->aux.alt != AST_NULL) {
                collect_switch_cases(c, arena, (ASTRef)sn->aux.alt, cond_temp, default_label, promote_mode, cond_unsigned);
            }
        } else if (sn->tag == NODE_WHILE || sn->tag == NODE_DO_WHILE || sn->tag == NODE_FOR) {
            collect_switch_cases(c, arena, sn->right, cond_temp, default_label, promote_mode, cond_unsigned);
        } else if (sn->tag == NODE_LABEL) {
            collect_switch_cases(c, arena, sn->left, cond_temp, default_label, promote_mode, cond_unsigned);
        }
        ref = sn->next;
    }
}

void lower_stmt_switch(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (!node) return;
    uint16_t switch_exit = c->ir.next_label++;
    label_patcher_enter_loop(&c->label_patcher, switch_exit, 0);
    int cond_unsigned = 0;
    int cond_width = zero_cc_expr_int_info(c, arena, node->left, &cond_unsigned);
    int promote_mode = 0;
    if (!zc_target_is_32bit(c)) {
        if (cond_width == 4 && cond_unsigned) {
            promote_mode = 1;
        } else if (cond_width > 0 && cond_width <= 4) {
            promote_mode = 2;
        }
    }
    int cond_temp = lower_expr(c, arena, node->left);
    zc_switch_promote_temp(c, cond_temp, promote_mode);
    uint16_t default_label = 0;
    if (node->right != AST_NULL) {
        collect_switch_cases(c, arena, node->right, cond_temp, &default_label, promote_mode, cond_unsigned);
    }
    if (default_label) {
        ir_emit_jmp(c, default_label);
    } else {
        ir_emit_jmp(c, switch_exit);
    }
    lower_node(c, arena, node->right);
    ir_emit_label(c, switch_exit);
    label_patcher_exit_loop(&c->label_patcher);
}

void lower_stmt_break(ZeroCCCompiler *c, ZeroCCASTArena *arena __attribute__((unused))) {
    uint16_t lbl = label_patcher_get_break_label(&c->label_patcher);
    if (lbl) {
        ir_emit_jmp(c, lbl);
    }
}

void lower_stmt_continue(ZeroCCCompiler *c, ZeroCCASTArena *arena __attribute__((unused))) {
    uint16_t lbl = label_patcher_get_continue_label(&c->label_patcher);
    if (lbl) {
        ir_emit_jmp(c, lbl);
    }
}

uint16_t get_or_create_user_ir_label(ZeroCCCompiler *c, const char *name) {
    uint16_t lbl = label_patcher_find_or_create_user_label(&c->label_patcher, name);
    if (lbl == 0) {
        lbl = c->ir.next_label++;
        for (int i = 0; i < c->label_patcher.user_label_count; i++) {
            if (strcmp(c->label_patcher.user_labels[i].name, name) == 0) {
                c->label_patcher.user_labels[i].ir_label = lbl;
                break;
            }
        }
    }
    return lbl;
}

void lower_stmt_label(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (!node || !node->s.str) return;
    uint16_t lbl = get_or_create_user_ir_label(c, node->s.str);
    ir_emit_label(c, lbl);
    if (node->left != AST_NULL) {
        lower_node(c, arena, node->left);
    }
}

void lower_stmt_goto(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (!node) return;
    if (node->left != AST_NULL) {
        int target_temp = lower_expr(c, arena, node->left);
        ir_emit_jmp_ind(c, target_temp);
        return;
    }
    if (!node->s.str) return;

    ZeroCCFunction *cur = &c->syms.functions[c->lowering.current_func_idx];
    if (cur->is_nested && cur->goto_pair_count > 0) {
        const char *nm = node->s.str;
        bool own = false;
        for (int li = 0; li < cur->nl_label_count; li++) {
            if (cur->nl_labels[li] && strcmp(cur->nl_labels[li], nm) == 0) own = true;
        }
        if (!own) {
            size_t chain[64];
            int chain_n = 0;
            for (size_t ai = cur->nested_enclosing_fn_idx;
                 ai != (size_t)-1 && chain_n < 64; ) {
                chain[chain_n++] = ai;
                if (!c->syms.functions[ai].is_nested) break;
                ai = c->syms.functions[ai].nested_enclosing_fn_idx;
            }
            for (int ci = 0; ci < chain_n; ci++) {
                size_t ai = chain[ci];
                ZeroCCFunction *af = &c->syms.functions[ai];
                for (int li = 0; li < af->nl_label_count; li++) {
                    if (!af->nl_labels[li] || strcmp(af->nl_labels[li], nm) != 0) continue;
                    int pair = chain_n - 1 - ci;
                    char rn[48], sn[48];
                    snprintf(rn, sizeof(rn), "__nlgbp_%d", pair);
                    snprintf(sn, sizeof(sn), "__nlbsp_%d", pair);
                    ZeroCCSym *rb = zero_cc_find_local(c, rn);
                    ZeroCCSym *rs = zero_cc_find_local(c, sn);
                    if (rb && rs) {
                        int t1 = zc_alloc_temp(c);
                        zc_sym_load(c, rb, 0, t1);
                        int t2 = zc_alloc_temp(c);
                        zc_sym_load(c, rs, 0, t2);
                        ir_emit_nonlocal_goto(c, t1, t2, (int)ai,
                                              af->nl_label_ir[li]);
                        return;
                    }
                    break;
                }
            }
        }
    }

    uint16_t lbl = get_or_create_user_ir_label(c, node->s.str);
    ir_emit_jmp(c, lbl);
}

/* Sprint 753: load/store one floating _Complex part. Parts run in the
 * double model; a 2-byte _Float16/__bf16 part converts through its
 * bits, a 4-byte float part widens/narrows, wider parts are doubles
 * (long double keeps its 16-byte stride slot). */

/* Sprint 974: binary128 <-> double-model conversion (see internal.h).
 * Branchless bit surgery; the only wide step is the 113-bit
 * significand shift in the subnormal-double case. */
static int zc_cx_imm(ZeroCCCompiler *c, int64_t v) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, (uint32_t)t, v);
    return t;
}
static int zc_cx_bin(ZeroCCCompiler *c, int op, int a, int b) {
    int t = zc_alloc_temp(c);
    ir_emit(c, (Instr){.op = (uint16_t)op, .temp_dest = (uint32_t)t,
                       .temp_src1 = (uint32_t)a, .temp_src2 = (uint32_t)b});
    return t;
}
static int zc_cx_sh(ZeroCCCompiler *c, int op, int a, int64_t n) {
    return zc_cx_bin(c, op, a, zc_cx_imm(c, n));
}
static int zc_cx_cmp(ZeroCCCompiler *c, int a, int b, int cc) {
    int t = zc_alloc_temp(c);
    ir_emit_cmp(c, (uint32_t)a, (uint32_t)b);
    ir_emit_cond_set(c, (uint32_t)t, cc);
    return t;
}
/* cond is 0/1: cond ? a : b */
static int zc_cx_sel(ZeroCCCompiler *c, int cond, int a, int b) {
    int m = zc_cx_bin(c, OP_SUB, zc_cx_imm(c, 0), cond);
    int nm = zc_cx_bin(c, OP_XOR, m, zc_cx_imm(c, -1));
    return zc_cx_bin(c, OP_OR, zc_cx_bin(c, OP_AND, a, m),
                     zc_cx_bin(c, OP_AND, b, nm));
}

void zc_cx_double_to_quad(ZeroCCCompiler *c, int addr, int val) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)val, TEMP_NONE, -slot);
    int d = zc_alloc_temp(c);
    ir_emit_load(c, d, BE(c)->fp_reg, -slot);
    int sign = zc_cx_bin(c, OP_AND, d, zc_cx_imm(c, (int64_t)0x8000000000000000ULL));
    int exp = zc_cx_bin(c, OP_AND, zc_cx_sh(c, OP_SHR, d, 52), zc_cx_imm(c, 0x7FF));
    int frac = zc_cx_bin(c, OP_AND, d, zc_cx_imm(c, 0x000FFFFFFFFFFFFFLL));
    int is_sub = zc_cx_bin(c, OP_AND,
        zc_cx_cmp(c, exp, zc_cx_imm(c, 0), CC_EQ),
        zc_cx_cmp(c, frac, zc_cx_imm(c, 0), CC_NE));
    /* Normalize a subnormal double: leading-bit position p, mantissa
     * shifted so the implicit bit lands at bit 52. */
    int p = zc_cx_bin(c, OP_SUB, zc_cx_imm(c, 63), zc_emit_clz_nbits(c, frac, 64));
    int sh = zc_cx_bin(c, OP_SUB, zc_cx_imm(c, 52), p);
    int frac_norm = zc_cx_bin(c, OP_AND, zc_cx_bin(c, OP_SHL, frac, sh),
                              zc_cx_imm(c, 0x000FFFFFFFFFFFFFLL));
    int exp_norm = zc_cx_bin(c, OP_SUB, p, zc_cx_imm(c, 51));
    int frac_eff = zc_cx_sel(c, is_sub, frac_norm, frac);
    int exp_eff = zc_cx_sel(c, is_sub, exp_norm, exp);
    int is_inf_nan = zc_cx_cmp(c, exp, zc_cx_imm(c, 0x7FF), CC_EQ);
    int is_nan = zc_cx_bin(c, OP_AND, is_inf_nan,
                           zc_cx_cmp(c, frac, zc_cx_imm(c, 0), CC_NE));
    frac_eff = zc_cx_sel(c, is_nan,
        zc_cx_bin(c, OP_OR, frac_eff, zc_cx_imm(c, 0x0008000000000000LL)), frac_eff);
    int qexp = zc_cx_bin(c, OP_ADD, exp_eff, zc_cx_imm(c, 15360));
    qexp = zc_cx_sel(c, is_inf_nan, zc_cx_imm(c, 0x7FFF), qexp);
    int is_zero = zc_cx_bin(c, OP_AND,
        zc_cx_cmp(c, exp, zc_cx_imm(c, 0), CC_EQ),
        zc_cx_cmp(c, frac, zc_cx_imm(c, 0), CC_EQ));
    qexp = zc_cx_sel(c, is_zero, zc_cx_imm(c, 0), qexp);
    int hi = zc_cx_bin(c, OP_OR, sign,
        zc_cx_bin(c, OP_OR, zc_cx_sh(c, OP_SHL, qexp, 48),
                  zc_cx_sh(c, OP_SHR, frac_eff, 4)));
    int lo = zc_cx_sh(c, OP_SHL, frac_eff, 60);
    ir_emit_store_64(c, (uint32_t)lo, (uint32_t)addr);
    int a8 = zc_cx_bin(c, OP_ADD, addr, zc_cx_imm(c, 8));
    ir_emit_store_64(c, (uint32_t)hi, (uint32_t)a8);
}

int zc_cx_quad_to_double(ZeroCCCompiler *c, int addr) {
    int lo = zc_alloc_temp(c);
    ir_emit_deref(c, lo, addr);
    int a8 = zc_cx_bin(c, OP_ADD, addr, zc_cx_imm(c, 8));
    int hi = zc_alloc_temp(c);
    ir_emit_deref(c, hi, a8);
    int sign = zc_cx_bin(c, OP_AND, hi, zc_cx_imm(c, (int64_t)0x8000000000000000ULL));
    int qexp = zc_cx_bin(c, OP_AND, zc_cx_sh(c, OP_SHR, hi, 48), zc_cx_imm(c, 0x7FFF));
    int hfrac = zc_cx_bin(c, OP_AND, hi, zc_cx_imm(c, 0x0000FFFFFFFFFFFFLL));
    int dfrac = zc_cx_bin(c, OP_OR, zc_cx_sh(c, OP_SHL, hfrac, 4),
                          zc_cx_sh(c, OP_SHR, lo, 60));
    int dexp = zc_cx_bin(c, OP_SUB, qexp, zc_cx_imm(c, 15360));
    /* Normal double with RNE on the discarded 60 bits. A carry out of
     * the fraction increments the exponent field, reaching inf at the
     * overflow threshold. */
    int guard = zc_cx_bin(c, OP_AND, zc_cx_sh(c, OP_SHR, lo, 59), zc_cx_imm(c, 1));
    int sticky = zc_cx_cmp(c,
        zc_cx_bin(c, OP_AND, lo, zc_cx_imm(c, 0x07FFFFFFFFFFFFFFLL)),
        zc_cx_imm(c, 0), CC_NE);
    int inc = zc_cx_bin(c, OP_AND, guard,
        zc_cx_bin(c, OP_OR, sticky,
                  zc_cx_bin(c, OP_AND, dfrac, zc_cx_imm(c, 1))));
    int bits = zc_cx_bin(c, OP_ADD,
        zc_cx_bin(c, OP_OR, sign, zc_cx_sh(c, OP_SHL, dexp, 52)),
        zc_cx_bin(c, OP_ADD, dfrac, inc));
    /* Subnormal double (dexp <= 0): round the 113-bit significand
     * right by shift = 61 - dexp; past 114 the result is zero. */
    int shift = zc_cx_bin(c, OP_SUB, zc_cx_imm(c, 61), dexp);
    int m_hi = zc_cx_bin(c, OP_OR, zc_cx_imm(c, 0x0001000000000000LL), hfrac);
    int sh_lo = zc_cx_bin(c, OP_SUB, shift, zc_cx_imm(c, 64));
    int kept_hi = zc_cx_bin(c, OP_SHR, m_hi, sh_lo);
    int kept_lo = zc_cx_bin(c, OP_OR,
        zc_cx_bin(c, OP_SHL, m_hi, zc_cx_bin(c, OP_SUB, zc_cx_imm(c, 64), shift)),
        zc_cx_bin(c, OP_SHR, lo, shift));
    int ge64 = zc_cx_cmp(c, shift, zc_cx_imm(c, 64), CC_GE);
    int kept = zc_cx_sel(c, ge64, kept_hi, kept_lo);
    int g_hi = zc_cx_bin(c, OP_AND,
        zc_cx_bin(c, OP_SHR, m_hi, zc_cx_bin(c, OP_SUB, shift, zc_cx_imm(c, 65))),
        zc_cx_imm(c, 1));
    int g_lo = zc_cx_bin(c, OP_AND,
        zc_cx_bin(c, OP_SHR, lo, zc_cx_bin(c, OP_SUB, shift, zc_cx_imm(c, 1))),
        zc_cx_imm(c, 1));
    int guard2 = zc_cx_sel(c, ge64, g_hi, g_lo);
    int sticky_hi = zc_cx_bin(c, OP_OR,
        zc_cx_cmp(c, lo, zc_cx_imm(c, 0), CC_NE),
        zc_cx_cmp(c, zc_cx_bin(c, OP_AND, m_hi,
            zc_cx_bin(c, OP_SUB,
                zc_cx_bin(c, OP_SHL, zc_cx_imm(c, 1),
                          zc_cx_bin(c, OP_SUB, shift, zc_cx_imm(c, 65))),
                zc_cx_imm(c, 1))),
            zc_cx_imm(c, 0), CC_NE));
    int sticky_lo = zc_cx_cmp(c, zc_cx_bin(c, OP_AND, lo,
        zc_cx_bin(c, OP_SUB,
            zc_cx_bin(c, OP_SHL, zc_cx_imm(c, 1),
                      zc_cx_bin(c, OP_SUB, shift, zc_cx_imm(c, 1))),
            zc_cx_imm(c, 1))),
        zc_cx_imm(c, 0), CC_NE);
    int sticky2 = zc_cx_sel(c, ge64, sticky_hi, sticky_lo);
    int inc2 = zc_cx_bin(c, OP_AND, guard2,
        zc_cx_bin(c, OP_OR, sticky2,
                  zc_cx_bin(c, OP_AND, kept, zc_cx_imm(c, 1))));
    int sub_bits = zc_cx_bin(c, OP_OR, sign, zc_cx_bin(c, OP_ADD, kept, inc2));
    int is_sub = zc_cx_cmp(c, dexp, zc_cx_imm(c, 0), CC_LE);
    int is_tiny = zc_cx_cmp(c, shift, zc_cx_imm(c, 114), CC_GT);
    sub_bits = zc_cx_sel(c, is_tiny, sign, sub_bits);
    bits = zc_cx_sel(c, is_sub, sub_bits, bits);
    /* Overflow and inf/NaN. */
    int inf_bits = zc_cx_bin(c, OP_OR, sign, zc_cx_imm(c, 0x7FF0000000000000LL));
    int is_over = zc_cx_cmp(c, dexp, zc_cx_imm(c, 0x7FF), CC_GE);
    bits = zc_cx_sel(c, is_over, inf_bits, bits);
    int is_inf_nan = zc_cx_cmp(c, qexp, zc_cx_imm(c, 0x7FFF), CC_EQ);
    int frac_nz = zc_cx_bin(c, OP_OR,
        zc_cx_cmp(c, hfrac, zc_cx_imm(c, 0), CC_NE),
        zc_cx_cmp(c, lo, zc_cx_imm(c, 0), CC_NE));
    int nan_bits = zc_cx_bin(c, OP_OR, inf_bits,
        zc_cx_sel(c, frac_nz,
            zc_cx_bin(c, OP_OR, dfrac, zc_cx_imm(c, 0x0008000000000000LL)),
            zc_cx_imm(c, 0)));
    bits = zc_cx_sel(c, is_inf_nan, nan_bits, bits);
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_store(c, (uint32_t)bits, BE(c)->fp_reg, -slot);
    int r = zc_alloc_temp(c);
    ir_emit_fload(c, (uint32_t)r, TEMP_NONE, -slot);
    return r;
}

int zc_cx_load_fp_part(ZeroCCCompiler *c, int addr, size_t esz, int half_kind) {
    /* RV complex parts share scalar object bytes so their addresses alias
     * scalar storage. Arithmetic still uses the existing double model. */
    if (zc_rv_cx_quad_storage(c, esz) ||
        (esz == 16 && half_kind == 0 && c->tgt.isa == ISA_X86_64))
        return zc_emit_f128_to_double(c, addr);
    if (esz == 16 && half_kind == 3 && c->tgt.isa == ISA_X86_64 &&
        c->opts.ext80_long_double && !c->is_win64_abi) {
        int was_float = c->expr.is_float;
        int value = zc_ext80_to_scalar(c, addr, false);
        c->expr.is_float = was_float;
        return value;
    }
    int r = zc_alloc_temp(c);
    if (esz == 2 && half_kind != 0) {
        int bits = zc_alloc_temp(c);
        ir_emit_load_16(c, bits, addr);
        if (half_kind == 1) zc_emit_cvth2d(c, (uint32_t)r, (uint32_t)bits);
        else zc_emit_cvtbf2d(c, (uint32_t)r, (uint32_t)bits);
    } else if (esz == 4) {
        ir_emit_vloadss(c, (uint32_t)r, (uint32_t)addr);
    } else {
        /* Other targets keep their established double payload at stride 16.
         * Their ABI boundaries convert separately where necessary. */
        ir_emit_vloadsd(c, (uint32_t)r, (uint32_t)addr);
    }
    return r;
}

void zc_cx_store_fp_part(ZeroCCCompiler *c, int addr, int val, size_t esz,
                         int half_kind) {
    if (zc_rv_cx_quad_storage(c, esz) ||
        (esz == 16 && half_kind == 0 && c->tgt.isa == ISA_X86_64)) {
        zc_copy_quad_obj(c, zc_emit_f128_from_double(c, val), addr);
    } else if (esz == 2 && half_kind != 0) {
        int bits = zc_alloc_temp(c);
        if (half_kind == 1) zc_emit_cvtd2h(c, (uint32_t)bits, (uint32_t)val);
        else zc_emit_cvtd2bf(c, (uint32_t)bits, (uint32_t)val);
        ir_emit_store_16(c, bits, addr);
    } else if (esz == 4) {
        ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)val);
    } else {
        ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)val);
    }
}
