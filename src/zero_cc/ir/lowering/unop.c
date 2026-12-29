/* AST Lowering - Unary Operator Lowering (AST to IR) (Sprint 114: extracted from lowering/binop.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/assign/internal.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/incdec_i64.h"

int lower_expr_unop(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        if (node->aux.op == TK_INC || node->aux.op == TK_DEC) {
            ZeroCCASTNode *operand = zero_cc_ast_get(arena, node->left);
            int row_res = zc_vm_row_incdec(c, arena, node);
            if (row_res != TEMP_NONE) return row_res;
            {
                int cx_res;
                if (zc_incdec_complex_part(c, arena, node, operand, &cx_res))
                    return cx_res;
            }
            if (operand && !(operand->flags & NODE_MEMBER_IS_BITFIELD)) {
                TypeInfo *hti = ast_node_get_typeinfo(c, operand);
                if (hti && hti->is_half && hti->kind == TYPE_KIND_SHORT) {
                    /* _Float16 ++/--: load bits, widen, +-1, narrow, store. */
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int ob = zc_alloc_temp(c);
                        ir_emit_load_16(c, (uint32_t)ob, (uint32_t)target);
                        int old_v = zc_alloc_temp(c);
                        zc_emit_cvth2d(c, (uint32_t)old_v, (uint32_t)ob);
                        int one_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_i, 1);
                        int one_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        int nv = zc_alloc_temp(c);
                        if (node->aux.op == TK_INC) ir_emit_fadd(c, (uint32_t)nv, (uint32_t)old_v, (uint32_t)one_f);
                        else ir_emit_fsub(c, (uint32_t)nv, (uint32_t)old_v, (uint32_t)one_f);
                        int nb = zc_alloc_temp(c);
                        zc_emit_cvtd2h(c, (uint32_t)nb, (uint32_t)nv);
                        ir_emit_store_16(c, (uint32_t)nb, (uint32_t)target);
                        c->expr.is_float = 1;
                        if (node->flags & 1) return old_v;
                        int res = zc_alloc_temp(c);
                        zc_emit_cvth2d(c, (uint32_t)res, (uint32_t)nb);
                        return res;
                    }
                }
                if (zc_ti_is_quad(c, hti)) {
                    /* __float128 ++/-- (quad model): helper-call binop of
                     * the object with 1.0, copied back into the lvalue.
                     * Postfix returns a copy of the old value; prefix
                     * returns the lvalue object itself. */
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int old_obj = zc_emit_f128_copy(c, target);
                        int one = zc_emit_f128_const(c, 0, (uint64_t)0x3FFFULL << 48); /* 1.0Q */
                        int nv = zc_emit_f128_binop(c, node->aux.op == TK_INC ? "__addtf3" : "__subtf3", target, one);
                        zc_copy_quad_obj(c, nv, target);
                        c->expr.is_float = 0;
                        if (node->flags & 1) return old_obj;
                        return target;
                    }
                }
                if (hti && hti->is_decimal && zc_dec_active(c)) {
                    /* Decimal ++/--: helper-call binop of the loaded
                     * value with decimal 1, stored back. Postfix
                     * returns the old value; prefix the new one. */
                    int w = zc_dec_width_ti(hti);
                    int target = zero_cc_lower_lvalue_addr_sroa(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int old_v;
                        if (w == 128) {
                            old_v = zc_emit_f128_copy(c, target);
                        } else {
                            old_v = zc_alloc_temp(c);
                            if (w == 32) ir_emit_load_32(c, (uint32_t)old_v, (uint32_t)target);
                            else ir_emit_vloadsd(c, (uint32_t)old_v, (uint32_t)target);
                        }
                        int one_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, (uint32_t)one_i, 1);
                        TypeInfo iti = {0};
                        iti.kind = TYPE_KIND_INT;
                        c->expr.is_float = 0;
                        c->expr.is_128 = 0;
                        int one = zc_dec_from_value(c, one_i, &iti, w);
                        int nv = zc_emit_dec_binop(c, w, node->aux.op == TK_INC ? "add" : "sub", old_v, one);
                        if (w == 32) ir_emit_store_32(c, (uint32_t)nv, (uint32_t)target);
                        else if (w == 64) ir_emit_vstoresd(c, (uint32_t)target, (uint32_t)nv);
                        else {
                            int t128 = zc_alloc_temp(c);
                            ir_emit_load128(c, t128, nv);
                            ir_emit_store128(c, t128, target);
                        }
                        if (node->flags & 1) {
                            c->expr.is_float = (w == 64);
                            return old_v;
                        }
                        c->expr.is_float = (w == 64);
                        return nv;
                    }
                }
                if (hti && hti->kind == TYPE_KIND_INT128) {
                    /* __int128 ++/--: the shape-specific paths below add
                     * the step with a 64-bit add on the low temp only, so
                     * the carry/borrow into the high half is lost (and
                     * expr.is_128 is never set). Do a full 128-bit
                     * load / add128 / store through the lvalue address.
                     * Atomic operands keep the existing atomic path. */
                    bool atomic_op = false;
                    if (operand->tag == NODE_IDENT && operand->s.str) {
                        ZeroCCSym *asym = zero_cc_find_local(c, operand->s.str);
                        if (asym && (asym->is_atomic || asym->type.is_atomic)) atomic_op = true;
                        ZeroCCGlobalVar *agv = find_global_var(c, operand->s.str);
                        if (agv && agv->type.is_atomic) atomic_op = true;
                    }
                    int target = atomic_op ? (int)TEMP_NONE
                                           : zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int old_v = zc_alloc_temp(c);
                        ir_emit_load128(c, (uint32_t)old_v, (uint32_t)target);
                        int one_lo = zc_alloc_temp(c); ir_emit_mov_imm(c, one_lo, 1);
                        int one_hi = zc_alloc_temp(c); ir_emit_mov_imm(c, one_hi, 0);
                        int one = zc_alloc_temp(c); ir_emit_mk128(c, one, one_lo, one_hi);
                        int nv = zc_alloc_temp(c);
                        if (node->aux.op == TK_INC) ir_emit_add128(c, nv, old_v, one);
                        else ir_emit_sub128(c, nv, old_v, one);
                        ir_emit_store128(c, (uint32_t)nv, (uint32_t)target);
                        c->expr.is_float = 0;
                        c->expr.is_128 = 1;
                        return (node->flags & 1) ? old_v : nv;
                    }
                }
                int pair_v = lower_ilp32_i64_incdec(c, arena, node, operand, hti);
                if (pair_v != TEMP_NONE) return pair_v;
                if (hti && hti->is_bf16 && hti->kind == TYPE_KIND_SHORT) {
                    /* __bf16 ++/--: load bits, widen, +-1, narrow, store. */
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int ob = zc_alloc_temp(c);
                        ir_emit_load_16(c, (uint32_t)ob, (uint32_t)target);
                        int old_v = zc_alloc_temp(c);
                        zc_emit_cvtbf2d(c, (uint32_t)old_v, (uint32_t)ob);
                        int one_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_i, 1);
                        int one_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        int nv = zc_alloc_temp(c);
                        if (node->aux.op == TK_INC) ir_emit_fadd(c, (uint32_t)nv, (uint32_t)old_v, (uint32_t)one_f);
                        else ir_emit_fsub(c, (uint32_t)nv, (uint32_t)old_v, (uint32_t)one_f);
                        int nb = zc_alloc_temp(c);
                        zc_emit_cvtd2bf(c, (uint32_t)nb, (uint32_t)nv);
                        ir_emit_store_16(c, (uint32_t)nb, (uint32_t)target);
                        c->expr.is_float = 1;
                        if (node->flags & 1) return old_v;
                        int res = zc_alloc_temp(c);
                        zc_emit_cvtbf2d(c, (uint32_t)res, (uint32_t)nb);
                        return res;
                    }
                }
            }
            if (operand && operand->tag == NODE_IDENT) {
                const char *var = operand->s.str;
                ZeroCCSym *sym = zero_cc_find_local(c, var);
                if (sym) {
                    if (sym->is_const || sym->type.is_const) {
                        diag_report_error_at_token(c, "cannot modify const-qualified variable '%s'", var);
                        return TEMP_NONE;
                    }
                    if (sym->is_atomic || sym->type.is_atomic) {
                        int step = lvalue_inc_step(&sym->type);
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, -sym->stack_offset);
                        /* Sprint 1000: 64-bit atomic inc/dec on ILP32 -
                         * OP_ATOMIC_XADD width 8 has no pair result
                         * (old value truncated to 32 bits; RISC-V32
                         * has no amo.d and SIGILLed). Pair
                         * load/add/store, matching the atomic
                         * compound fallback on ILP32. */
                        if (sym->type.size == 8 && zc_target_is_32bit(c)) {
                            int old_temp = zc_alloc_temp(c);
                            ir_emit_load64(c, old_temp, addr_temp, 0);
                            int delta_temp = zc_alloc_temp(c);
                            ir_emit_mov64_imm(c, delta_temp,
                                             (node->aux.op == TK_INC) ? step : -step);
                            int new_temp = zc_alloc_temp(c);
                            ir_emit_add64(c, new_temp, old_temp, delta_temp);
                            ir_emit_store64(c, new_temp, addr_temp, 0);
                            c->expr.is_float = 0;
                            c->expr.is_64 = 1;
                            return (node->flags & 1) ? old_temp : new_temp;
                        }
                        int delta_temp = zc_alloc_temp(c);
                        int width = (sym->type.size > 0) ? (int)sym->type.size : 4;
                        ir_emit_mov_imm(c, delta_temp, (node->aux.op == TK_INC) ? step : -step);
                        int old_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xadd(c, old_temp, addr_temp, delta_temp, width);
                        c->expr.is_float = 0;
                        const TypeInfo *inc_ti = zc_atomic_narrow_width(c, width) ? ast_node_get_typeinfo(c, operand) : NULL;
                        lower_extend_narrow(c, old_temp, inc_ti);   /* 1392 */
                        if (node->flags & 1) {
                            /* Postfix x++ / x--: return old value */
                            return old_temp;
                        } else {
                            /* Prefix ++x / --x: return new value (old ± step) */
                            int new_temp = zc_alloc_temp(c);
                            int step_temp = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, step_temp, (node->aux.op == TK_INC) ? step : -step);
                            ir_emit_add(c, new_temp, old_temp, step_temp);
                            lower_extend_narrow(c, new_temp, inc_ti);
                            return new_temp;
                        }
                    }

                    if (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE) {
                        int val_temp = zc_alloc_temp(c);
                        int one_i = zc_alloc_temp(c);
                        int one_f = zc_alloc_temp(c);
                        int res_temp = zc_alloc_temp(c);
                        if (sym->type.tag == TYPE_FLOAT) {
                            int addr = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                            ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr);
                        } else {
                            int a = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                            ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)a);
                        }
                        ir_emit_mov_imm(c, one_i, 1);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        if (node->aux.op == TK_INC) {
                            ir_emit_fadd(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        } else {
                            ir_emit_fsub(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        }
                        if (sym->type.tag == TYPE_FLOAT) {
                            int addr = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                            ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)res_temp);
                        } else {
                            int a = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                            ir_emit_vstoresd(c, (uint32_t)a, (uint32_t)res_temp);
                        }
                        c->expr.is_float = 1;
                        return (node->flags & 1) ? val_temp : res_temp;
                    }

                    int step = lvalue_inc_step(&sym->type);
                    int val_temp = zc_alloc_temp(c);
                    int one_temp = zc_alloc_temp(c);
                    int res_temp = zc_alloc_temp(c);

                    /* Load current variable value from stack */
                    zc_sym_load(c, sym, 0, val_temp);  /* Sprint 72 */
                    /* Step: sizeof(*x) for pointer locals (C11 6.5.6), else 1 */
                    ir_emit_mov_imm(c, one_temp, (node->aux.op == TK_INC) ? step : -step);
                    /* res = val ± step */
                    ir_emit_add(c, res_temp, val_temp, one_temp);
                    zc_maybe_emit_ovf_trap_incdec(c, arena, node, (uint32_t)res_temp, val_temp, one_temp);
                    zero_cc_emit_int_extend(c, res_temp, &sym->type);
                    /* Store new value back to stack */
                    zc_sym_store(c, sym, 0, res_temp);  /* Sprint 72 */

                    c->expr.is_float = 0;
                    /* Postfix x++ / x-- yields the OLD value; prefix
                     * ++x / --x yields the new value ((node->flags & 1)
                     * marks postfix, matching the global/atomic paths
                     * below). Pre-fix the local path always returned the
                     * new value, miscompiling `return x++;` etc. */
                    return (node->flags & 1) ? val_temp : res_temp;
                }
                ZeroCCGlobalVar *gv = find_global_var(c, var);
                if (gv) {
                    int gaddr_temp = zc_alloc_temp(c);
                    ir_emit_global_addr(c, gaddr_temp, gv);
                    if (gv->type.tag == TYPE_FLOAT || gv->type.tag == TYPE_DOUBLE) {
                        int val_temp = zc_alloc_temp(c);
                        int one_i = zc_alloc_temp(c);
                        int one_f = zc_alloc_temp(c);
                        int res_temp = zc_alloc_temp(c);
                        if (gv->type.tag == TYPE_FLOAT) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)gaddr_temp);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)gaddr_temp);
                        ir_emit_mov_imm(c, one_i, 1);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        if (node->aux.op == TK_INC) {
                            ir_emit_fadd(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        } else {
                            ir_emit_fsub(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        }
                        if (gv->type.tag == TYPE_FLOAT) ir_emit_vstoress(c, (uint32_t)gaddr_temp, (uint32_t)res_temp);
                        else ir_emit_vstoresd(c, (uint32_t)gaddr_temp, (uint32_t)res_temp);
                        c->expr.is_float = 1;
                        return (node->flags & 1) ? val_temp : res_temp;
                    }
                    int val_temp = zc_alloc_temp(c);
                    int one_temp = zc_alloc_temp(c);
                    int res_temp = zc_alloc_temp(c);
                    size_t gv_sz = gv->size > 0 ? gv->size : 4;
                    if (gv_sz == 1) ir_emit_load_byte(c, val_temp, gaddr_temp);
                    else if (gv_sz == 2) ir_emit_load_16(c, val_temp, gaddr_temp);
                    else if (gv_sz == 4) ir_emit_load_32(c, val_temp, gaddr_temp);
                    else ir_emit_deref(c, val_temp, gaddr_temp);
                    zero_cc_emit_int_extend(c, val_temp, &gv->type);

                    ir_emit_mov_imm(c, one_temp, (node->aux.op == TK_INC) ?
                        lvalue_inc_step(&gv->type) : -lvalue_inc_step(&gv->type));
                    ir_emit_add(c, res_temp, val_temp, one_temp);
                    zc_maybe_emit_ovf_trap_incdec(c, arena, node, (uint32_t)res_temp, val_temp, one_temp);
                    zero_cc_emit_int_extend(c, res_temp, &gv->type);

                    if (gv_sz == 1) ir_emit_store_byte(c, res_temp, gaddr_temp);
                    else if (gv_sz == 2) ir_emit_store_16(c, res_temp, gaddr_temp);
                    else if (gv_sz == 4) ir_emit_store_32(c, res_temp, gaddr_temp);
                    else ir_emit_store_64(c, res_temp, gaddr_temp);

                    c->expr.is_float = 0;
                    return (node->flags & 1) ? val_temp : res_temp;
                }
                ZeroCCFunction *xfn = zero_cc_find_function(c, var);
                if (xfn && xfn->is_external) {
                    int xaddr = zc_alloc_temp(c);
                    ir_emit_mov_global(c, xaddr, xfn->name);
                    const ZeroCCType *xt = &xfn->return_type;
                    size_t xsz = (xt->size > 0) ? xt->size : 4;
                    bool xflt = (xt->tag == TYPE_FLOAT || xt->tag == TYPE_DOUBLE);
                    if (xflt) {
                        int val_temp = zc_alloc_temp(c);
                        int one_i = zc_alloc_temp(c);
                        int one_f = zc_alloc_temp(c);
                        int res_temp = zc_alloc_temp(c);
                        if (xsz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)xaddr);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)xaddr);
                        ir_emit_mov_imm(c, one_i, 1);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        if (node->aux.op == TK_INC) {
                            ir_emit_fadd(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        } else {
                            ir_emit_fsub(c, (uint32_t)res_temp, (uint32_t)val_temp, (uint32_t)one_f);
                        }
                        if (xsz == 4) ir_emit_vstoress(c, (uint32_t)xaddr, (uint32_t)res_temp);
                        else ir_emit_vstoresd(c, (uint32_t)xaddr, (uint32_t)res_temp);
                        c->expr.is_float = 1;
                        return (node->flags & 1) ? val_temp : res_temp;
                    }
                    int val_temp = zc_alloc_temp(c);
                    int one_temp = zc_alloc_temp(c);
                    int res_temp = zc_alloc_temp(c);
                    if (xsz == 1) ir_emit_load_byte(c, val_temp, xaddr);
                    else if (xsz == 2) ir_emit_load_16(c, val_temp, xaddr);
                    else if (xsz == 4) ir_emit_load_32(c, val_temp, xaddr);
                    else ir_emit_deref(c, val_temp, xaddr);
                    zero_cc_emit_int_extend(c, val_temp, xt);

                    ir_emit_mov_imm(c, one_temp, (node->aux.op == TK_INC) ?
                        lvalue_inc_step(xt) : -lvalue_inc_step(xt));
                    ir_emit_add(c, res_temp, val_temp, one_temp);
                    zc_maybe_emit_ovf_trap_incdec(c, arena, node, (uint32_t)res_temp, val_temp, one_temp);
                    zero_cc_emit_int_extend(c, res_temp, xt);

                    if (xsz == 1) ir_emit_store_byte(c, res_temp, xaddr);
                    else if (xsz == 2) ir_emit_store_16(c, res_temp, xaddr);
                    else if (xsz == 4) ir_emit_store_32(c, res_temp, xaddr);
                    else ir_emit_store_64(c, res_temp, xaddr);

                    c->expr.is_float = 0;
                    return (node->flags & 1) ? val_temp : res_temp;
                }
            }
            /* Non-ident lvalue (C11 6.5.2.4): a[i]++, (*p)++, s.f++,
             * p->f++.  Pre-fix these lowered to nothing (silent no-op).
             * Compute the lvalue address the same way the NODE_ASSIGN
             * branches do, then load, modify by the pointer-scaled
             * step, store; postfix returns the OLD value. */
            if (operand) {
                TypeInfo *lval_ti = ast_node_get_typeinfo(c, operand);
                size_t lval_size = lval_ti ? type_size(lval_ti) : 4;
                bool lval_float = lval_ti && type_is_floating(lval_ti);
                if (lval_size == 0) lval_size = 4;
                int addr = TEMP_NONE;

                if (operand->tag == NODE_INDEX) {
                    int array_temp = lower_expr(c, arena, operand->left);
                    int index_temp = lower_expr(c, arena, operand->right);
                    int scaled_index;
                    if (lval_size == 1) {
                        scaled_index = index_temp;
                    } else if (lval_size == 2 || lval_size == 4 || lval_size == 8) {
                        int shift = (lval_size == 2) ? 1 : ((lval_size == 4) ? 2 : 3);
                        int sh_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sh_temp, shift);
                        scaled_index = zc_alloc_temp(c);
                        ir_emit_shl(c, scaled_index, index_temp, sh_temp);
                    } else {
                        int sz_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sz_temp, (int32_t)lval_size);
                        scaled_index = zc_alloc_temp(c);
                        ir_emit_mul(c, scaled_index, index_temp, sz_temp);
                    }
                    addr = zc_alloc_temp(c);
                    ir_emit_add(c, addr, array_temp, scaled_index);
                } else if (operand->tag == NODE_UNOP &&
                           (operand->aux.op == '*' || operand->aux.op == TK_STAR)) {
                    addr = lower_expr(c, arena, operand->left); /* the pointer value */
                } else if (operand->tag == NODE_MEMBER) {
                    /* Single level: base address + member offset.
                     * Multi-segment chains (o.p->v) use the generic walker. */
                    ZeroCCASTNode *m = operand;
                    int depth = 0;
                    while (m && m->tag == NODE_MEMBER && depth < 128) {
                        depth++;
                        m = zero_cc_ast_get(arena, m->left);
                    }
                    if (depth >= 2) {
                        addr = lower_member_chain_addr(c, arena, operand);
                    } else {
                        ZeroCCASTNode *base_node = zero_cc_ast_get(arena, operand->left);
                        int32_t member_offset = operand->aux.alt;
                        bool is_arrow = (operand->flags & NODE_MEMBER_IS_ARROW) != 0;
                        int base_addr = TEMP_NONE;
                        if (base_node && base_node->tag == NODE_IDENT) {
                            ZeroCCSym *bsym = zero_cc_find_local(c, base_node->s.str);
                            ZeroCCGlobalVar *bgv = bsym ? NULL : find_global_var(c, base_node->s.str);
                            if (bsym) {
                                if (bsym->is_sroa && !is_arrow) {
                                    int m_idx = -1;
                                    if (operand->member_name) {
                                        for (size_t m = 0; m < bsym->type.member_count; m++) {
                                            if (strcmp(operand->member_name, bsym->type.members[m].name) == 0) {
                                                m_idx = (int)m;
                                                break;
                                            }
                                        }
                                    }
                                    if (m_idx < 0) {
                                        for (size_t m = 0; m < bsym->type.member_count; m++) {
                                            if (bsym->type.members[m].offset == (size_t)member_offset) {
                                                m_idx = (int)m;
                                                break;
                                            }
                                        }
                                    }
                                    if (m_idx >= 0 && m_idx < 16) {
                                        int32_t slot_off = -bsym->sroa_offsets[m_idx];
                                        TypeInfo *m_ti = ast_node_get_typeinfo(c, operand);
                                        bool m_flt = (m_ti && type_is_floating(m_ti)) || (bsym->type.members[m_idx].tag == TYPE_FLOAT || bsym->type.members[m_idx].tag == TYPE_DOUBLE);
                                        int val_t = zc_alloc_temp(c);
                                        int res_t = zc_alloc_temp(c);
                                        if (m_flt) {
                                            ir_emit_fload(c, (uint32_t)val_t, TEMP_NONE, slot_off);
                                            int one_i = zc_alloc_temp(c); ir_emit_mov_imm(c, one_i, 1);
                                            int one_f = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                                            if (node->aux.op == TK_INC) ir_emit_fadd(c, (uint32_t)res_t, (uint32_t)val_t, (uint32_t)one_f);
                                            else ir_emit_fsub(c, (uint32_t)res_t, (uint32_t)val_t, (uint32_t)one_f);
                                            ir_emit_fstore(c, (uint32_t)res_t, TEMP_NONE, slot_off);
                                            c->expr.is_float = 1;
                                        } else {
                                            ir_emit_load(c, val_t, BE(c)->fp_reg, slot_off);
                                            int one_t = zc_alloc_temp(c);
                                            ir_emit_mov_imm(c, one_t, (node->aux.op == TK_INC) ? 1 : -1);
                                            ir_emit_add(c, res_t, val_t, one_t);
                                            ir_emit_store(c, res_t, BE(c)->fp_reg, slot_off);
                                            c->expr.is_float = 0;
                                        }
                                        return (node->flags & 1) ? val_t : res_t;
                                    }
                                }
                                base_addr = zc_alloc_temp(c);
                                if (is_arrow) {
                                    /* p->m: load the pointer value */
                                    ir_emit_load(c, base_addr, BE(c)->fp_reg, -bsym->stack_offset);
                                } else {
                                    /* s.m: address of the struct object */
                                    ir_emit_lea(c, base_addr, TEMP_NONE, -(int32_t)bsym->stack_offset);
                                }
                            } else if (bgv) {
                                base_addr = zc_alloc_temp(c);
                                ir_emit_global_addr(c, base_addr, bgv);
                                if (is_arrow) {
                                    /* global pointer var: deref to get value */
                                    base_addr = zc_alloc_temp(c);
                                    ir_emit_deref(c, base_addr, base_addr);
                                }
                            } else {
                                ZeroCCFunction *bfn = zero_cc_find_function(c, base_node->s.str);
                                if (bfn && bfn->is_external) {
                                    base_addr = zc_alloc_temp(c);
                                    ir_emit_mov_global(c, base_addr, bfn->name);
                                    if (is_arrow) {
                                        base_addr = zc_alloc_temp(c);
                                        ir_emit_deref(c, base_addr, base_addr);
                                    }
                                }
                            }
                        } else if (base_node && base_node->tag == NODE_INDEX) {
                            /* arr[i].m: element address + member offset
                             * (c-torture execute/pr55750: `arr[i].n++`). */
                            int array_temp = lower_expr(c, arena, base_node->left);
                            int index_temp = lower_expr(c, arena, base_node->right);
                            TypeInfo *elti = ast_node_get_typeinfo(c, base_node);
                            size_t esz = elti ? type_size(elti) : 0;
                            if (esz == 0) esz = 4;
                            int scaled_index;
                            if (esz == 1) {
                                scaled_index = index_temp;
                            } else if (esz == 2 || esz == 4 || esz == 8) {
                                int shift = (esz == 2) ? 1 : ((esz == 4) ? 2 : 3);
                                int sh_temp = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, sh_temp, shift);
                                scaled_index = zc_alloc_temp(c);
                                ir_emit_shl(c, scaled_index, index_temp, sh_temp);
                            } else {
                                int sz_temp = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, sz_temp, (int32_t)esz);
                                scaled_index = zc_alloc_temp(c);
                                ir_emit_mul(c, scaled_index, index_temp, sz_temp);
                            }
                            base_addr = zc_alloc_temp(c);
                            ir_emit_add(c, base_addr, array_temp, scaled_index);
                        }
                        if (base_addr == TEMP_NONE && is_arrow) {
                            base_addr = lower_expr(c, arena, operand->left);
                        }
                        if (base_addr != TEMP_NONE) {
                            addr = base_addr;
                            if (member_offset != 0) {
                                int off_temp = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, off_temp, member_offset);
                                addr = zc_alloc_temp(c);
                                ir_emit_add(c, addr, base_addr, off_temp);
                            }
                        }
                    }
                }
                if (addr == TEMP_NONE) return TEMP_NONE;

                /* Bit-field member (`++c.u33`, `--c.u40`): the lvalue
                 * address is the storage UNIT, not the field's bit
                 * position - do the field RMW with read-modify-write,
                 * and convert the result to the bit-field type (C11
                 * 6.5.6 / 6.5.7.3p2; c-torture bitfld-3). */
                if (operand->tag == NODE_MEMBER &&
                    (operand->flags & NODE_MEMBER_IS_BITFIELD)) {
                    uint8_t bf_off = (uint8_t)(operand->aux.step & 0xFF);
                    uint8_t bf_w = (uint8_t)((operand->aux.step >> 8) & 0xFF);
                    bool bf_signed = ((operand->aux.step >> 16) & 1) != 0;
                    bool bf_sso_be = ((operand->aux.step >> 17) & 1) != 0;
                    TypeInfo *bti = ast_node_get_typeinfo(c, operand);
                    size_t bm_size = bti ? type_size(bti) : 4;
                    bool bf64 = (bm_size > 4 || (bf_off + bf_w > 32));
                    /* Sprint 1002: bw>64 ILP32 word-domain RMW too. */
                    if (bf64 && !bf_sso_be && zc_target_is_32bit(c)) {
                        return zc_bf_incdec_wide32(c, operand, addr,
                                                   node->aux.op == TK_INC,
                                                   (node->flags & 1) != 0);
                    }

                    if ((int)bf_off + (int)bf_w > 64) {
                        /* Sprint 113: 16-byte allocation unit (GPR128 RMW). */
                        int unit = zc_alloc_temp(c);
                        ir_emit_load128(c, unit, addr);
                        if (bf_sso_be) unit = zc_emit_unit_bswap128(c, unit);
                        int cur = unit;
                        if (bf_off > 0) {
                            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, cur);
                            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, cur);
                            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                            zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, bf_off, TK_SHR, false);
                            cur = zc_alloc_temp(c); ir_emit_mk128(c, cur, dlo, dhi);
                        }
                        uint64_t vm_hi = (bf_w >= 128) ? ~0ULL : ((1ULL << (bf_w - 64)) - 1);
                        int vm_lo_t = zc_alloc_temp(c); ir_emit_mov_imm(c, vm_lo_t, (int64_t)~0ULL);
                        int vm_hi_t = zc_alloc_temp(c); ir_emit_mov_imm(c, vm_hi_t, (int64_t)vm_hi);
                        int vm = zc_alloc_temp(c); ir_emit_mk128(c, vm, vm_lo_t, vm_hi_t);
                        int curm = zc_alloc_temp(c); ir_emit_and128(c, curm, cur, vm);
                        int old_val = curm;
                        if (bf_signed && bf_w < 128) {
                            int64_t sb = (int64_t)(1ULL << (bf_w - 65));
                            int zlo = zc_alloc_temp(c); ir_emit_mov_imm(c, zlo, 0);
                            int shi = zc_alloc_temp(c); ir_emit_mov_imm(c, shi, sb);
                            int sbt = zc_alloc_temp(c); ir_emit_mk128(c, sbt, zlo, shi);
                            int xt = zc_alloc_temp(c); ir_emit_xor128(c, xt, old_val, sbt);
                            old_val = zc_alloc_temp(c); ir_emit_sub128(c, old_val, xt, sbt);
                        }
                        int one_t = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_t, (node->aux.op == TK_INC) ? 1 : -1);
                        int one128 = zc_alloc_temp(c);
                        if (bf_signed) ir_emit_sext64_128(c, one128, one_t);
                        else ir_emit_zext64_128(c, one128, one_t);
                        int newv = zc_alloc_temp(c);
                        ir_emit_add128(c, newv, old_val, one128);
                        if (((operand->aux.step >> 22) & 1) != 0) {
                            /* _Bool field: ++/-- converts to _Bool. */
                            int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, newv);
                            int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, newv);
                            int v = zc_alloc_temp(c); ir_emit_or(c, v, lo, hi);
                            lower_bool_normalize(c, v);
                            newv = zc_alloc_temp(c);
                            ir_emit_zext64_128(c, newv, v);
                        }
                        int bits = zc_alloc_temp(c); ir_emit_and128(c, bits, newv, vm);
                        uint64_t f_lo, f_hi;
                        if (bf_off == 0) { f_lo = ~0ULL; f_hi = vm_hi; }
                        else if (bf_off < 64) {
                            f_lo = ~0ULL << bf_off;
                            f_hi = (vm_hi << bf_off) | (~0ULL >> (64 - bf_off));
                        } else { f_lo = 0; f_hi = ~0ULL << (bf_off - 64); }
                        int fmask = zc_alloc_temp(c);
                        {
                            int fml = zc_alloc_temp(c); ir_emit_mov_imm(c, fml, (int64_t)f_lo);
                            int fmh = zc_alloc_temp(c); ir_emit_mov_imm(c, fmh, (int64_t)f_hi);
                            ir_emit_mk128(c, fmask, fml, fmh);
                        }
                        int cmask = zc_alloc_temp(c);
                        {
                            int cml = zc_alloc_temp(c); ir_emit_mov_imm(c, cml, (int64_t)~f_lo);
                            int cmh = zc_alloc_temp(c); ir_emit_mov_imm(c, cmh, (int64_t)~f_hi);
                            ir_emit_mk128(c, cmask, cml, cmh);
                        }
                        int cleared = zc_alloc_temp(c);
                        ir_emit_and128(c, cleared, unit, cmask);
                        if (bf_off > 0) {
                            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, bits);
                            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, bits);
                            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                            zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, bf_off, TK_SHL, false);
                            bits = zc_alloc_temp(c); ir_emit_mk128(c, bits, dlo, dhi);
                        }
                        int comb = zc_alloc_temp(c);
                        ir_emit_or128(c, comb, cleared, bits);
                        if (bf_sso_be) comb = zc_emit_unit_bswap128(c, comb);
                        ir_emit_store128(c, comb, addr);
                        int new_val = zc_alloc_temp(c); ir_emit_and128(c, new_val, newv, vm);
                        if (bf_signed && bf_w < 128) {
                            int64_t sb = (int64_t)(1ULL << (bf_w - 65));
                            int zlo = zc_alloc_temp(c); ir_emit_mov_imm(c, zlo, 0);
                            int shi = zc_alloc_temp(c); ir_emit_mov_imm(c, shi, sb);
                            int sbt = zc_alloc_temp(c); ir_emit_mk128(c, sbt, zlo, shi);
                            int xt = zc_alloc_temp(c); ir_emit_xor128(c, xt, new_val, sbt);
                            new_val = zc_alloc_temp(c); ir_emit_sub128(c, new_val, xt, sbt);
                        }
                        c->expr.is_float = 0;
                        c->expr.is_128 = 1;
                        return (node->flags & 1) ? old_val : new_val;
                    }

                    uint64_t wmask = (bf_w >= 64) ? ~0ULL : ((1ULL << bf_w) - 1);
                    int word_t = zc_alloc_temp(c);
                    if (bf64) ir_emit_deref(c, word_t, addr);
                    else ir_emit_load_32(c, word_t, addr);
                    int fld = word_t;
                    if (bf_off > 0) {
                        int sh = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sh, (int32_t)bf_off);
                        int s2 = zc_alloc_temp(c);
                        ir_emit_shr(c, s2, fld, sh);
                        fld = s2;
                    }
                    int m1 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, m1, (int64_t)wmask);
                    int fm = zc_alloc_temp(c);
                    ir_emit_and(c, fm, fld, m1);
                    int old_val = fm;
                    if (bf_signed && bf_w > 0 && bf_w < 64) {
                        int64_t sb = (int64_t)(1ULL << (bf_w - 1));
                        int st = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, st, sb);
                        int x1 = zc_alloc_temp(c);
                        ir_emit_xor(c, x1, old_val, st);
                        int e1 = zc_alloc_temp(c);
                        ir_emit_sub(c, e1, x1, st);
                        old_val = e1;
                    }
                    int one_t = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, one_t, (node->aux.op == TK_INC) ? 1 : -1);
                    int new_val = zc_alloc_temp(c);
                    ir_emit_add(c, new_val, old_val, one_t);
                    if (((operand->aux.step >> 22) & 1) != 0)
                        lower_bool_normalize(c, new_val);
                    int m2 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, m2, (int64_t)wmask);
                    int red = zc_alloc_temp(c);
                    ir_emit_and(c, red, new_val, m2);
                    if (bf_signed && bf_w > 0 && bf_w < 64) {
                        int64_t sb2 = (int64_t)(1ULL << (bf_w - 1));
                        int st2 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, st2, sb2);
                        int x2 = zc_alloc_temp(c);
                        ir_emit_xor(c, x2, red, st2);
                        int e2 = zc_alloc_temp(c);
                        ir_emit_sub(c, e2, x2, st2);
                        red = e2;
                    }
                    uint64_t fmask = (bf_w >= 64) ? ~0ULL : (wmask << bf_off);
                    int cm = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, cm, (int64_t)(~fmask));
                    int cleared = zc_alloc_temp(c);
                    ir_emit_and(c, cleared, word_t, cm);
                    int mv = red;
                    if (bf_off > 0) {
                        int sh2 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sh2, (int32_t)bf_off);
                        int s3 = zc_alloc_temp(c);
                        ir_emit_shl(c, s3, mv, sh2);
                        mv = s3;
                    }
                    int comb = zc_alloc_temp(c);
                    ir_emit_or(c, comb, cleared, mv);
                    if (bf64) ir_emit_store_64(c, comb, addr);
                    else ir_emit_store_32(c, comb, addr);
                    c->expr.is_float = 0;
                    return (node->flags & 1) ? old_val : red;
                }

                int step = 1;
                if (lval_ti && type_is_pointer(lval_ti)) {
                    step = (int)type_size(lval_ti->details.pointer.base);
                    if (step <= 0) step = 8;
                }
                int old_t = zc_alloc_temp(c);
                int new_t = zc_alloc_temp(c);
                if (lval_float) {
                    if (lval_size == 4) ir_emit_vloadss(c, (uint32_t)old_t, (uint32_t)addr);
                    else ir_emit_vloadsd(c, (uint32_t)old_t, (uint32_t)addr);
                    int one_i = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, one_i, 1);
                    int one_f = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                    if (node->aux.op == TK_INC) {
                        ir_emit_fadd(c, (uint32_t)new_t, (uint32_t)old_t, (uint32_t)one_f);
                    } else {
                        ir_emit_fsub(c, (uint32_t)new_t, (uint32_t)old_t, (uint32_t)one_f);
                    }
                    if (lval_size == 4) ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)new_t);
                    else ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)new_t);
                    c->expr.is_float = 1;
                    return (node->flags & 1) ? old_t : new_t;
                }
                if (lval_size == 1) ir_emit_load_byte(c, old_t, addr);
                else if (lval_size == 2) ir_emit_load_16(c, old_t, addr);
                else if (lval_size == 4) ir_emit_load_32(c, old_t, addr);
                else ir_emit_deref(c, old_t, addr);
                lower_extend_narrow(c, old_t, lval_ti);
                int step_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, step_t, (node->aux.op == TK_INC) ? step : -step);
                ir_emit_add(c, new_t, old_t, step_t);
                zc_maybe_emit_ovf_trap_incdec(c, arena, node, (uint32_t)new_t, old_t, step_t);
                if (lval_size == 1) ir_emit_store_byte(c, new_t, addr);
                else if (lval_size == 2) ir_emit_store_16(c, new_t, addr);
                else if (lval_size == 4) ir_emit_store_32(c, new_t, addr);
                else ir_emit_store_64(c, new_t, addr);
                c->expr.is_float = 0;
                return (node->flags & 1) ? old_t : new_t;
            }
            return TEMP_NONE;
        }

        if (node->aux.op == '&' || node->aux.op == TK_AMP) {
            int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            if (addr != TEMP_NONE) {
                c->expr.is_float = 0;
                return addr;
            }
        }

        /* GNU vector: per-lane unary +/-/~. The operand lowers to the
         * address of the vector object; the result is a fresh stack
         * temp returned as its address (like the vector binops). */
        {
            TypeInfo *un_ti = ast_node_get_typeinfo(c, node);
            if (un_ti && type_is_vector(un_ti) &&
                (node->aux.op == TK_MINUS || node->aux.op == TK_TILDE ||
                 node->aux.op == TK_PLUS || node->aux.op == '+')) {
                const TypeInfo *el_ti = un_ti->details.array.base;
                size_t esz = el_ti ? type_size(el_ti) : 0;
                size_t lanes = (esz > 0 && type_size(un_ti) > 0) ? type_size(un_ti) / esz : 0;
                /* Sprint 113: 16-byte (128-bit) integer lanes (v2ti). */
                if (esz < 1 || esz > 16 || lanes < 1 || lanes > 32) {
                    diag_report_error_at_token(c, "unsupported vector operand size");
                    int zt = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zt, 0);
                    c->expr.is_float = 0;
                    return zt;
                }
                bool elem_float = type_is_floating(el_ti);
                bool elem_unsigned = type_is_unsigned(el_ti);
                size_t vsize = lanes * esz;
                if (vsize > 16) c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                c->loc.stack_frame = (c->loc.stack_frame + (int32_t)vsize + 7) & ~7;
                int32_t res_off = c->loc.stack_frame;
                int op_addr = lower_expr(c, arena, node->left);
                for (size_t i = 0; i < lanes; i++) {
                    int a = op_addr;
                    if (i > 0) {
                        int o = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, o, (int32_t)(i * esz));
                        a = zc_alloc_temp(c);
                        ir_emit_add(c, a, op_addr, o);
                    }
                    int lv = zc_alloc_temp(c);
                    if (elem_float) {
                        if (esz == 4) ir_emit_vloadss(c, (uint32_t)lv, (uint32_t)a);
                        else ir_emit_vloadsd(c, (uint32_t)lv, (uint32_t)a);
                    } else if (esz == 1) {
                        ir_emit_load_byte(c, lv, a);
                        if (elem_unsigned) ir_emit_zext(c, lv, 1); else ir_emit_sext(c, lv, 1);
                    } else if (esz == 2) {
                        ir_emit_load_16(c, lv, a);
                        if (elem_unsigned) ir_emit_zext(c, lv, 2); else ir_emit_sext(c, lv, 2);
                    } else if (esz == 4) {
                        ir_emit_load_32(c, lv, a);
                        if (elem_unsigned) ir_emit_zext(c, lv, 4); else ir_emit_sext(c, lv, 4);
                    } else if (esz == 16) {
                        ir_emit_load128(c, lv, a);
                    } else {
                        ir_emit_deref(c, lv, a);
                    }
                    int ov = zc_alloc_temp(c);
                    if (elem_float) {
                        /* Double FP model: VLOADSS/VLOADSD lanes are already
                         * double and VSTORESS narrows on store, so no extra
                         * cvtss2sd / cvtsd2ss here (they zeroed every lane). */
                        int ls = lv;
                        if (node->aux.op == TK_MINUS || node->aux.op == '-') {
                            int zero_i = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, zero_i, 0);
                            int zero_f = zc_alloc_temp(c);
                            ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                            ir_emit_fsub(c, (uint32_t)ov, (uint32_t)zero_f, (uint32_t)ls);
                        } else {
                            /* Unary + (and ~, undefined for floats): identity */
                            ir_emit_fmov(c, (uint32_t)ov, (uint32_t)ls);
                        }
                    } else if (esz == 16) {
                        /* 128-bit lane: NOT128; negation is NOT + add 1. */
                        if (node->aux.op == TK_TILDE || node->aux.op == '~') {
                            ir_emit_not128(c, ov, lv);
                        } else if (node->aux.op == TK_MINUS || node->aux.op == '-') {
                            int one_lo = zc_alloc_temp(c); ir_emit_mov_imm(c, one_lo, 1);
                            int one_hi = zc_alloc_temp(c); ir_emit_mov_imm(c, one_hi, 0);
                            int one = zc_alloc_temp(c); ir_emit_mk128(c, one, one_lo, one_hi);
                            ir_emit_not128(c, ov, lv);
                            ir_emit_add128(c, ov, ov, one);
                        } else {
                            ir_emit_mov128(c, ov, lv);
                        }
                    } else if (node->aux.op == TK_TILDE || node->aux.op == '~') {
                        ir_emit_not(c, ov, lv);
                    } else if (node->aux.op == TK_MINUS || node->aux.op == '-') {
                        ir_emit_neg(c, ov, lv);
                    } else {
                        ir_emit_mov_reg(c, ov, lv);
                    }
                    int32_t lane_off = -(res_off - (int32_t)(i * esz));
                    int lane_addr = zc_alloc_temp(c);
                    ir_emit_lea(c, lane_addr, BE(c)->fp_reg, lane_off);
                    if (elem_float) {
                        if (esz == 4) {
                            ir_emit_vstoress(c, (uint32_t)lane_addr, (uint32_t)ov);
                        } else {
                            ir_emit_vstoresd(c, (uint32_t)lane_addr, (uint32_t)ov);
                        }
                    } else if (esz == 16) {
                        ir_emit_store128(c, ov, lane_addr);
                    } else if (esz == 1) {
                        ir_emit_store_byte(c, ov, lane_addr);
                    } else if (esz == 2) {
                        ir_emit_store_16(c, ov, lane_addr);
                    } else if (esz == 4) {
                        ir_emit_store_32(c, ov, lane_addr);
                    } else {
                        ir_emit_store_64(c, ov, lane_addr);
                    }
                }
                int res_addr = zc_alloc_temp(c);
                ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
                c->expr.is_float = 0;
                return res_addr;
            }
        }

        int operand_temp = lower_expr(c, arena, node->left);
        int result_temp = zc_alloc_temp(c);

        /* __float128 unary ops (quad model): the operand lowered to an
         * address-form object. Negation flips the sign bit in a copy;
         * unary plus copies; logical NOT is the exact nonzero test. */
        if (zc_f128_active(c) &&
            (node->aux.op == TK_MINUS || node->aux.op == TK_PLUS || node->aux.op == TK_BANG)) {
            TypeInfo *qo_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
            if (zc_ti_is_quad(c, qo_ti)) {
                if (node->aux.op == TK_BANG) {
                    int b = zc_emit_f128_to_bool(c, operand_temp);
                    int one = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, one, 1);
                    ir_emit_xor(c, (uint32_t)result_temp, (uint32_t)b, (uint32_t)one);
                    c->expr.is_float = 0;
                    return result_temp;
                }
                int obj = zc_emit_f128_copy(c, operand_temp);
                if (node->aux.op == TK_MINUS) {
                    int hi = zc_f128_high_word(c, obj);
                    int sm = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sm, zc_rv32_scalar_quad(c) ? INT32_MIN : INT64_MIN);
                    int nf = zc_alloc_temp(c);
                    ir_emit_xor(c, nf, hi, sm);
                    zc_f128_store_high_word(c, obj, nf);
                }
                c->expr.is_float = 0;
                return obj;
            }
        }

        /* C23 decimal unary ops: negation flips the BID sign bit in a
         * copy of the value; unary plus is the identity; logical NOT
         * is the exact nonzero test. */
        if (zc_dec_active(c) &&
            (node->aux.op == TK_MINUS || node->aux.op == TK_PLUS || node->aux.op == TK_BANG)) {
            TypeInfo *do_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
            int dw = zc_dec_width_ti(do_ti);
            if (dw) {
                if (node->aux.op == TK_BANG) {
                    int b = zc_emit_dec_to_bool(c, operand_temp, dw);
                    int one = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, (uint32_t)one, 1);
                    ir_emit_xor(c, (uint32_t)result_temp, (uint32_t)b, (uint32_t)one);
                    c->expr.is_float = 0;
                    return result_temp;
                }
                if (node->aux.op == TK_PLUS) {
                    c->expr.is_float = (dw == 64);
                    return operand_temp;
                }
                if (dw == 128) {
                    int obj = zc_emit_f128_copy(c, operand_temp);
                    int o8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, (uint32_t)o8, 8);
                    int a8 = zc_alloc_temp(c);
                    ir_emit_add(c, (uint32_t)a8, (uint32_t)obj, (uint32_t)o8);
                    int hi = zc_alloc_temp(c);
                    ir_emit_deref(c, (uint32_t)hi, (uint32_t)a8);
                    int sm = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, (uint32_t)sm, (int64_t)0x8000000000000000ULL);
                    int nf = zc_alloc_temp(c);
                    ir_emit_xor(c, (uint32_t)nf, (uint32_t)hi, (uint32_t)sm);
                    ir_emit_store_64(c, (uint32_t)nf, (uint32_t)a8);
                    c->expr.is_float = 0;
                    return obj;
                }
                if (dw == 32) {
                    int sm = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, (uint32_t)sm, (int64_t)0x80000000);
                    ir_emit_xor(c, (uint32_t)result_temp, (uint32_t)operand_temp, (uint32_t)sm);
                    c->expr.is_float = 0;
                    return result_temp;
                }
                /* _Decimal64: round-trip the FP temp through a slot,
                 * flip bit 63, reload. The slot stays past the
                 * callee-save reserve (see zc_dec_frame_slot). */
                if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
                    c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t nslot = c->loc.stack_frame;
                ir_emit_fstore(c, (uint32_t)operand_temp, TEMP_NONE, -nslot);
                int bits = zc_alloc_temp(c);
                ir_emit_load(c, (uint32_t)bits, BE(c)->fp_reg, -nslot);
                int sm = zc_alloc_temp(c);
                ir_emit_mov_imm(c, (uint32_t)sm, (int64_t)0x8000000000000000ULL);
                int nf = zc_alloc_temp(c);
                ir_emit_xor(c, (uint32_t)nf, (uint32_t)bits, (uint32_t)sm);
                ir_emit_store(c, (uint32_t)nf, BE(c)->fp_reg, -nslot);
                ir_emit_fload(c, (uint32_t)result_temp, TEMP_NONE, -nslot);
                c->expr.is_float = 1;
                return result_temp;
            }
        }

        switch (node->aux.op) {
            case TK_STAR: { /* Dereference */
                /* Dereferencing a pointer to function yields a function
                 * lvalue (C99 6.5.3.2): its value is the pointer itself,
                 * and [fp] holds the function's machine code, not data.
                 * So `*fp` (and e.g. `(*fp)(args)`) evaluates to the
                 * pointer value with no load. */
                TypeInfo *op_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
                TypeInfo *ti = ast_node_get_typeinfo(c, node);

                if (ti && type_is_vector(ti)) {
                    /* Dereference of a pointer-to-vector: the vector value
                     * is in address form - the pointer itself is the value
                     * (consumers read lanes through it). */
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                if (zc_ti_is_quad(c, ti)) {
                    /* Dereference of a pointer-to-quad (quad model): the
                     * value is address-form - the pointer itself. */
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                if (ti && ti->is_decimal && ti->dec_width == 128 && zc_dec_active(c)) {
                    /* Dereference of a pointer-to-_Decimal128: the
                     * value is address-form - the pointer itself. */
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                if (type_is_array(ti) ||
                    (type_is_pointer(op_ti) && op_ti->details.pointer.base &&
                     (type_is_array(op_ti->details.pointer.base) ||
                      type_is_function(op_ti->details.pointer.base)))) {
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                size_t p_size = 0;
                if (ti) p_size = type_size(ti);
                else {
                    ZeroCCASTNode *inner = zero_cc_ast_get(arena, node->left);
                    if (inner && inner->tag == NODE_IDENT) {
                        ZeroCCSym *ptr_sym = zero_cc_find_local(c, inner->s.str);
                        if (ptr_sym && ptr_sym->type.base && ptr_sym->type.base->size > 0) {
                            p_size = ptr_sym->type.base->size;
                        }
                        ZeroCCGlobalVar *gv = find_global_var(c, inner->s.str);
                        if (gv && gv->type.base && gv->type.base->size > 0) {
                            p_size = gv->type.base->size;
                        }
                    }
                }
                bool is_struct = type_is_struct_or_union(ti);
                if (!is_struct) {
                    ZeroCCASTNode *inner = zero_cc_ast_get(arena, node->left);
                    if (inner && inner->tag == NODE_IDENT) {
                        ZeroCCSym *ptr_sym = zero_cc_find_local(c, inner->s.str);
                        if (ptr_sym && ptr_sym->type.base && zero_cc_type_is_struct_or_union(ptr_sym->type.base)) {
                            is_struct = true;
                        }
                        ZeroCCGlobalVar *gv = find_global_var(c, inner->s.str);
                        if (gv && gv->type.base && zero_cc_type_is_struct_or_union(gv->type.base)) {
                            is_struct = true;
                        }
                    }
                }
                /* A dereference of a pointer to a struct yields the struct
                 * lvalue, which lives in memory at *ptr.  For a single 8-byte
                 * chunk the value can be loaded into one temp below, but a
                 * multi-chunk struct (p_size > 8) CANNOT be represented in one
                 * 8-byte temp - and the "upper chunk in the ABI secondary
                 * value register (VREG_2 / rdx)" convention only holds for
                 * by-value CALL results, never for a dereference.  Yielding the
                 * address (like the >16 case) lets consumers (struct copy,
                 * by-value argument chunk streaming, member access) load every
                 * 8-byte chunk from ptr + i*8.  A 9-16B `dst = *src` / `f(*p)`
                 * that loaded only chunk 0 and took chunk 1 from a stale VREG_2
                 * stored the destination offset as the pointer member (sqlite
                 * shell PerStreamTags). */
                if (is_struct && p_size > (zc_target_is_32bit(c) ? 4 : 8)) {
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                /* Zero-size struct (C11 6.7.2.1p17: `struct g {}`) -
                 * the dereference has no bytes to load; yielding the
                 * pointer itself keeps the lvalue usable and, crucially,
                 * must NOT emit an 8-byte read past the empty object
                 * (c-torture execute/zero-struct-1: the phantom load
                 * read 8 bytes of a zero-size object and the matching
                 * store scribbled on whatever follows it). */
                if (is_struct && p_size == 0) {
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                bool is_fp = (ti && type_is_floating(ti));
                if (!is_fp) {
                    ZeroCCASTNode *inner = zero_cc_ast_get(arena, node->left);
                    if (inner && inner->tag == NODE_IDENT) {
                        ZeroCCSym *ptr_sym = zero_cc_find_local(c, inner->s.str);
                        if (ptr_sym && ptr_sym->type.base &&
                            (ptr_sym->type.base->tag == TYPE_FLOAT || ptr_sym->type.base->tag == TYPE_DOUBLE)) {
                            is_fp = true;
                            if (p_size == 0) p_size = (ptr_sym->type.base->tag == TYPE_FLOAT) ? 4 : 8;
                        }
                        ZeroCCGlobalVar *gv = find_global_var(c, inner->s.str);
                        if (gv && gv->type.base &&
                            (gv->type.base->tag == TYPE_FLOAT || gv->type.base->tag == TYPE_DOUBLE)) {
                            is_fp = true;
                            if (p_size == 0) p_size = (gv->type.base->tag == TYPE_FLOAT) ? 4 : 8;
                        }
                    }
                }
                zc_emit_asan_access(c, (uint32_t)operand_temp, (uint32_t)(p_size ? p_size : 8), 0);
                if (c->opts.sanitize_null) {
                    int pw = zc_target_is_32bit(c) ? 4 : 8;
                    ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)operand_temp,
                        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                        .imm = ZC_OVF_OP_NULL_PTR, .label_idx = 0, .width = (uint8_t)pw});
                }
                if (ti && ti->kind == TYPE_KIND_COMPLEX) {
                    /* A complex rvalue is already in address form. */
                    c->expr.is_float = 0;
                    return operand_temp;
                }
                if (ti && ti->is_decimal && ti->dec_width == 32 && zc_dec_active(c)) {
                    /* _Decimal32 dereference: raw BID pattern load (keep sanitizer checks above). */
                    ir_emit_load_32(c, result_temp, operand_temp);
                    c->expr.is_float = 0;
                    return result_temp;
                }
                if (is_fp) {
                    if (p_size == 4) ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)operand_temp);
                    else ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)operand_temp);
                    c->expr.is_float = 1;
                    return result_temp;
                }
                if (p_size == 1) ir_emit_load_byte(c, result_temp, operand_temp);
                else if (p_size == 2) ir_emit_load_16(c, result_temp, operand_temp);
                else if (p_size == 4) ir_emit_load_32(c, result_temp, operand_temp);
                else if (!is_struct && (p_size == 16 || (ti && ti->kind == TYPE_KIND_INT128))) {
                    if (zc_target_is_32bit(c) && ti && ti->kind == TYPE_KIND_INT128)
                        ir_emit_mov_reg(c, result_temp, operand_temp);
                    else ir_emit_load128(c, result_temp, operand_temp);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 1;
                    return result_temp;
                }
                else if (!is_struct && zc_target_is_32bit(c) &&
                         (p_size == 8 || (ti && ti->kind == TYPE_KIND_LONG))) {
                    ir_emit_load64(c, result_temp, operand_temp, 0);
                    c->expr.is_float = 0;
                    c->expr.is_64 = 1;
                    return result_temp;
                }
                else ir_emit_deref(c, result_temp, operand_temp);
                if (c->opts.sanitize_bool && ti && ti->kind == TYPE_KIND_BOOL) {
                    ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)result_temp,
                        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                        .imm = ZC_OVF_OP_BOOL_ENUM, .label_idx = 0, .width = 4});
                }
                lower_extend_narrow(c, result_temp, ti);
                break;
            }
            case TK_MINUS:  /* Negation */
                {
                    /* Sprint 480: complex negation. The operand is address-form;
                     * copy it to a fresh temp object and negate each part:
                     * float parts flip the sign bit (keeps -0.0), integer
                     * parts use neg. */
                    TypeInfo *cn_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
                    const ZeroCCType *cn_zt = NULL;
                    ZeroCCASTNode *cn_node = zero_cc_ast_get(arena, node->left);
                    if (cn_node && cn_node->tag == NODE_IDENT) {
                        ZeroCCSym *sym = zero_cc_find_local(c, cn_node->s.str);
                        if (sym && zero_cc_type_is_complex(&sym->type)) cn_zt = &sym->type;
                        else {
                            ZeroCCGlobalVar *gv = find_global_var(c, cn_node->s.str);
                            if (gv && zero_cc_type_is_complex(&gv->type)) cn_zt = &gv->type;
                        }
                    }
                    if ((cn_ti && cn_ti->kind == TYPE_KIND_COMPLEX) || (cn_zt && cn_zt->is_complex)) {
                        const TypeInfo *cel = (cn_ti && cn_ti->kind == TYPE_KIND_COMPLEX) ? cn_ti->details.array.base : NULL;
                        size_t cesz = cel ? type_size(cel) : (cn_zt && cn_zt->base ? cn_zt->base->size : 8);
                        if (cesz == 0) cesz = 8;
                        bool cflt = cel ? zc_cx_elem_fp_ti(cel) :
                                    (cn_zt && cn_zt->base ? zc_cx_elem_fp_zt(cn_zt->base) : true);
                        if (cflt && cesz != 2 && cesz != 4 && cesz != 8 && cesz != 16) cesz = 8; /* LD stride 16 */
                        if (!cflt && zc_reject_wide_complex_op32(c, cflt, cesz)) { c->expr.is_float = 0; return operand_temp; }
                        size_t csz = cesz * 2;
                        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                        c->loc.stack_frame += (int32_t)csz;
                        int32_t res_off = c->loc.stack_frame;
                        int res_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
                        for (int part = 0; part < 2; part++) {
                            int po = zc_alloc_temp(c); ir_emit_mov_imm(c, po, (int)(cesz * (size_t)part));
                            int src_p = zc_alloc_temp(c); ir_emit_add(c, src_p, operand_temp, po);
                            int dst_p = zc_alloc_temp(c); ir_emit_add(c, dst_p, res_addr, po);
                            if (cflt && cesz == 2) {
                                int v = zc_alloc_temp(c); ir_emit_load_16(c, v, src_p);
                                int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, 0x8000);
                                int x = zc_alloc_temp(c); ir_emit_xor(c, x, v, m);
                                ir_emit_store_16(c, x, dst_p);
                            } else if (cflt) {
                                /* copy 32-bit words, flipping the top bit of the last */
                                size_t words = cesz / 4;
                                for (size_t w = 0; w < words; w++) {
                                    int wo = zc_alloc_temp(c); ir_emit_mov_imm(c, wo, (int)(w * 4));
                                    int sa = zc_alloc_temp(c); ir_emit_add(c, sa, src_p, wo);
                                    int da = zc_alloc_temp(c); ir_emit_add(c, da, dst_p, wo);
                                    int v = zc_alloc_temp(c); ir_emit_load_32(c, v, sa);
                                    if (w + 1 == words) {
                                        int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, (int64_t)0x80000000LL);
                                        int x = zc_alloc_temp(c); ir_emit_xor(c, x, v, m);
                                        v = x;
                                    }
                                    ir_emit_store_32(c, v, da);
                                }
                            } else {
                                int v = zc_alloc_temp(c), nv = zc_alloc_temp(c);
                                if (cesz == 1) { ir_emit_load_byte(c, v, src_p); ir_emit_neg(c, nv, v); ir_emit_store_byte(c, nv, dst_p); }
                                else if (cesz == 2) { ir_emit_load_16(c, v, src_p); ir_emit_neg(c, nv, v); ir_emit_store_16(c, nv, dst_p); }
                                else if (cesz == 4) { ir_emit_load_32(c, v, src_p); ir_emit_neg(c, nv, v); ir_emit_store_32(c, nv, dst_p); }
                                else { ir_emit_deref(c, v, src_p); ir_emit_neg(c, nv, v); ir_emit_store_64(c, nv, dst_p); }
                            }
                        }
                        c->expr.is_float = 0;
                        return res_addr;
                    }
                }
                if (c->expr.is_float) {
                    /* IEEE 754 float negation: flip the sign bit (bit 63).
                     * (0.0 - x) does not preserve -0.0 because 0.0 - 0.0 = +0.0
                     * per IEEE 754 §6.3. */
                    /* Stay past the callee-save area: on aarch32 the first
                     * 8-byte slot at fp-8 is where r4/r5 are saved, so the
                     * sign-flip scratch clobbered the caller's r4/r5. */
                    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
                        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot = c->loc.stack_frame;
                    ir_emit_fstore(c, (uint32_t)operand_temp, TEMP_NONE, -slot);
                    /* A 32-bit target loads one 4-byte word, so the sign bit
                     * (bit 63) lives in the HIGH word at slot+4 (little
                     * endian): flip bit 31 there. */
                    bool w32 = zc_target_is_32bit(c);
                    int32_t sign_off = w32 ? -slot + 4 : -slot;
                    int int_temp = zc_alloc_temp(c);
                    ir_emit_load(c, int_temp, BE(c)->fp_reg, sign_off);
                    int sign_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sign_mask, w32 ? (int64_t)0x80000000LL : (int64_t)0x8000000000000000ULL);
                    int flipped = zc_alloc_temp(c);
                    ir_emit_xor(c, flipped, int_temp, sign_mask);
                    ir_emit_store(c, flipped, BE(c)->fp_reg, sign_off);
                    ir_emit_fload(c, (uint32_t)result_temp, TEMP_NONE, -slot);
                    c->expr.is_float = 1;
                    return result_temp;
                }
                {
                    /* 128-bit negation: operand is a GPR128 (lo,hi) pair, so use the
                     * dedicated two's-complement neg128, not the 64-bit ir_emit_neg
                     * (which only touches the low half and leaves hi = copy of lo). */
                    TypeInfo *neg128_ti = ast_node_get_typeinfo(c, node);
                    if (neg128_ti && neg128_ti->kind == TYPE_KIND_INT128) {
                        if (zc_target_is_32bit(c)) {
                            int slot = zc_w32_i128_unop(c, TK_MINUS, operand_temp);
                            slot = zc_bitfield_reduce128_addr(c, arena, node->left,
                                                              AST_NULL, slot, false);
                            ir_emit_mov_reg(c, result_temp, slot);
                        } else {
                            ir_emit_neg128(c, result_temp, operand_temp);
                            result_temp = zc_bitfield_reduce128(c, arena, node->left,
                                                                AST_NULL, result_temp, false);
                        }
                        c->expr.is_128 = 1;
                        break;
                    }
                }
                if (zc_target_is_32bit(c) && (c->expr.is_64 || zc_node_is_int64(c, node))) {
                    int src = zc_operand_to64(c, arena, node->left);
                    ir_emit_neg64(c, result_temp, src);
                    result_temp = zc_bitfield_reduce64(c, arena, node->left,
                                                       AST_NULL, result_temp, false);
                    c->expr.is_64 = 1;
                    break;
                }
                ir_emit_neg(c, result_temp, operand_temp);
                result_temp = zc_binop_bitfield_reduce(c, arena, node->left,
                                                       AST_NULL, result_temp, false);
                /* C99 6.5.3.3: the result type is the promoted operand
                 * type, so a 32-bit unsigned negation wraps at 32 bits
                 * (-1U == 0xFFFFFFFF, not 0xFFFFFFFFFFFFFFFF) and a
                 * 1/2-byte operand promotes to signed int.  Without the
                 * mark the full-width negation poisons later 32-bit
                 * compares/divides (c-torture pr49039, pr56250). */
                {
                    TypeInfo *neg_ti = ast_node_get_typeinfo(c, node);
                    if (neg_ti) {
                        size_t nwsz = type_size(neg_ti);
                        if (nwsz == 4) {
                            bool wu = (neg_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
                            ir_mark_last_width(c, wu ? (uint8_t)(8 + 4) : (uint8_t)4);
                        } else if (nwsz == 1 || nwsz == 2) {
                            ir_mark_last_width(c, 4); /* integer promotion */
                        }
                    }
                }
                break;
            case TK_BANG: { /* Logical NOT: !operand */
                TypeInfo *op_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
                if (op_ti && op_ti->kind == TYPE_KIND_COMPLEX) {
                    const TypeInfo *cel = op_ti->details.array.base;
                    size_t esz = (cel) ? type_size(cel) : 8;
                    int elem_half = zc_cx_elem_half_ti(cel);
                    bool is_elem_fp = cel ? zc_cx_elem_fp_ti(cel) : true;
                    if (is_elem_fp && elem_half == 0 && esz != 4 && esz != 8 && esz != 16) esz = 8; /* LD stride 16 */
                    zc_reject_wide_complex_op32(c, is_elem_fp, esz);
                    int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)esz);
                    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, operand_temp, o2);
                    if (is_elem_fp) {
                        rh = zc_cx_load_fp_part(c, operand_temp, esz, elem_half);
                        li = zc_cx_load_fp_part(c, a2, esz, elem_half);
                        int zf = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)zf, (int64_t)zc_rodata_double_offset(c, 0.0));
                        int er = zc_alloc_temp(c);
                        ir_emit_cmp(c, rh, zf);
                        ir_emit_cond_set(c, er, CC_EQ);
                        int ei = zc_alloc_temp(c);
                        ir_emit_cmp(c, li, zf);
                        ir_emit_cond_set(c, ei, CC_EQ);
                        ir_emit(c, (Instr){.op = OP_AND, .temp_dest = result_temp,
                                        .temp_src1 = er, .temp_src2 = ei});
                    } else {
                        if (esz == 1) { ir_emit_load_byte(c, rh, operand_temp); ir_emit_load_byte(c, li, a2); }
                        else if (esz == 2) { ir_emit_load_16(c, rh, operand_temp); ir_emit_load_16(c, li, a2); }
                        else if (esz == 4) { ir_emit_load_32(c, rh, operand_temp); ir_emit_load_32(c, li, a2); }
                        else { ir_emit_deref(c, rh, operand_temp); ir_emit_deref(c, li, a2); }
                        int er = zc_alloc_temp(c);
                        ir_emit_cmp_zero(c, rh);
                        ir_emit_cond_set(c, er, CC_EQ);
                        int ei = zc_alloc_temp(c);
                        ir_emit_cmp_zero(c, li);
                        ir_emit_cond_set(c, ei, CC_EQ);
                        ir_emit(c, (Instr){.op = OP_AND, .temp_dest = result_temp,
                                        .temp_src1 = er, .temp_src2 = ei});
                    }
                    c->expr.is_float = 0;
                } else if (c->expr.is_float) {
                    int zero_i = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zero_i, 0);
                    int zero_f = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                    ir_emit_cmp(c, operand_temp, zero_f);
                    ir_emit_cond_set(c, result_temp, CC_EQ);
                    c->expr.is_float = 0;
                } else if (zc_target_is_32bit(c) && (c->expr.is_64 || zc_node_is_int64(c, zero_cc_ast_get(arena, node->left)))) {
                    int src = zc_operand_to64(c, arena, node->left);
                    int zero64 = zc_alloc_temp(c);
                    ir_emit_mov64_imm(c, zero64, 0);
                    ir_emit_cmp64(c, src, zero64);
                    ir_emit_cond_set(c, result_temp, CC_EQ);
                    c->expr.is_64 = 0;
                } else {
                    ir_emit_cmp_zero(c, operand_temp);
                    ir_emit_cond_set(c, result_temp, CC_EQ);
                }
                break;
            }
            case TK_TILDE: { /* Bitwise NOT / Complex conjugate (~x) */
                TypeInfo *op_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
                const ZeroCCType *op_zt = NULL;
                ZeroCCASTNode *op_node = zero_cc_ast_get(arena, node->left);
                if (op_node && op_node->tag == NODE_IDENT) {
                    ZeroCCSym *sym = zero_cc_find_local(c, op_node->s.str);
                    if (sym && zero_cc_type_is_complex(&sym->type)) op_zt = &sym->type;
                    else {
                        ZeroCCGlobalVar *gv = find_global_var(c, op_node->s.str);
                        if (gv && zero_cc_type_is_complex(&gv->type)) op_zt = &gv->type;
                    }
                }
                if ((op_ti && op_ti->kind == TYPE_KIND_COMPLEX) || (op_zt && op_zt->is_complex)) {
                    const TypeInfo *cel = (op_ti && op_ti->kind == TYPE_KIND_COMPLEX) ? op_ti->details.array.base : NULL;
                    size_t cesz = cel ? type_size(cel) : (op_zt && op_zt->base ? op_zt->base->size : 8);
                    if (cesz == 0) cesz = 8;
                    int c_half = cel ? zc_cx_elem_half_ti(cel) : zc_cx_elem_half_zt(op_zt ? op_zt->base : NULL);
                    bool cflt = cel ? zc_cx_elem_fp_ti(cel) :
                                (op_zt && op_zt->base ? zc_cx_elem_fp_zt(op_zt->base) : true);
                    if (cflt && c_half == 0 && cesz != 4 && cesz != 8 && cesz != 16) cesz = 8; /* LD stride 16 */
                    zc_reject_wide_complex_op32(c, cflt, cesz);
                    int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
                    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, operand_temp, o2);
                    int neg_li = zc_alloc_temp(c);
                    if (cflt) {
                        rh = zc_cx_load_fp_part(c, operand_temp, cesz, c_half);
                        li = zc_cx_load_fp_part(c, a2, cesz, c_half);
                        int zero_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_i, 0);
                        int zero_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                        ir_emit_fsub(c, (uint32_t)neg_li, (uint32_t)zero_f, (uint32_t)li);
                    } else {
                        if (cesz == 1) { ir_emit_load_byte(c, rh, operand_temp); ir_emit_load_byte(c, li, a2); }
                        else if (cesz == 2) { ir_emit_load_16(c, rh, operand_temp); ir_emit_load_16(c, li, a2); }
                        else if (cesz == 4) { ir_emit_load_32(c, rh, operand_temp); ir_emit_load_32(c, li, a2); }
                        else { ir_emit_deref(c, rh, operand_temp); ir_emit_deref(c, li, a2); }
                        ir_emit_neg(c, neg_li, li);
                    }
                    size_t csz = cesz * 2;
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += (int32_t)csz;
                    int32_t res_off = c->loc.stack_frame;
                    int res_addr = zc_alloc_temp(c);
                    ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
                    int res_a2 = zc_alloc_temp(c);
                    ir_emit_add(c, res_a2, res_addr, o2);
                    if (cflt) {
                        zc_cx_store_fp_part(c, res_addr, rh, cesz, c_half);
                        zc_cx_store_fp_part(c, res_a2, neg_li, cesz, c_half);
                    } else {
                        if (cesz == 1) { ir_emit_store_byte(c, rh, res_addr); ir_emit_store_byte(c, neg_li, res_a2); }
                        else if (cesz == 2) { ir_emit_store_16(c, rh, res_addr); ir_emit_store_16(c, neg_li, res_a2); }
                        else if (cesz == 4) { ir_emit_store_32(c, rh, res_addr); ir_emit_store_32(c, neg_li, res_a2); }
                        else { ir_emit_store_64(c, rh, res_addr); ir_emit_store_64(c, neg_li, res_a2); }
                    }
                    c->expr.is_float = 0;
                    c->expr.cx_valid = 1;
                    c->expr.cx_rr = rh;
                    c->expr.cx_ri = neg_li;
                    c->expr.cx_esz = (int)cesz;
                    return res_addr;
                }
                /* 128-bit bitwise NOT: operand is a GPR128 (lo,hi) pair, so use
                 * NOT128, not the 64-bit ir_emit_not (which only inverts the low
                 * half and leaves hi untouched). */
                {
                    TypeInfo *tilde128_ti = ast_node_get_typeinfo(c, node);
                    if (tilde128_ti && tilde128_ti->kind == TYPE_KIND_INT128) {
                        if (zc_target_is_32bit(c)) {
                            int slot = zc_w32_i128_unop(c, TK_TILDE, operand_temp);
                            slot = zc_bitfield_reduce128_addr(c, arena, node->left,
                                                              AST_NULL, slot, false);
                            ir_emit_mov_reg(c, result_temp, slot);
                        } else {
                            ir_emit_not128(c, result_temp, operand_temp);
                            result_temp = zc_bitfield_reduce128(c, arena, node->left,
                                                                AST_NULL, result_temp, false);
                        }
                        c->expr.is_128 = 1;
                        break;
                    }
                }
                if (zc_target_is_32bit(c) && (c->expr.is_64 || zc_node_is_int64(c, node))) {
                    int src = zc_operand_to64(c, arena, node->left);
                    ir_emit_not64(c, result_temp, src);
                    result_temp = zc_bitfield_reduce64(c, arena, node->left,
                                                       AST_NULL, result_temp, false);
                    c->expr.is_64 = 1;
                    break;
                }
                ir_emit_not(c, result_temp, operand_temp);
                result_temp = zc_binop_bitfield_reduce(c, arena, node->left,
                                                       AST_NULL, result_temp, false);
                break;
            }
            default:
                /* Unary + (identity): keep the operand's float-ness so a
                 * following mixed int/FP op does not cvtsi2sd the bits
                 * (c-torture execute/ieee/mzero2: `+1.00 / pzero`). An FP
                 * operand must move through an FP-class temp (fmov), not
                 * a GP mov_reg. */
                if (c->expr.is_float) {
                    ir_emit_fmov(c, (uint32_t)result_temp, (uint32_t)operand_temp);
                    return result_temp;
                }
                ir_emit_mov_reg(c, result_temp, operand_temp);
                break;
        }
        /* C99 width semantics: bitwise NOT produces a full-width bit
         * pattern that must be re-extended to the operand's int width.
         * (Negation of an already-extended operand stays extended; the
         * INT_MIN case is UB in C.) */
        if (node->aux.op == TK_TILDE) {
            TypeInfo *u_ti = ast_node_get_typeinfo(c, node);
            if (u_ti) {
                size_t wsz = type_size(u_ti);
                bool wu = (u_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
                /* Integer promotion: ~ on a char/short operand yields a
                 * signed int, so ~(unsigned char)1 is -2, not 254. */
                if (wsz == 1 || wsz == 2) { wsz = 4; wu = false; }
                if (wsz == 4) {
                    ir_mark_last_width(c, wu ? (uint8_t)(8 + wsz) : (uint8_t)wsz);
                }
            }
        }
        if (node->aux.op != TK_PLUS && node->aux.op != '+')
            c->expr.is_float = 0;
        return result_temp;
}

/* Integer local initialization stores the converted value. Test both
 * limbs for wide inputs before reducing to the byte-sized bool. */
int lower_local_init_value(ZeroCCCompiler *c, int src,
                           const ZeroCCType *type, int is128) {
    if (type->tag != TYPE_BOOL) return src;
    int val = zc_alloc_temp(c);
    if (is128) {
        int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
        ir_emit_trunc128_64(c, lo, src);
        ir_emit_hi128(c, hi, src);
        ir_emit_or(c, val, lo, hi);
    } else if (zc_target_is_32bit(c) && c->expr.is_64) {
        int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, lo, src);
        ir_emit_hi64(c, hi, src);
        ir_emit_or(c, val, lo, hi);
    } else {
        ir_emit_mov_reg(c, val, src);
    }
    lower_bool_normalize(c, val);
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;
    return val;
}
