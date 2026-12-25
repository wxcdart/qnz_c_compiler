#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 378/379: store through a dereferenced pointer, split out of lower_expr_assign. Returns true when it lowered the assignment. */

bool zc_assign_deref_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {

        /* Dereference assignment (*ptr = expr): evaluate LHS target address
         * BEFORE RHS value expression so that RHS calling-convention return
         * registers (VREG_0 / VREG_2 / VREG_F0) are not clobbered by any
         * function calls or statement expressions inside the LHS address
         * computation (e.g. GCC c-torture execute/20000917-1.c:
         * `*({ ({ one(); &a; }); }) = zero();`). Also supports full by-value
         * struct copies for 9-16B (register pair) and >16B (memory buffer). */
        if (left_node && left_node->tag == NODE_UNOP && (left_node->aux.op == '*' || left_node->aux.op == TK_STAR)) {
            ZeroCCASTNode *inner = zero_cc_ast_get(arena, left_node->left);
            if (inner && inner->tag == NODE_IDENT) {
                ZeroCCSym *ptr_sym = zero_cc_find_local(c, inner->s.str);
                if (ptr_sym && ptr_sym->type.base && ptr_sym->type.base->is_const) {
                    diag_report_error_at_token(c, "cannot assign to const-qualified pointer target '%s'", inner->s.str);
                    { *res = TEMP_NONE; return true; }
                }
            }
            int ptr_temp = lower_expr(c, arena, left_node->left);

            /* Target size up front (it decides the RHS lowering form).
             * The rhs-type fallback below is filled in after the RHS is
             * lowered. */
            size_t p_size = 4;
            TypeInfo *target_ti = ast_node_get_typeinfo(c, left_node);
            if (target_ti) {
                p_size = type_size(target_ti);
            } else if (inner && inner->tag == NODE_IDENT) {
                ZeroCCSym *ps = zero_cc_find_local(c, inner->s.str);
                if (ps && ps->type.base && ps->type.base->size > 0) {
                    p_size = ps->type.base->size;
                }
            }

            zc_emit_asan_access(c, (uint32_t)ptr_temp, (uint32_t)p_size, 1);
            ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
            int right_temp;
            if (p_size > 16 && rhs_node && rhs_node->tag == NODE_IDENT) {
                ZeroCCSym *rhs_sym = zero_cc_find_local(c, rhs_node->s.str);
                if (rhs_sym && (rhs_sym->type.tag == TYPE_STRUCT || rhs_sym->type.tag == TYPE_UNION) &&
                    rhs_sym->type.size > 16) {
                    /* >16B by-value struct RHS must be a buffer address
                     * for the chunked copy below. A local struct ident
                     * normally lowers to an 8-byte value load (the form
                     * by-value argument marshaling needs), so take its
                     * address instead (c-torture pr35472.c: `*p = a;`
                     * with a 64-byte local struct). */
                    right_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, right_temp, BE(c)->fp_reg, -rhs_sym->stack_offset);
                    c->expr.is_float = 0;
                } else {
                    right_temp = lower_expr(c, arena, node->right);
                }
            } else {
                right_temp = lower_expr(c, arena, node->right);
            }
            if (p_size == 4 && !target_ti) {
                TypeInfo *rhs_ti = (rhs_node) ? ast_node_get_typeinfo(c, rhs_node) : NULL;
                if (rhs_ti && type_size(rhs_ti) > 0) p_size = type_size(rhs_ti);
            }

            /* Zero-size struct target (`*((struct g*)p) = ...` with
             * `struct g {}`): the store has no bytes to write. The LHS
             * address (with any side effects, e.g. p++) and the RHS were
             * lowered above for their side effects; emit no store - an
             * 8-byte store here scribbles past the empty object
             * (c-torture execute/zero-struct-1). */
            if (p_size == 0 && target_ti &&
                (target_ti->kind == TYPE_KIND_STRUCT || target_ti->kind == TYPE_KIND_UNION)) {
                c->expr.is_float = 0;
                { *res = right_temp; return true; }
            }

            /* Pointer compound assignment scaling (p += n / p -= n) */
            if (is_compound && (node->aux.op == TK_ADD_ASSIGN || node->aux.op == TK_SUB_ASSIGN)) {
                TypeInfo *lvti = ast_node_get_typeinfo(c, left_node);
                if (lvti && (type_is_pointer(lvti) || lvti->kind == TYPE_KIND_ARRAY)) {
                    size_t psz = type_size(lvti->kind == TYPE_KIND_ARRAY ?
                        lvti->details.array.base : lvti->details.pointer.base);
                    if (psz > 1) {
                        int si = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, si, (int32_t)psz);
                        int s = zc_alloc_temp(c);
                        ir_emit_mul(c, s, right_temp, si);
                        right_temp = s;
                    }
                }
            }

            int final_val = right_temp;
            if (is_compound && target_ti && type_is_vector(target_ti)) {
                /* Per-lane compound assignment through a pointer-to-vector
                 * (*w += v, *w %= n, ...): the target is in address form
                 * (ptr_temp); the RHS is either a vector in address form
                 * (per-lane read) or a scalar broadcast to every lane. */
                TypeInfo *lt = target_ti->details.array.base;
                size_t elsz = lt ? type_size(lt) : 1;
                size_t lanes = p_size / (elsz ? elsz : 1);
                bool lt_float = lt && type_is_floating(lt);
                bool lt_uns = lt && type_is_unsigned(lt);
                ZeroCCASTNode *rhs_node_c = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                TypeInfo *rhs_ti_c = rhs_node_c ? ast_node_get_typeinfo(c, rhs_node_c) : NULL;
                bool rhs_is_scalar_c = !(rhs_ti_c && type_is_vector(rhs_ti_c));
                for (size_t i = 0; i < lanes; i++) {
                    int laddr = zc_alloc_temp(c);
                    if (i == 0) { ir_emit_mov_reg(c, laddr, ptr_temp); }
                    else {
                        int off = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off, (int32_t)(i * elsz));
                        ir_emit_add(c, laddr, ptr_temp, off);
                    }
                    int cur = zc_alloc_temp(c);
                    int rvl = zc_alloc_temp(c);
                    if (lt_float) {
                        /* Float element: double-width FP model */
                        if (elsz == 4) ir_emit_vloadss(c, (uint32_t)cur, (uint32_t)laddr);
                        else ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)laddr);
                        if (!rhs_is_scalar_c) {
                            int raddr = zc_alloc_temp(c);
                            if (i == 0) { ir_emit_mov_reg(c, raddr, right_temp); }
                            else { int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)(i * elsz));
                                   ir_emit_add(c, raddr, right_temp, o2); }
                            if (elsz == 4) ir_emit_vloadss(c, (uint32_t)rvl, (uint32_t)raddr);
                            else ir_emit_vloadsd(c, (uint32_t)rvl, (uint32_t)raddr);
                        } else if (c->expr.is_float) {
                            ir_emit_mov_reg(c, rvl, right_temp);
                        } else {
                            ir_emit_cvtsi2sd(c, (uint32_t)rvl, (uint32_t)right_temp);
                        }
                        int res = zc_alloc_temp(c);
                        switch (node->aux.op) {
                            case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)res, (uint32_t)cur, (uint32_t)rvl); break;
                            case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)res, (uint32_t)cur, (uint32_t)rvl); break;
                            case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)res, (uint32_t)cur, (uint32_t)rvl); break;
                            default:            ir_emit_fdiv(c, (uint32_t)res, (uint32_t)cur, (uint32_t)rvl); break;
                        }
                        if (elsz == 4) ir_emit_vstoress(c, laddr, (uint32_t)res);
                        else ir_emit_vstoresd(c, laddr, (uint32_t)res);
                        continue;
                    }
                    if (elsz == 1) { ir_emit_load_byte(c, cur, laddr); ir_emit_load_byte(c, rvl, laddr); }
                    else if (elsz == 2) { ir_emit_load_16(c, cur, laddr); ir_emit_load_16(c, rvl, laddr); }
                    else if (elsz == 4) { ir_emit_load_32(c, cur, laddr); ir_emit_load_32(c, rvl, laddr); }
                    else { ir_emit_deref(c, cur, laddr); ir_emit_deref(c, rvl, laddr); }
                    if (!rhs_is_scalar_c) {
                        int raddr = zc_alloc_temp(c);
                        if (i == 0) { ir_emit_mov_reg(c, raddr, right_temp); }
                        else { int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)(i * elsz));
                               ir_emit_add(c, raddr, right_temp, o2); }
                        if (elsz == 1) ir_emit_load_byte(c, rvl, raddr);
                        else if (elsz == 2) ir_emit_load_16(c, rvl, raddr);
                        else if (elsz == 4) ir_emit_load_32(c, rvl, raddr);
                        else ir_emit_deref(c, rvl, raddr);
                    } else {
                        ir_emit_mov_reg(c, rvl, right_temp);
                    }
                    int res = zc_alloc_temp(c);
                    switch (node->aux.op) {
                        case TK_ADD_ASSIGN: ir_emit_add(c, res, cur, rvl); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)res, cur, rvl, ZC_OVF_OP_ADD); break;
                        case TK_SUB_ASSIGN: ir_emit_sub(c, res, cur, rvl); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)res, cur, rvl, ZC_OVF_OP_SUB); break;
                        case TK_MUL_ASSIGN: ir_emit_mul(c, res, cur, rvl); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)res, cur, rvl, ZC_OVF_OP_MUL); break;
                        case TK_DIV_ASSIGN: ir_emit_div(c, res, cur, rvl); break;
                        case TK_MOD_ASSIGN: ir_emit_mod(c, res, cur, rvl); break;
                        case TK_AND_ASSIGN: ir_emit_and(c, res, cur, rvl); break;
                        case TK_OR_ASSIGN:  ir_emit_or(c, res, cur, rvl); break;
                        case TK_XOR_ASSIGN: ir_emit_xor(c, res, cur, rvl); break;
                        case TK_SHL_ASSIGN: ir_emit_shl(c, res, cur, rvl); break;
                        case TK_SHR_ASSIGN:
                            if (lt_uns) {
                                if (elsz < 8) ir_emit_zext(c, cur, (int)elsz);
                                ir_emit_shr(c, res, cur, rvl);
                            } else {
                                if (elsz < 8) ir_emit_sext(c, cur, (int)elsz);
                                ir_emit_sar(c, res, cur, rvl);
                            }
                            break;
                        default: res = rvl; break;
                    }
                    if (elsz == 1) ir_emit_store_byte(c, res, laddr);
                    else if (elsz == 2) ir_emit_store_16(c, res, laddr);
                    else if (elsz == 4) ir_emit_store_32(c, res, laddr);
                    else ir_emit_store_64(c, res, laddr);
                }
                final_val = zc_alloc_temp(c);
                ir_emit_mov_imm(c, final_val, 0);
                c->expr.is_float = 0;
                { *res = final_val; return true; }
            }
            if (is_compound && target_ti && type_is_integer(target_ti) &&
                c->expr.is_float && p_size <= 8 &&
                !(zc_target_is_32bit(c) && p_size > 4) &&
                (node->aux.op == TK_ADD_ASSIGN || node->aux.op == TK_SUB_ASSIGN ||
                 node->aux.op == TK_MUL_ASSIGN || node->aux.op == TK_DIV_ASSIGN)) {
                /* Integer compound with a floating RHS (*p += 0.5, _Bool
                 * included): the arithmetic is floating-point and the
                 * result converts to the pointee type (_Bool by != 0),
                 * like the ident/member funnels. */
                int curr_val = zc_alloc_temp(c);
                if (p_size == 1) ir_emit_load_byte(c, curr_val, ptr_temp);
                else if (p_size == 2) ir_emit_load_16(c, curr_val, ptr_temp);
                else if (p_size == 4) ir_emit_load_32(c, curr_val, ptr_temp);
                else ir_emit_deref(c, curr_val, ptr_temp);
                final_val = zc_emit_int_fp_compound(c, arena, node, node->aux.op,
                                                    curr_val, right_temp, target_ti);
                c->expr.is_float = 0;
            } else if (is_compound) {
                /* C11 6.5.16.1: floating-point compound assignment through a
                 * pointer/deref (*p += x, a[i] += x). The current value must
                 * be loaded as a float and the arithmetic done in floating
                 * point - an integer load (deref) + integer add operates on
                 * the raw IEEE-754 bit pattern, not the value (Sprint 126:
                 * sqlite3AtoF's dekkerMul2 `x[1] += cc` miscompiled to 2x).
                 * Mirrors the global-variable float compound path. */
                if (target_ti && type_is_floating(target_ti)) {
                    /* C11 6.5.16.1: floating-point compound through a pointer/
                     * deref (*p += x). Do the math in the pointee's native
                     * width: load (vloadss/vloadsd), convert the RHS to the
                     * same width, FADD (width from temp tags), store. C99
                     * 6.3.1.3: int RHS converts. Sprint 126: the old code did
                     * an integer deref + integer add on the raw IEEE-754 bits. */
                    int curr_val = zc_alloc_temp(c);
                    if (p_size == 4) ir_emit_vloadss(c, (uint32_t)curr_val, (uint32_t)ptr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)curr_val, (uint32_t)ptr_temp);
                    int rhs_f = right_temp;
                    ZeroCCASTNode *rhs_node_u = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                    const TypeInfo *rhs_ti_u = rhs_node_u ? ast_node_get_typeinfo(c, rhs_node_u) : NULL;
                    int rhs_w = (rhs_ti_u && rhs_ti_u->kind == TYPE_KIND_FLOAT) ? 4 :
                                (rhs_ti_u && rhs_ti_u->kind == TYPE_KIND_DOUBLE) ? 8 : 0; /* 0 = int */
                    if (p_size == 4) {
                        if (rhs_w == 8) { int t = zc_alloc_temp(c); ir_emit_cvtsd2ss(c, (uint32_t)t, (uint32_t)right_temp); rhs_f = t; }
                        else if (rhs_w == 0) rhs_f = zc_emit_int_to_fp(c, right_temp, rhs_ti_u, true); /* u64/jam aware; double-width FP model */
                    } else {
                        if (rhs_w == 4) { int t = zc_alloc_temp(c); ir_emit_cvtss2sd(c, (uint32_t)t, (uint32_t)right_temp); rhs_f = t; }
                        else if (rhs_w == 0) rhs_f = zc_emit_int_to_fp(c, right_temp, rhs_ti_u, false);
                    }
                    int op_res = zc_alloc_temp(c);
                    switch (node->aux.op) {
                        case TK_ADD_ASSIGN: ir_emit_fadd(c, op_res, curr_val, rhs_f); break;
                        case TK_SUB_ASSIGN: ir_emit_fsub(c, op_res, curr_val, rhs_f); break;
                        case TK_MUL_ASSIGN: ir_emit_fmul(c, op_res, curr_val, rhs_f); break;
                        case TK_DIV_ASSIGN: ir_emit_fdiv(c, op_res, curr_val, rhs_f); break;
                        default: ir_emit_mov_reg(c, op_res, rhs_f); break; /* bit/shift/mod invalid */
                    }
                    final_val = op_res;
                    c->expr.is_float = 1;
                } else {
                    int curr_val = zc_alloc_temp(c);
                    if (p_size == 1) ir_emit_load_byte(c, curr_val, ptr_temp);
                    else if (p_size == 2) ir_emit_load_16(c, curr_val, ptr_temp);
                    else if (p_size == 4) ir_emit_load_32(c, curr_val, ptr_temp);
                    else ir_emit_deref(c, curr_val, ptr_temp);
                    lower_extend_narrow(c, curr_val, target_ti);
                    int op_res = zc_alloc_temp(c);
                    switch (node->aux.op) {
                        case TK_ADD_ASSIGN: ir_emit_add(c, op_res, curr_val, right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, right_temp, ZC_OVF_OP_ADD); break;
                        case TK_SUB_ASSIGN: ir_emit_sub(c, op_res, curr_val, right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, right_temp, ZC_OVF_OP_SUB); break;
                        case TK_MUL_ASSIGN: ir_emit_mul(c, op_res, curr_val, right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, right_temp, ZC_OVF_OP_MUL); break;
                        case TK_DIV_ASSIGN: ir_emit_div(c, op_res, curr_val, right_temp); break;
                        case TK_MOD_ASSIGN: ir_emit_mod(c, op_res, curr_val, right_temp); break;
                        case TK_AND_ASSIGN: ir_emit_and(c, op_res, curr_val, right_temp); break;
                        case TK_OR_ASSIGN:  ir_emit_or(c, op_res, curr_val, right_temp); break;
                        case TK_XOR_ASSIGN: ir_emit_xor(c, op_res, curr_val, right_temp); break;
                        case TK_SHL_ASSIGN: ir_emit_shl(c, op_res, curr_val, right_temp); break;
                        case TK_SHR_ASSIGN: lower_emit_shr_assign(c, arena, node->left, op_res, curr_val, right_temp); break;
                        default: op_res = right_temp; break;
                    }
                    final_val = op_res;
                }
            }
            if (!is_compound && c->expr.is_float &&
                target_ti && type_is_integer(target_ti) && p_size <= 8 &&
                !(zc_target_is_32bit(c) && p_size > 4)) {
                /* *p = 0.5 through an integer pointer (_Bool included):
                 * convert to the pointee type before the store; an FP
                 * store writes the bit pattern. */
                if (target_ti->kind == TYPE_KIND_BOOL) {
                    final_val = lower_bool_from_double(c, final_val);
                } else {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvttsd2si(c, (uint32_t)conv, (uint32_t)final_val);
                    final_val = conv;
                    lower_extend_narrow(c, final_val, target_ti);
                }
                c->expr.is_float = 0;
            }
            if (!c->expr.is_float && !is_compound &&
                target_ti && type_is_floating(target_ti)) {
                /* C11 6.5.16.1: `*p = <int>` into a float/double pointee
                 * must convert before the FP store (c-torture pr47538). */
                int cvt_t = zc_alloc_temp(c);
                cvt_t = zc_emit_int_to_double_node(c, arena, node->right, final_val, zc_node_is_f32(c, node));
                final_val = cvt_t;
                c->expr.is_float = 1;
            }
            if (c->expr.is_float) {
                if (p_size == 4) ir_emit_vstoress(c, (uint32_t)ptr_temp, (uint32_t)final_val);
                else ir_emit_vstoresd(c, (uint32_t)ptr_temp, (uint32_t)final_val);
                c->expr.is_float = 1;
            } else if (target_ti && type_is_vector(target_ti)) {
                /* Vector target: the RHS is in address form (binop temp,
                 * compound literal, local decay, call result); copy the
                 * 8-byte chunk(s) through the address. */
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->expr.is_float = 0;
            } else if (p_size <= 8 && !is_compound &&
                       target_ti && (target_ti->kind == TYPE_KIND_STRUCT || target_ti->kind == TYPE_KIND_UNION) &&
                       ast_expr_is_struct_addr(c, arena, node->right)) {
                /* Struct member RHS (`*tp = q->d`, d <= 8B) lowers to the
                 * member's address - copy through it, don't store the
                 * pointer value. */
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->expr.is_float = 0;
            } else if (!is_compound && zc_struct32_multiword(c, target_ti, p_size)) {
                /* Sprint 442: 5-8B struct store on 32-bit moves both words. */
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->expr.is_float = 0;
            } else if (p_size <= 8) {
                /* A _Bool store writes the normalized 0/1 byte, not the
                 * source's low byte (C99 6.3.1.2). */
                if (target_ti && target_ti->kind == TYPE_KIND_BOOL) lower_bool_normalize(c, final_val);
                if (p_size == 1) ir_emit_store_byte(c, final_val, ptr_temp);
                else if (p_size == 2) ir_emit_store_16(c, final_val, ptr_temp);
                else if (p_size == 4) ir_emit_store_32(c, final_val, ptr_temp);
                else ir_emit_store_64(c, final_val, ptr_temp);
                c->expr.is_float = 0;
            } else if (p_size > 8 && !is_compound) {
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->expr.is_float = 0;
                /* The assignment expression's value is its destination:
                 * report the pointee's address (chained `*p = *q = r` etc.
                 * copy from there). */
                final_val = ptr_temp;
            }
            if (!c->expr.is_float) {
                lower_extend_narrow(c, final_val, target_ti);
            }
            if (!is_compound && target_ti &&
                (target_ti->kind == TYPE_KIND_STRUCT || target_ti->kind == TYPE_KIND_UNION))
                final_val = zc_assign_record_result(c, arena, node, ptr_temp, p_size, right_temp);
            { *res = final_val; return true; }
        }

    return false;
}
