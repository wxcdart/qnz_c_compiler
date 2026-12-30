#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 378/379: member and bitfield assignment, split out of lower_expr_assign. Returns true when it lowered the assignment. */

bool zc_assign_member_store(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int right_is_64, int right_unsigned, int *res) {
    int right_temp = *right_temp_p;
    int right_is_float = *right_is_float_p;
    ZeroCCASTNode *rhs_node0 = (node->right != AST_NULL)
        ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rhs_ti = rhs_node0 ? ast_node_get_typeinfo(c, rhs_node0) : NULL;

        if (left_node && left_node->tag == NODE_MEMBER) {
            /* C11 6.5.16.1: the RHS of an assignment is converted to the
             * lvalue's type.  A float/double member with an integer RHS
             * must be converted BEFORE the store - a raw integer store
             * writes the integer bit pattern into the IEEE-754 slot
             * (c-torture pr47538: `x->a = y->a` style `y.a = 10`). */
            {
                TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
                if (!is_compound && !c->expr.is_float &&
                    lhs_ti && type_is_floating(lhs_ti)) {
                    int cvt_t = zc_alloc_temp(c);
                    cvt_t = zc_emit_int_to_double_node(c, arena, node->right, right_temp, zc_node_is_f32(c, node));
                    right_temp = cvt_t;
                    c->expr.is_float = 1;
                    right_is_float = 1;
                }
                /* A _Bool member stores the normalized 0/1, never the raw
                 * value (C99 6.3.1.2). Bit-field members convert in the
                 * bitfield funnel (bf_update_member); a complex RHS is
                 * converted by the complex assign path before it reaches
                 * here with a scalar temp. */
                if (!is_compound && lhs_ti && lhs_ti->kind == TYPE_KIND_BOOL &&
                    !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
                    if (c->expr.is_float) {
                        right_temp = lower_bool_from_double(c, right_temp);
                        c->expr.is_float = 0;
                        right_is_float = 0;
                    } else {
                        lower_bool_normalize(c, right_temp);
                    }
                }
            }
            /* Struct member assignment: traverse chain of member accesses */
            int32_t member_offset = 0;
            ZeroCCASTNode *curr = left_node;
            ZeroCCASTNode *innermost = left_node;
            int chain_depth = 0;
            ASTRef base_ref = node->left;
            while (curr && curr->tag == NODE_MEMBER) {
                member_offset += (int32_t)curr->aux.alt;
                chain_depth++;
                innermost = curr;
                base_ref = curr->left;
                curr = zero_cc_ast_get(arena, curr->left);
            }
            ZeroCCASTNode *base_node = curr;
            /* The member node directly above the base decides whether the
             * base is a pointer (->) or a struct object (.). */
            bool base_is_ptr = (innermost && (innermost->flags & NODE_MEMBER_IS_ARROW)) != 0;
            if (base_is_ptr && zc_is_array_base(c, arena, innermost, base_node)) base_is_ptr = false;
            int32_t base_stack_offset = 0;

            /* Multi-segment chains (o.p->v = x): compute the address
             * generically - the flat paths below cannot dereference
             * intermediate pointer members (C5). */
            if (chain_depth >= 2) {
                int addr = lower_member_chain_addr(c, arena, left_node);
                if (addr == TEMP_NONE) { *res = TEMP_NONE; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                    { *res = assign_member_bitfield(c, arena, node, left_node, addr, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                size_t m_size = 4;
                TypeInfo *member_ti = ast_node_get_typeinfo(c, left_node);
                if (member_ti) m_size = type_size(member_ti);
                bool is_flt = (member_ti && type_is_floating(member_ti)) || c->expr.is_float;
                if (is_compound) {
                    if (right_is_float && zc_is_int_fp_compound(node->aux.op, member_ti)) {
                        member_apply_compound(c, arena, node, node->aux.op, addr, &right_temp,
                                              m_size, false, right_is_float, member_ti);
                        right_is_float = 0;
                    } else if (is_flt) {
                        int lhs_val = zc_alloc_temp(c);
                        if (m_size == 4) ir_emit_vloadss(c, (uint32_t)lhs_val, (uint32_t)addr);
                        else ir_emit_vloadsd(c, (uint32_t)lhs_val, (uint32_t)addr);
                        int float_rhs = right_temp;
                        if (!c->expr.is_float) {
                            float_rhs = zc_alloc_temp(c);
                            float_rhs = zc_emit_int_to_double_node(c, arena, node->right, right_temp, zc_node_is_f32(c, node));
                        }
                        int op_res = zc_alloc_temp(c);
                        switch (node->aux.op) {
                            case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
                            case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
                            case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
                            case TK_DIV_ASSIGN: ir_emit_fdiv(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
                            default: op_res = float_rhs; break;
                        }
                        right_temp = op_res;
                        c->expr.is_float = 1;
                    } else {
                        int curr_val = zc_alloc_temp(c);
                        if (m_size == 1) ir_emit_load_byte(c, curr_val, addr);
                        else if (m_size == 2) ir_emit_load_16(c, curr_val, addr);
                        else if (m_size == 4) ir_emit_load_32(c, curr_val, addr);
                        else ir_emit_deref(c, curr_val, addr);
                        lower_extend_narrow(c, curr_val, member_ti);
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
                bool m_rhs_struct_addr = (m_size <= 8 && member_ti &&
                    (((member_ti->kind == TYPE_KIND_STRUCT || member_ti->kind == TYPE_KIND_UNION) &&
                      ast_expr_is_struct_addr(c, arena, node->right)) ||
                     (type_is_vector(member_ti) &&
                      ast_expr_is_vector_addr(c, arena, node->right))));
                if ((m_size > 8 || m_rhs_struct_addr || zc_struct32_multiword(c, member_ti, m_size)) && !is_compound) {
                    zero_cc_emit_struct_copy_to_addr(c, arena, addr, m_size, node->right, right_temp);
                    c->expr.is_float = 0;
                    { *res = zc_assign_record_result(c, arena, node, addr, m_size, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (c->expr.is_float) {
                    if (m_size == 4) ir_emit_vstoress(c, addr, (uint32_t)right_temp);
                    else ir_emit_vstoresd(c, addr, (uint32_t)right_temp);
                    c->expr.is_float = 1;
                } else {
                    if (m_size == 1) ir_emit_store_byte(c, right_temp, addr);
                    else if (m_size == 2) ir_emit_store_16(c, right_temp, addr);
                    else if (m_size == 4) ir_emit_store_32(c, right_temp, addr);
                    else ir_emit_store_64(c, right_temp, addr);
                    c->expr.is_float = 0;
                }
                { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
            }

            // Find the base variable's stack offset if it's a local identifier
            if (base_node && base_node->tag == NODE_IDENT) {
                ZeroCCSym *sym = zero_cc_find_local(c, base_node->s.str);
                ZeroCCGlobalVar *ggv = sym ? NULL : find_global_var(c, base_node->s.str);
                if (ggv) {
                    /* Global struct/union or pointer base: `g.member = val` or `p->member = val`. */
                    int gaddr = zc_alloc_temp(c);
                    ir_emit_global_addr(c, gaddr, ggv);
                    if (base_is_ptr) {
                        int ptr_temp = zc_alloc_temp(c);
                        ir_emit_deref(c, ptr_temp, gaddr);
                        gaddr = ptr_temp;
                    }
                    int addr_temp = gaddr;
                    if (member_offset != 0) {
                        int off_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_temp, member_offset);
                        addr_temp = zc_alloc_temp(c);
                        ir_emit_add(c, addr_temp, gaddr, off_temp);
                    }
                    if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                        { *res = assign_member_bitfield(c, arena, node, left_node, addr_temp, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    size_t m_size = 4;
                    TypeInfo *member_ti = ast_node_get_typeinfo(c, left_node);
                    if (member_ti) m_size = type_size(member_ti);
                    if (is_compound) {
                        if (member_ti && type_is_vector(member_ti)) {
                            /* Vector member compound (u.v += w / u.v += 2): per-lane in-place op;
                             * the RHS is either a vector in address form (per-lane amount) or a
                             * scalar broadcast to every lane. */
                            ZeroCCASTNode *rhs_n = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                            TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                            bool rhs_v = !!(rhs_t && type_is_vector(rhs_t));
                            ZeroCCType vel;
                            memset(&vel, 0, sizeof(vel));
                            const TypeInfo *el = member_ti->details.array.base;
                            if (el) {
                                vel.size = type_size(el);
                                if (el->kind == TYPE_KIND_FLOAT) vel.tag = TYPE_FLOAT;
                                else if (el->kind == TYPE_KIND_DOUBLE) vel.tag = TYPE_DOUBLE;
                                else if (el->kind == TYPE_KIND_INT || el->kind == TYPE_KIND_LONG ||
                                         el->kind == TYPE_KIND_SHORT || el->kind == TYPE_KIND_CHAR)
                                    vel.tag = (el->modifiers & TYPE_MOD_UNSIGNED) ? TYPE_UINT32 : TYPE_INT32;
                                else vel.tag = TYPE_INT64;
                            }
                            zc_emit_vector_compound_inplace(c, addr_temp, m_size, &vel, node->aux.op,
                                                            right_temp, rhs_v, c->expr.is_float);
                            c->expr.is_float = 0;
                            { *res = addr_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                        }
                        member_apply_compound(c, arena, node, node->aux.op, addr_temp, &right_temp,
                                               m_size,
                                               member_ti && type_is_floating(member_ti), right_is_float, member_ti);
                        right_is_float = c->expr.is_float;
                    }
                    bool m_rhs_struct_addr = (m_size <= 8 && member_ti &&
                        (((member_ti->kind == TYPE_KIND_STRUCT || member_ti->kind == TYPE_KIND_UNION) &&
                          ast_expr_is_struct_addr(c, arena, node->right)) ||
                         (type_is_vector(member_ti) &&
                          ast_expr_is_vector_addr(c, arena, node->right))));
                    if ((m_size > 8 || m_rhs_struct_addr || zc_struct32_multiword(c, member_ti, m_size)) && !is_compound) {
                        zero_cc_emit_struct_copy_to_addr(c, arena, addr_temp, m_size, node->right, right_temp);
                        c->expr.is_float = 0;
                        { *res = zc_assign_record_result(c, arena, node, addr_temp, m_size, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    if (right_is_float || c->expr.is_float) {
                        if (m_size == 4) {
                            ir_emit_vstoress(c, addr_temp, (uint32_t)right_temp);
                        } else {
                            ir_emit_vstoresd(c, addr_temp, (uint32_t)right_temp);
                        }
                        c->expr.is_float = 1;
                    } else {
                        if (m_size == 1) {
                            ir_emit_store_byte(c, right_temp, addr_temp);
                        } else if (m_size == 2) {
                            ir_emit_store_16(c, right_temp, addr_temp);
                        } else if (m_size == 4) {
                            ir_emit_store_32(c, right_temp, addr_temp);
                        } else {
                            ir_emit_store_64(c, right_temp, addr_temp);
                        }
                        c->expr.is_float = 0;
                    }
                    lower_extend_narrow(c, right_temp, member_ti);
                    { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (!sym) {
                    /* Generic base not in the local or global-var tables (e.g. an
                     * extern object registered only in the function table):
                     * resolve the base address via the lvalue resolver (same
                     * fallback the read path uses, which also hits the function
                     * table for extern objects), then store.
                     * (c-torture 20000606-1: `extern struct S bar; bar.a = 0;`.)
                     * This path was previously a hard error. */
                    int gen_base = zero_cc_lower_lvalue_addr(c, arena, base_ref);
                    if (gen_base == TEMP_NONE) gen_base = lower_expr(c, arena, base_ref);
                    if (base_is_ptr && gen_base != TEMP_NONE) {
                        int gptr = zc_alloc_temp(c);
                        ir_emit_deref(c, gptr, gen_base);
                        gen_base = gptr;
                    }
                    if (gen_base == TEMP_NONE) {
                        diag_report_error_at_token(c, "undefined local variable '%s' in struct assignment", base_node->s.str);
                        { *res = TEMP_NONE; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    int gen_addr = gen_base;
                    if (member_offset != 0) {
                        int goff = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, goff, member_offset);
                        gen_addr = zc_alloc_temp(c);
                        ir_emit_add(c, gen_addr, gen_base, goff);
                    }
                    if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                        { *res = assign_member_bitfield(c, arena, node, left_node, gen_addr, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    size_t gm_size = 4;
                    TypeInfo *gm_ti = ast_node_get_typeinfo(c, left_node);
                    if (gm_ti) gm_size = type_size(gm_ti);
                    if (is_compound) {
                        if (gm_ti && type_is_vector(gm_ti)) {
                            ZeroCCASTNode *rhs_n = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                            TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                            bool rhs_v = !!(rhs_t && type_is_vector(rhs_t));
                            ZeroCCType vel;
                            memset(&vel, 0, sizeof(vel));
                            const TypeInfo *el = gm_ti->details.array.base;
                            if (el) {
                                vel.size = type_size(el);
                                if (el->kind == TYPE_KIND_FLOAT) vel.tag = TYPE_FLOAT;
                                else if (el->kind == TYPE_KIND_DOUBLE) vel.tag = TYPE_DOUBLE;
                                else if (el->kind == TYPE_KIND_INT || el->kind == TYPE_KIND_LONG ||
                                         el->kind == TYPE_KIND_SHORT || el->kind == TYPE_KIND_CHAR)
                                    vel.tag = (el->modifiers & TYPE_MOD_UNSIGNED) ? TYPE_UINT32 : TYPE_INT32;
                                else vel.tag = TYPE_INT64;
                            }
                            zc_emit_vector_compound_inplace(c, gen_addr, gm_size, &vel, node->aux.op,
                                                            right_temp, rhs_v, c->expr.is_float);
                            c->expr.is_float = 0;
                            { *res = gen_addr; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                        }
                        member_apply_compound(c, arena, node, node->aux.op, gen_addr, &right_temp,
                                               gm_size,
                                               gm_ti && type_is_floating(gm_ti), right_is_float, gm_ti);
                        right_is_float = c->expr.is_float;
                    }
                    bool gm_rhs_struct_addr = (gm_size <= 8 && gm_ti &&
                        (((gm_ti->kind == TYPE_KIND_STRUCT || gm_ti->kind == TYPE_KIND_UNION) &&
                          ast_expr_is_struct_addr(c, arena, node->right)) ||
                         (type_is_vector(gm_ti) &&
                          ast_expr_is_vector_addr(c, arena, node->right))));
                    if ((gm_size > 8 || gm_rhs_struct_addr || zc_struct32_multiword(c, gm_ti, gm_size)) && !is_compound) {
                        zero_cc_emit_struct_copy_to_addr(c, arena, gen_addr, gm_size, node->right, right_temp);
                        c->expr.is_float = 0;
                        { *res = zc_assign_record_result(c, arena, node, gen_addr, gm_size, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    if (right_is_float || c->expr.is_float) {
                        if (gm_size == 4) ir_emit_vstoress(c, gen_addr, (uint32_t)right_temp);
                        else ir_emit_vstoresd(c, gen_addr, (uint32_t)right_temp);
                        c->expr.is_float = 1;
                    } else {
                        if (gm_size == 1) ir_emit_store_byte(c, right_temp, gen_addr);
                        else if (gm_size == 2) ir_emit_store_16(c, right_temp, gen_addr);
                        else if (gm_size == 4) ir_emit_store_32(c, right_temp, gen_addr);
                        else ir_emit_store_64(c, right_temp, gen_addr);
                        c->expr.is_float = 0;
                    }
                    lower_extend_narrow(c, right_temp, gm_ti);
                    { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                /* GNU VLA struct local/param: the frame slot holds the
                 * runtime-allocated object POINTER (OP_VLA_ALLOC), so member
                 * stores must go through the pointer path (pointer-relative
                 * addressing) - a frame-relative store would clobber the
                 * saved pointer with member data. */
                if (sym->is_vla_struct) base_is_ptr = true;
                /* Sprint 579: captured aggregate mirror slot holds the
                 * enclosing object address - store through it. */
                if (sym->is_capture_mirror && !base_is_ptr) base_is_ptr = true;
                /* Sprint 780: an address-taken static local lives in the
                 * data section (zc_sym_addr); a frame-relative member
                 * store split the object from &member / struct copies. */
                if (zc_sym_uses_data_section(sym) && !base_is_ptr) base_is_ptr = true;
                if (sym->is_sroa && !base_is_ptr) {
                    int m_idx = -1;
                    if (innermost && innermost->member_name) {
                        for (size_t m = 0; m < sym->type.member_count; m++) {
                            if (strcmp(innermost->member_name, sym->type.members[m].name) == 0) {
                                m_idx = (int)m;
                                break;
                            }
                        }
                    }
                    if (m_idx < 0) {
                        for (size_t m = 0; m < sym->type.member_count; m++) {
                            if (sym->type.members[m].offset == (size_t)member_offset) {
                                m_idx = (int)m;
                                break;
                            }
                        }
                    }
                    if (m_idx >= 0 && m_idx < 16) {
                        int32_t slot_off = -sym->sroa_offsets[m_idx];
                        if (is_compound) {
                            TypeInfo *mc_ti = ast_node_get_typeinfo(c, left_node);
                            bool is_flt = (mc_ti && type_is_floating(mc_ti)) || c->expr.is_float;
                            int curr_val = zc_alloc_temp(c);
                            if (right_is_float && zc_is_int_fp_compound(node->aux.op, mc_ti)) {
                                ir_emit_load(c, curr_val, BE(c)->fp_reg, slot_off);
                                right_temp = zc_emit_int_fp_compound(c, arena, node, node->aux.op,
                                                                    curr_val, right_temp, mc_ti);
                                right_is_float = 0;
                            } else if (is_flt) {
                                ir_emit_fload(c, (uint32_t)curr_val, TEMP_NONE, slot_off);
                                int float_rhs = right_temp;
                                if (!c->expr.is_float) {
                                    float_rhs = zc_alloc_temp(c);
                                    float_rhs = zc_emit_int_to_double_node(c, arena, node->right, right_temp, zc_node_is_f32(c, node));
                                }
                                int op_res = zc_alloc_temp(c);
                                switch (node->aux.op) {
                                    case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)op_res, (uint32_t)curr_val, (uint32_t)float_rhs); break;
                                    case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)op_res, (uint32_t)curr_val, (uint32_t)float_rhs); break;
                                    case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)op_res, (uint32_t)curr_val, (uint32_t)float_rhs); break;
                                    case TK_DIV_ASSIGN: ir_emit_fdiv(c, (uint32_t)op_res, (uint32_t)curr_val, (uint32_t)float_rhs); break;
                                    default: op_res = float_rhs; break;
                                }
                                right_temp = op_res;
                                c->expr.is_float = 1;
                            } else {
                                ir_emit_load(c, curr_val, BE(c)->fp_reg, slot_off);
                                lower_extend_narrow(c, curr_val, mc_ti);
                                int op_res = zc_alloc_temp(c);
                                switch (node->aux.op) {
                                    case TK_ADD_ASSIGN: ir_emit_add(c, op_res, curr_val, right_temp); break;
                                    case TK_SUB_ASSIGN: ir_emit_sub(c, op_res, curr_val, right_temp); break;
                                    case TK_MUL_ASSIGN: ir_emit_mul(c, op_res, curr_val, right_temp); break;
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
                        if (right_is_float || c->expr.is_float) {
                            ir_emit_fstore(c, (uint32_t)right_temp, TEMP_NONE, slot_off);
                            c->expr.is_float = 1;
                        } else {
                            ir_emit_store(c, right_temp, BE(c)->fp_reg, slot_off);
                            c->expr.is_float = 0;
                        }
                        { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                }
                if (base_is_ptr) {
                    /* p->member = val: store through the pointer */
                    int ptr_temp = zc_alloc_temp(c);
                    if ((sym->is_capture_mirror || zc_sym_uses_data_section(sym)) && sym->type.tag != TYPE_PTR)
                        ptr_temp = zc_sym_addr(c, sym, 0);
                    else
                        ir_emit_load(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                    int addr_temp = ptr_temp;
                    /* Sprint 1440: a member after a VLA member sits at
                     * a runtime offset; the static member_offset is the
                     * 2-element placeholder layout (the read and lvalue
                     * paths already use the dynamic re-layout). */
                    int dyn_off_temp = TEMP_NONE;
                    if (sym->is_vla_struct && innermost && innermost->member_name) {
                        const ZeroCCType *st = zc_find_vla_struct(&sym->type);
                        if (!st && sym->type.struct_name[0])
                            st = zero_cc_find_struct(c, sym->type.struct_name);
                        if (st) {
                            ASTRef off_ast = zc_vla_struct_member_offset_ast(
                                arena, (ZeroCCASTArena *)c->tu_ast_arena, st,
                                st->struct_name, innermost->member_name);
                            if (off_ast != AST_NULL)
                                dyn_off_temp = lower_expr(c, arena, off_ast);
                        }
                    }
                    if (dyn_off_temp != TEMP_NONE) {
                        addr_temp = zc_alloc_temp(c);
                        ir_emit_add(c, addr_temp, ptr_temp, dyn_off_temp);
                    } else if (member_offset != 0) {
                        int off_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_temp, member_offset);
                        addr_temp = zc_alloc_temp(c);
                        ir_emit_add(c, addr_temp, ptr_temp, off_temp);
                    }
                    if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                        { *res = assign_member_bitfield(c, arena, node, left_node, addr_temp, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    size_t m_size = 4;
                    TypeInfo *member_ti = ast_node_get_typeinfo(c, left_node);
                    if (member_ti) m_size = type_size(member_ti);
                    if (is_compound) {
                        if (member_ti && type_is_vector(member_ti)) {
                            /* Vector member compound (u.v += w / u.v += 2): per-lane in-place op;
                             * the RHS is either a vector in address form (per-lane amount) or a
                             * scalar broadcast to every lane. */
                            ZeroCCASTNode *rhs_n = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                            TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                            bool rhs_v = !!(rhs_t && type_is_vector(rhs_t));
                            ZeroCCType vel;
                            memset(&vel, 0, sizeof(vel));
                            const TypeInfo *el = member_ti->details.array.base;
                            if (el) {
                                vel.size = type_size(el);
                                if (el->kind == TYPE_KIND_FLOAT) vel.tag = TYPE_FLOAT;
                                else if (el->kind == TYPE_KIND_DOUBLE) vel.tag = TYPE_DOUBLE;
                                else if (el->kind == TYPE_KIND_INT || el->kind == TYPE_KIND_LONG ||
                                         el->kind == TYPE_KIND_SHORT || el->kind == TYPE_KIND_CHAR)
                                    vel.tag = (el->modifiers & TYPE_MOD_UNSIGNED) ? TYPE_UINT32 : TYPE_INT32;
                                else vel.tag = TYPE_INT64;
                            }
                            zc_emit_vector_compound_inplace(c, addr_temp, m_size, &vel, node->aux.op,
                                                            right_temp, rhs_v, c->expr.is_float);
                            c->expr.is_float = 0;
                            { *res = addr_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                        }
                        member_apply_compound(c, arena, node, node->aux.op, addr_temp, &right_temp,
                                               m_size,
                                               member_ti && type_is_floating(member_ti), right_is_float, member_ti);
                        right_is_float = c->expr.is_float;
                    }
                    bool m_rhs_struct_addr = (m_size <= 8 && member_ti &&
                        (((member_ti->kind == TYPE_KIND_STRUCT || member_ti->kind == TYPE_KIND_UNION) &&
                          ast_expr_is_struct_addr(c, arena, node->right)) ||
                         (type_is_vector(member_ti) &&
                          ast_expr_is_vector_addr(c, arena, node->right))));
                    if ((m_size > 8 || m_rhs_struct_addr || zc_struct32_multiword(c, member_ti, m_size)) && !is_compound) {
                        zero_cc_emit_struct_copy_to_addr(c, arena, addr_temp, m_size, node->right, right_temp);
                        c->expr.is_float = 0;
                        { *res = zc_assign_record_result(c, arena, node, addr_temp, m_size, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    if (right_is_float || c->expr.is_float) {
                        if (m_size == 4) {
                            ir_emit_vstoress(c, addr_temp, (uint32_t)right_temp);
                        } else {
                            ir_emit_vstoresd(c, addr_temp, (uint32_t)right_temp);
                        }
                        c->expr.is_float = 1;
                    } else {
                        if (m_size == 1) {
                            ir_emit_store_byte(c, right_temp, addr_temp);
                        } else if (m_size == 2) {
                            ir_emit_store_16(c, right_temp, addr_temp);
                        } else if (m_size == 4) {
                            ir_emit_store_32(c, right_temp, addr_temp);
                        } else {
                            ir_emit_store_64(c, right_temp, addr_temp);
                        }
                        c->expr.is_float = 0;
                    }
                    { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if ((sym->is_const || sym->type.is_const)) {
                    diag_report_error_at_token(c, "cannot assign to member of const-qualified struct '%s'", base_node->s.str);
                    { *res = TEMP_NONE; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                TypeInfo *member_ti = ast_node_get_typeinfo(c, left_node);
                if (member_ti && (member_ti->modifiers & TYPE_MOD_CONST)) {
                    diag_report_error_at_token(c, "cannot assign to const-qualified member");
                    { *res = TEMP_NONE; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                for (size_t m_i = 0; m_i < sym->type.member_count; m_i++) {
                    /* Sprint 978: bitfields share a unit offset; match
                     * by name too or a const bitfield poisons siblings. */
                    if (sym->type.members[m_i].offset == (size_t)member_offset &&
                        (!innermost || !innermost->member_name || !sym->type.members[m_i].name ||
                         strcmp(sym->type.members[m_i].name, innermost->member_name) == 0)) {
                        if (sym->type.members[m_i].is_const) {
                            diag_report_error_at_token(c, "cannot assign to const-qualified member '%s'", sym->type.members[m_i].name);
                            { *res = TEMP_NONE; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                        }
                        break;
                    }
                }
                base_stack_offset = -sym->stack_offset;
            } else if (base_node && base_node->tag == NODE_COMPOUND_LIT) {
                (void)lower_expr(c, arena, base_ref);
                ZeroCCSym *sym = lowering_local_sym(c, base_node, base_node->s.str); /* index-based: name lookup misses post-bound __clit syms */
                if (sym) {
                    base_stack_offset = -sym->stack_offset;
                }
            } else {
                /* General base expression evaluating to struct pointer/address (e.g. p[i][j]) */
                int base_ptr = TEMP_NONE;
    if (!base_is_ptr) {
        base_ptr = zero_cc_lower_lvalue_addr(c, arena, base_ref);
    }
    if (base_ptr == TEMP_NONE) {
        base_ptr = lower_expr(c, arena, base_ref);
    }
                int addr_temp = base_ptr;
                if (member_offset != 0) {
                    int off_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off_temp, member_offset);
                    addr_temp = zc_alloc_temp(c);
                    ir_emit_add(c, addr_temp, base_ptr, off_temp);
                }
                size_t m_size = 4;
                TypeInfo *member_ti = ast_node_get_typeinfo(c, left_node);
                if (member_ti) m_size = type_size(member_ti);
                if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                    { *res = assign_member_bitfield(c, arena, node, left_node, addr_temp, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (is_compound) {
                    if (member_ti && type_is_vector(member_ti)) {
                        /* Vector member compound (u.v += w / u.v += 2): per-lane in-place op;
                         * the RHS is either a vector in address form (per-lane amount) or a
                         * scalar broadcast to every lane. */
                        ZeroCCASTNode *rhs_n = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                        TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                        bool rhs_v = !!(rhs_t && type_is_vector(rhs_t));
                        ZeroCCType vel;
                        memset(&vel, 0, sizeof(vel));
                        const TypeInfo *el = member_ti->details.array.base;
                        if (el) {
                            vel.size = type_size(el);
                            if (el->kind == TYPE_KIND_FLOAT) vel.tag = TYPE_FLOAT;
                            else if (el->kind == TYPE_KIND_DOUBLE) vel.tag = TYPE_DOUBLE;
                            else if (el->kind == TYPE_KIND_INT || el->kind == TYPE_KIND_LONG ||
                                     el->kind == TYPE_KIND_SHORT || el->kind == TYPE_KIND_CHAR)
                                vel.tag = (el->modifiers & TYPE_MOD_UNSIGNED) ? TYPE_UINT32 : TYPE_INT32;
                            else vel.tag = TYPE_INT64;
                        }
                        zc_emit_vector_compound_inplace(c, addr_temp, m_size, &vel, node->aux.op,
                                                        right_temp, rhs_v, c->expr.is_float);
                        c->expr.is_float = 0;
                        { *res = addr_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                    }
                    member_apply_compound(c, arena, node, node->aux.op, addr_temp, &right_temp,
                                           m_size,
                                           member_ti && type_is_floating(member_ti), right_is_float, member_ti);
                    right_is_float = c->expr.is_float;
                }
                bool m_rhs_struct_addr = (m_size <= 8 && member_ti &&
                    (((member_ti->kind == TYPE_KIND_STRUCT || member_ti->kind == TYPE_KIND_UNION) &&
                      ast_expr_is_struct_addr(c, arena, node->right)) ||
                     (type_is_vector(member_ti) &&
                      ast_expr_is_vector_addr(c, arena, node->right))));
                if ((m_size > 8 || m_rhs_struct_addr || zc_struct32_multiword(c, member_ti, m_size)) && !is_compound) {
                    zero_cc_emit_struct_copy_to_addr(c, arena, addr_temp, m_size, node->right, right_temp);
                    c->expr.is_float = 0;
                    { *res = zc_assign_record_result(c, arena, node, addr_temp, m_size, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (right_is_float || c->expr.is_float) {
                    if (m_size == 4) {
                        ir_emit_vstoress(c, addr_temp, (uint32_t)right_temp);
                    } else {
                        ir_emit_vstoresd(c, addr_temp, (uint32_t)right_temp);
                    }
                    c->expr.is_float = 1;
                } else {
                    if (m_size == 1) {
                        ir_emit_store_byte(c, right_temp, addr_temp);
                    } else if (m_size == 2) {
                        ir_emit_store_16(c, right_temp, addr_temp);
                    } else if (m_size == 4) {
                        ir_emit_store_32(c, right_temp, addr_temp);
                    } else {
                        ir_emit_store_64(c, right_temp, addr_temp);
                    }
                    c->expr.is_float = 0;
                }
                { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
            }

            int32_t total_offset = base_stack_offset + member_offset;

            if (left_node->flags & NODE_MEMBER_IS_BITFIELD) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, total_offset);
                { *res = assign_member_bitfield(c, arena, node, left_node, addr_temp, right_temp, right_is_128, right_is_64, right_unsigned, right_is_float, rhs_ti); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
            }

            /* Compound assignment on a plain (non-bitfield) single-segment
             * member: load the current member value width-correct, apply
             * the op, then the store below writes the combined result.
             * (C7 - previously only the RHS was stored, so `s.w += 5`
             * stored 5.) */
            if (is_compound) {
                int mc_addr = zc_alloc_temp(c);
                ir_emit_lea(c, mc_addr, TEMP_NONE, total_offset);
                TypeInfo *mc_ti = ast_node_get_typeinfo(c, left_node);
                size_t mc_size = mc_ti ? type_size(mc_ti) : 4;
                if (mc_ti && type_is_vector(mc_ti)) {
                    /* Vector member compound (u.v += w / u.v += 2): per-lane in-place op;
                     * the RHS is either a vector in address form (per-lane amount) or a
                     * scalar broadcast to every lane. */
                    ZeroCCASTNode *rhs_n = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
                    TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                    bool rhs_v = !!(rhs_t && type_is_vector(rhs_t));
                    ZeroCCType vel;
                    memset(&vel, 0, sizeof(vel));
                    const TypeInfo *el = mc_ti->details.array.base;
                    if (el) {
                        vel.size = type_size(el);
                        if (el->kind == TYPE_KIND_FLOAT) vel.tag = TYPE_FLOAT;
                        else if (el->kind == TYPE_KIND_DOUBLE) vel.tag = TYPE_DOUBLE;
                        else if (el->kind == TYPE_KIND_INT || el->kind == TYPE_KIND_LONG ||
                                 el->kind == TYPE_KIND_SHORT || el->kind == TYPE_KIND_CHAR)
                            vel.tag = (el->modifiers & TYPE_MOD_UNSIGNED) ? TYPE_UINT32 : TYPE_INT32;
                        else vel.tag = TYPE_INT64;
                    }
                    zc_emit_vector_compound_inplace(c, mc_addr, mc_size, &vel, node->aux.op,
                                                    right_temp, rhs_v, c->expr.is_float);
                    c->expr.is_float = 0;
                    { *res = mc_addr; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                member_apply_compound(c, arena, node, node->aux.op, mc_addr, &right_temp, mc_size,
                                       mc_ti && type_is_floating(mc_ti), right_is_float, mc_ti);
                right_is_float = c->expr.is_float;
            }

            if (right_is_float || c->expr.is_float) {
                /* Float value: store via IR. A 4-byte float member must
                 * use the width-correct VSTORESS - the 8-byte FSTORE
                 * writes the raw double bits and clobbers the bytes
                 * following the member (adjacent-member destruction). */
                size_t m_size_f = 4;
                TypeInfo *member_ti_f = ast_node_get_typeinfo(c, left_node);
                if (member_ti_f) m_size_f = type_size(member_ti_f);
                if (m_size_f == 4) {
                    int a4 = zc_alloc_temp(c);
                    ir_emit_lea(c, a4, TEMP_NONE, total_offset);
                    ir_emit_vstoress(c, (uint32_t)a4, (uint32_t)right_temp);
                } else {
                    ir_emit_fstore(c, (uint32_t)right_temp, TEMP_NONE, total_offset); /* TEMP_NONE = frame-pointer base */
                }
                c->expr.is_float = 1;
                { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
            } else {
                /* Integer/pointer value in GPR - width-correct store
                 * (a 64-bit store into a 1/2/4-byte member clobbers the
                 * adjacent member). */
                TypeInfo *mc_ti2 = ast_node_get_typeinfo(c, left_node);
                size_t mc_size2 = mc_ti2 ? type_size(mc_ti2) : 8;
                int mc_addr2 = zc_alloc_temp(c);
                ir_emit_lea(c, mc_addr2, TEMP_NONE, total_offset);
                bool mc_rhs_struct_addr = (mc_size2 <= 8 && mc_ti2 &&
                    (((mc_ti2->kind == TYPE_KIND_STRUCT || mc_ti2->kind == TYPE_KIND_UNION) &&
                      ast_expr_is_struct_addr(c, arena, node->right)) ||
                     (type_is_vector(mc_ti2) &&
                      ast_expr_is_vector_addr(c, arena, node->right))));
                if ((mc_size2 > 8 || mc_rhs_struct_addr ||
                     zc_struct32_multiword(c, mc_ti2, mc_size2)) && !is_compound) {
                    zero_cc_emit_struct_copy_to_addr(c, arena, mc_addr2, mc_size2, node->right, right_temp);
                    c->expr.is_float = 0;
                    { *res = zc_assign_record_result(c, arena, node, mc_addr2, mc_size2, right_temp); *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
                }
                if (mc_size2 == 1) ir_emit_store_byte(c, (uint32_t)right_temp, (uint32_t)mc_addr2);
                else if (mc_size2 == 2) ir_emit_store_16(c, (uint32_t)right_temp, (uint32_t)mc_addr2);
                else if (mc_size2 == 4) ir_emit_store_32(c, (uint32_t)right_temp, (uint32_t)mc_addr2);
                else ir_emit_store_64(c, (uint32_t)right_temp, (uint32_t)mc_addr2);
                c->expr.is_float = 0;
                lower_extend_narrow(c, right_temp, mc_ti2);
                { *res = right_temp; *right_temp_p = right_temp; *right_is_float_p = right_is_float; return true; }
            }
        }
    *right_temp_p = right_temp;
    *right_is_float_p = right_is_float;
    return false;
}
