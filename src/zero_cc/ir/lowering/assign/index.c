#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 378/379: array index assignment, split out of lower_expr_assign. Returns true when it lowered the assignment. */

bool zc_assign_index_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res) {
    int right_temp = *right_temp_p;
    int right_is_float = *right_is_float_p;

        if (left_node && left_node->tag == NODE_INDEX) {
            /* Array element assignment: arr[idx] = expr or arr[idx] op= expr */
            int array_temp = lower_expr(c, arena, left_node->left);
            int index_temp = lower_expr(c, arena, left_node->right);

            size_t elem_size = 4;
            TypeInfo *elem_ti = ast_node_get_typeinfo(c, left_node);
            if (elem_ti) {
                elem_size = type_size(elem_ti);
            } else {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, left_node->left);
                if (ln && ln->tag == NODE_IDENT) {
                    const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                    if (zt && zt->base && zt->base->size > 0) {
                        elem_size = zt->base->size;
                    }
                } else if (ln && ln->tag == NODE_COMPOUND_LIT) {
                    ZeroCCSym *sym = lowering_local_sym(c, ln, ln->s.str); /* index-based: name lookup misses post-bound __clit syms */
                    if (sym && sym->type.base && sym->type.base->size > 0) {
                        elem_size = sym->type.base->size;
                    }
                }
            }
            if (elem_size == 0) elem_size = 4;

            ZeroCCSym *vla_2d_sym = NULL;
            {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, left_node->left);
                if (ln && ln->tag == NODE_IDENT) {
                    ZeroCCSym *ls = zero_cc_find_local(c, ln->s.str);
                    if (ls && ls->is_vla && ls->type.base && ls->type.base->tag == TYPE_ARRAY && ls->type.base->is_vla) {
                        vla_2d_sym = ls;
                    }
                }
            }

            int scaled_index;
            if (vla_2d_sym) {
                int stride_temp = zc_alloc_temp(c);
                ir_emit_load(c, stride_temp, BE(c)->fp_reg, -(vla_2d_sym->stack_offset - 16));
                scaled_index = zc_alloc_temp(c);
                ir_emit_mul(c, scaled_index, index_temp, stride_temp);
            } else if (elem_size == 1) {
                scaled_index = index_temp;
            } else if (elem_size == 2 || elem_size == 4 || elem_size == 8) {
                int shift = (elem_size == 2) ? 1 : ((elem_size == 4) ? 2 : 3);
                int sh_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, sh_temp, shift);
                scaled_index = zc_alloc_temp(c);
                ir_emit_shl(c, scaled_index, index_temp, sh_temp);
            } else {
                int sz_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, sz_temp, (int32_t)elem_size);
                scaled_index = zc_alloc_temp(c);
                ir_emit_mul(c, scaled_index, index_temp, sz_temp);
            }

            int addr_temp = zc_alloc_temp(c);
            ir_emit_add(c, addr_temp, array_temp, scaled_index);

            bool mixed = is_compound && right_is_float &&
                         zc_is_narrow_mixed_compound(node->aux.op, elem_ti);

            /* float/double RHS into a non-float element: truncate to the
             * element's integer type (C99 6.3.1.3) BEFORE the compound-op
             * math or the store - the raw IEEE-754 bit pattern in the FP
             * temp is not the value (c-torture pr66233: `v[i] = (float)i;`
             * into `unsigned int v[]`). right_is_float was captured right
             * after the RHS lowered; the LHS lowering below clobbers
             * c->expr.is_float. */
            if (right_is_float && !mixed && !(elem_ti && type_is_floating(elem_ti))) {
                int it;
                if (elem_ti && elem_ti->kind == TYPE_KIND_BOOL) it = lower_bool_from_double(c, right_temp);
                else {
                    it = zc_alloc_temp(c);
                    ir_emit_cvttsd2si(c, (uint32_t)it, (uint32_t)right_temp);
                }
                if (!(elem_ti && elem_ti->kind == TYPE_KIND_BOOL) && (elem_size == 1 || elem_size == 2 || elem_size == 4)) {
                    if (elem_ti && type_is_unsigned(elem_ti)) ir_emit_zext(c, it, (int)elem_size);
                    else ir_emit_sext(c, it, (int)elem_size);
                }
                right_temp = it;
                c->expr.is_float = 0;
            }
            if (is_compound) {
                /* C11 6.5.16.1: floating-point compound on an array element
                 * (a[i] += x, a[i] *= x, ...): load the current value as a
                 * float and do the math in floating point. An integer deref +
                 * integer add operates on the raw IEEE-754 bit pattern, not
                 * the value (Sprint 126: sqlite3AtoF's dekkerMul2
                 * `x[1] += cc` miscompiled to 2x). right_temp becomes the
                 * float result and right_is_float is set so the store below
                 * uses vstore instead of re-converting. */
                if (elem_ti && type_is_floating(elem_ti)) {
                    /* C11 6.5.16.1: floating-point compound on an array element
                     * (a[i] += x, ...). Do the math in the element's native
                     * width: load the current value (vloadss/vloadsd), convert
                     * the RHS to the same width, FADD (width from temp tags -
                     * ir_emit_fadd, not the SIMD vaddss), store. Sprint 126:
                     * the old code did an integer deref + integer add on the
                     * raw IEEE-754 bits (sqlite3AtoF's dekkerMul2
                     * `x[1] += cc` miscompiled to 2x). */
                    int curr_val = zc_alloc_temp(c);
                    if (elem_size == 4) ir_emit_vloadss(c, (uint32_t)curr_val, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)curr_val, (uint32_t)addr_temp);
                    int rhs_f = right_temp;
                    ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                    const TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
                    int rhs_w = (rhs_ti && rhs_ti->kind == TYPE_KIND_FLOAT) ? 4 :
                                (rhs_ti && rhs_ti->kind == TYPE_KIND_DOUBLE) ? 8 : 0; /* 0 = int */
                    if (elem_size == 4) {
                        if (rhs_w == 8) { int t = zc_alloc_temp(c); ir_emit_cvtsd2ss(c, (uint32_t)t, (uint32_t)right_temp); rhs_f = t; }
                        else if (rhs_w == 0) rhs_f = zc_emit_int_to_fp(c, right_temp, rhs_ti, true); /* u64/jam aware; double-width FP model */
                    } else {
                        if (rhs_w == 4) { int t = zc_alloc_temp(c); ir_emit_cvtss2sd(c, (uint32_t)t, (uint32_t)right_temp); rhs_f = t; }
                        else if (rhs_w == 0) rhs_f = zc_emit_int_to_fp(c, right_temp, rhs_ti, false);
                    }
                    int op_res = zc_alloc_temp(c);
                    switch (node->aux.op) {
                        case TK_ADD_ASSIGN: ir_emit_fadd(c, op_res, curr_val, rhs_f); break;
                        case TK_SUB_ASSIGN: ir_emit_fsub(c, op_res, curr_val, rhs_f); break;
                        case TK_MUL_ASSIGN: ir_emit_fmul(c, op_res, curr_val, rhs_f); break;
                        case TK_DIV_ASSIGN: ir_emit_fdiv(c, op_res, curr_val, rhs_f); break;
                        default: ir_emit_mov_reg(c, op_res, rhs_f); break; /* bit/shift/mod invalid */
                    }
                    right_temp = op_res;
                    right_is_float = 1;
                } else {
                    int curr_val = zc_alloc_temp(c);
                    if (elem_size == 1) {
                        ir_emit_load_byte(c, curr_val, addr_temp);
                    } else if (elem_size == 2) {
                        ir_emit_load_16(c, curr_val, addr_temp);
                    } else if (elem_size == 4) {
                        ir_emit_load_32(c, curr_val, addr_temp);
                    } else {
                        ir_emit_deref(c, curr_val, addr_temp);
                    }
                    if (mixed) {
                        right_temp = zc_emit_int_fp_compound(c, arena, node, node->aux.op,
                                                            curr_val, right_temp, elem_ti);
                        right_is_float = 0;
                    } else {
                        if ((node->aux.op == TK_DIV_ASSIGN || node->aux.op == TK_MOD_ASSIGN) &&
                            elem_size < 4) lower_extend_narrow(c, curr_val, elem_ti);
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
                            default: ir_emit_mov_reg(c, op_res, right_temp); break;
                        }
                        right_temp = op_res;
                    }
                }
            }

            /* An assignment expression has the element type, not the RHS
             * pair type. Narrow a wide integer before storing and returning
             * the result; never mutate the original tagged wide temp. */
            if (!is_compound && right_is_128 && elem_ti &&
                (elem_ti->kind == TYPE_KIND_CHAR || elem_ti->kind == TYPE_KIND_SHORT ||
                 elem_ti->kind == TYPE_KIND_INT || elem_ti->kind == TYPE_KIND_LONG ||
                 elem_ti->kind == TYPE_KIND_ENUM) && elem_size <= 8) {
                int narrowed = zc_alloc_temp(c);
                ir_emit_trunc128_64(c, narrowed, right_temp);
                right_temp = narrowed;
                c->expr.is_128 = 0;
            }

            zc_emit_asan_access(c, (uint32_t)addr_temp, (uint32_t)elem_size, 1);

            bool is_elem_float = false;
            if (elem_ti && type_is_floating(elem_ti)) {
                is_elem_float = true;
            } else {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, left_node->left);
                if (ln && ln->tag == NODE_IDENT) {
                    const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                    if (zt && zt->base && (zt->base->tag == TYPE_FLOAT || zt->base->tag == TYPE_DOUBLE)) {
                        is_elem_float = true;
                    }
                }
            }

            if (is_elem_float) {
                if (!right_is_float) {
                    int flt_temp = zc_alloc_temp(c);
                    flt_temp = zc_emit_int_to_double_node(c, arena, node->right, right_temp, zc_node_is_f32(c, node));
                    right_temp = flt_temp;
                }
                if (elem_size == 4) {
                    ir_emit_vstoress(c, addr_temp, (uint32_t)right_temp);
                } else {
                    ir_emit_vstoresd(c, addr_temp, (uint32_t)right_temp);
                }
                if (elem_size == 16) {
                    /* long double element: 16-byte storage, 8-byte value -
                     * zero the top half (c-torture ieee/copysign2). */
                    int z8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, z8, 0);
                    int o8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, o8, 8);
                    int zaddr = zc_alloc_temp(c);
                    ir_emit_add(c, zaddr, addr_temp, o8);
                    ir_emit_store_64(c, (uint32_t)z8, (uint32_t)zaddr);
                }
                c->expr.is_float = 1;
            } else {
                bool is_elem_struct = (elem_ti && (elem_ti->kind == TYPE_KIND_STRUCT || elem_ti->kind == TYPE_KIND_UNION || type_is_vector(elem_ti)));
                if (!is_elem_struct) {
                    ZeroCCASTNode *ln = zero_cc_ast_get(arena, left_node->left);
                    if (ln && ln->tag == NODE_IDENT) {
                        const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                        if (zt && zt->base && (zt->base->tag == TYPE_STRUCT || zt->base->tag == TYPE_UNION || zero_cc_type_is_vector(zt->base))) {
                            is_elem_struct = true;
                        }
                    }
                }
                if (is_elem_struct && !is_compound) {
                    zero_cc_emit_struct_copy_to_addr(c, arena, addr_temp, elem_size, node->right, right_temp);
                    c->expr.is_float = 0;
                    { *res = (elem_size > 8) ? addr_temp : right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (elem_size == 1) {
                    ir_emit_store_byte(c, right_temp, addr_temp);
                } else if (elem_size == 2) {
                    ir_emit_store_16(c, right_temp, addr_temp);
                } else if (elem_size == 4) {
                    ir_emit_store_32(c, right_temp, addr_temp);
                } else {
                    ir_emit_store_64(c, right_temp, addr_temp);
                }
                c->expr.is_float = 0;
            }
            lower_extend_narrow(c, right_temp, elem_ti);
            { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
        }
    *right_temp_p = right_temp;
    *right_is_float_p = right_is_float;
    return false;
}
