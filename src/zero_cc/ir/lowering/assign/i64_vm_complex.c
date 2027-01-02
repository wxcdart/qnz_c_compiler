#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 378/379: rv32 64-bit, VM struct and complex assignments, split out of lower_expr_assign. Returns true when it lowered the assignment. */

/* Sprint 981: __real__/__imag__ part assignment needs an lvalue complex
 * operand; a ternary/call/cast operand was silently accepted and the
 * store went to a temporary copy (lost). */
static bool zc_cxpart_operand_is_lvalue(ZeroCCASTNode *n) {
    if (!n) return false;
    return n->tag == NODE_IDENT || n->tag == NODE_MEMBER ||
           n->tag == NODE_INDEX || n->tag == NODE_COMPOUND_LIT ||
           (n->tag == NODE_UNOP && n->aux.op == TK_STAR);
}

/* __real__/__imag__ assignment for a complex object whose parts keep
 * double payloads even though scalar long double uses binary128. */
bool zc_assign_quad_cxld_part(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                    ZeroCCASTNode *node, bool is_compound,
                                    ZeroCCASTNode *left_node, int *res) {
    bool rv_quad = zc_long_double_is_binary128(c);
    if (!rv_quad || !left_node ||
        left_node->tag != NODE_CALL) return false;
    ZeroCCASTNode *cal = zero_cc_ast_get(arena, left_node->left);
    if (!cal || cal->tag != NODE_IDENT || !cal->s.str ||
        (strcmp(cal->s.str, "__real") != 0 &&
         strcmp(cal->s.str, "__real__") != 0 &&
         strcmp(cal->s.str, "__imag") != 0 &&
         strcmp(cal->s.str, "__imag__") != 0)) return false;
    ZeroCCASTNode *cx_node = zero_cc_ast_get(arena, left_node->right);
    TypeInfo *cx_ti = cx_node ? ast_node_get_typeinfo(c, cx_node) : NULL;
    size_t esz = (cx_ti && cx_ti->kind == TYPE_KIND_COMPLEX &&
                  cx_ti->details.array.base)
                     ? type_size(cx_ti->details.array.base) : 0;
    if (esz != 16 || (rv_quad && !zc_ti_is_quad(c, cx_ti->details.array.base))) return false;
    if (rv_quad && !zc_cxpart_operand_is_lvalue(cx_node)) {
        diag_report_error_at_token(c, "lvalue required as left operand of assignment");
        *res = TEMP_NONE;
        return true;
    }
    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    int rhs = lower_expr(c, arena, node->right);
    ZeroCCASTNode *rhs_node = zero_cc_ast_get(arena, node->right);
    TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
    if (rv_quad && !is_compound) {
        int value = zc_f128_convert_temp(c, rhs, rhs_ti);
        zc_copy_quad_obj(c, value, addr);
        *res = value;
        return true;
    }
    int val;
    if (zc_ti_is_quad(c, rhs_ti)) {
        val = rv_quad ? zc_emit_f128_to_double(c, rhs) : zc_cx_quad_to_double(c, rhs);
    } else if (c->expr.is_float) {
        val = rhs;
    } else if (rv_quad) {
        val = zc_emit_int_to_double(c, rhs, rhs_ti);
    } else {
        val = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)val, (uint32_t)rhs);
    }
    if (is_compound) {
        int old = zc_cx_load_fp_part(c, addr, 16, 0);
        int out = zc_alloc_temp(c);
        if (node->aux.op == TK_ADD_ASSIGN) ir_emit_fadd(c, out, old, val);
        else if (node->aux.op == TK_SUB_ASSIGN) ir_emit_fsub(c, out, old, val);
        else if (node->aux.op == TK_MUL_ASSIGN) ir_emit_fmul(c, out, old, val);
        else if (node->aux.op == TK_DIV_ASSIGN) ir_emit_fdiv(c, out, old, val);
        else return false;
        val = out;
    }
    if (rv_quad) {
        *res = zc_emit_f128_from_double(c, val);
        zc_copy_quad_obj(c, *res, addr);
        c->expr.is_float = 0;
        return true;
    }
    ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)val);
    int z0 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z0, 0);
    int o8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o8, 8);
    int a8 = zc_alloc_temp(c);
    ir_emit_add(c, a8, addr, o8);
    ir_emit_store_64(c, z0, a8);
    c->expr.is_float = 0;
    *res = addr;
    return true;
}


bool zc_assign_i64_vm_complex(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {

        /* Sprint 170 (rv32 i64): assignment to a 64-bit scalar lvalue (local,
         * global, or element). Store the full 8 bytes as a (lo,hi) GPR64 pair.
         * Compound ops (+= -= *= &= |= ^= <<= >>=) desugar to a 64-bit binop
         * on the loaded LHS and the RHS; div/mod are Phase 3 (libgcc). */
        if (zc_target_is_32bit(c) && left_node && node->right != AST_NULL) {
            TypeInfo *lhs_ti64 = ast_node_get_typeinfo(c, left_node);
            ZeroCCSym *lhs_sym64 = (left_node->tag == NODE_IDENT) ? zero_cc_find_local(c, left_node->s.str) : NULL;
            ZeroCCGlobalVar *lhs_gv64 = (left_node->tag == NODE_IDENT && left_node->s.str) ? find_global_var(c, left_node->s.str) : NULL;
            bool lhs_is64 = (lhs_ti64 && lhs_ti64->kind == TYPE_KIND_LONG && type_size(lhs_ti64) == 8) ||
                            (lhs_sym64 && !lhs_sym64->type.is_complex &&
                             (lhs_sym64->type.tag == TYPE_INT64 || lhs_sym64->type.tag == TYPE_UINT64)) ||
                            (lhs_gv64 && !lhs_gv64->type.is_complex &&
                             (lhs_gv64->type.tag == TYPE_INT64 || lhs_gv64->type.tag == TYPE_UINT64));
            if (lhs_is64 && !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
                bool unsigned_64 = lhs_ti64 ? type_is_unsigned(lhs_ti64) :
                              (lhs_sym64 ? zero_cc_type_is_unsigned(&lhs_sym64->type) :
                               (lhs_gv64 ? zero_cc_type_is_unsigned(&lhs_gv64->type) : false));
                uint32_t cop = 0;
                if (is_compound) {
                    cop = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                          node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                          node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                          node->aux.op == TK_DIV_ASSIGN ? TK_SLASH :
                          node->aux.op == TK_MOD_ASSIGN ? TK_PERCENT :
                          node->aux.op == TK_AND_ASSIGN ? TK_AMP :
                          node->aux.op == TK_OR_ASSIGN ? TK_PIPE :
                          node->aux.op == TK_XOR_ASSIGN ? TK_CARET :
                          node->aux.op == TK_SHL_ASSIGN ? TK_SHL :
                          node->aux.op == TK_SHR_ASSIGN ? TK_SHR : 0;
                }
                bool shift64 = (cop == TK_SHL || cop == TK_SHR);
                bool divrem64 = (cop == TK_SLASH || cop == TK_PERCENT);
                bool supported64 = !is_compound || (cop == TK_PLUS || cop == TK_MINUS ||
                                     cop == TK_STAR || cop == TK_AMP || cop == TK_PIPE ||
                                     cop == TK_CARET || shift64 || divrem64);
                if (supported64) {
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val;
                        ZeroCCASTNode *rhs_n = zero_cc_ast_get(arena, node->right);
                        TypeInfo *rhs_t = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                        if (!is_compound) {
                            val = zc_operand_to64(c, arena, node->right);
                        } else if (rhs_t && !rhs_t->is_decimal &&
                                   (rhs_t->kind == TYPE_KIND_FLOAT || rhs_t->kind == TYPE_KIND_DOUBLE) &&
                                   (cop == TK_PLUS || cop == TK_MINUS || cop == TK_STAR || cop == TK_SLASH)) {
                            /* `i64 += double`: operate in double, convert back. */
                            int lv = zc_operand_to64(c, arena, node->left);
                            int lf = zc_emit_int_to_fp(c, lv, lhs_ti64, false);
                            int rv = lower_expr(c, arena, node->right);
                            int res_fp = zc_alloc_temp(c);
                            if (cop == TK_PLUS) ir_emit_fadd(c, res_fp, lf, rv);
                            else if (cop == TK_MINUS) ir_emit_fsub(c, res_fp, lf, rv);
                            else if (cop == TK_STAR) ir_emit_fmul(c, res_fp, lf, rv);
                            else ir_emit_fdiv(c, res_fp, lf, rv);
                            val = zc_emit_fp_to_int(c, res_fp, 8, unsigned_64);
                        } else {
                            int lv = zc_operand_to64(c, arena, node->left);
                            int rv;
                            if (shift64) {
                                /* shift count is 32-bit (trunc a 64-bit count) */
                                rv = lower_expr(c, arena, node->right);
                                if (c->expr.is_64) {
                                    int t = zc_alloc_temp(c);
                                    ir_emit_trunc64_32(c, t, rv);
                                    rv = t;
                                }
                            } else {
                                rv = zc_operand_to64(c, arena, node->right);
                            }
                            val = zc_alloc_temp(c);
                            switch (cop) {
                                case TK_PLUS:
                                    ir_emit_add64(c, val, lv, rv);
                                    zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)val, lv, rv, ZC_OVF_OP_ADD);
                                    break;
                                case TK_MINUS:
                                    ir_emit_sub64(c, val, lv, rv);
                                    zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)val, lv, rv, ZC_OVF_OP_SUB);
                                    break;
                                case TK_STAR:
                                    ir_emit_mul64(c, val, lv, rv);
                                    zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)val, lv, rv, ZC_OVF_OP_MUL);
                                    break;
                                case TK_SLASH: /* Sprint 173: signedness of the
                                                * compound op = LHS signedness */
                                    zc_maybe_emit_div_zero_trap(c, arena, node, (uint32_t)rv);
                                    if (unsigned_64) ir_emit_udiv64(c, val, lv, rv);
                                    else              ir_emit_div64(c, val, lv, rv);
                                    break;
                                case TK_PERCENT:
                                    zc_maybe_emit_rem_zero_trap(c, arena, node, (uint32_t)rv);
                                    if (unsigned_64) ir_emit_umod64(c, val, lv, rv);
                                    else              ir_emit_mod64(c, val, lv, rv);
                                    break;
                                case TK_AMP:   ir_emit_and64(c, val, lv, rv); break;
                                case TK_PIPE:  ir_emit_or64(c, val, lv, rv); break;
                                case TK_CARET: ir_emit_xor64(c, val, lv, rv); break;
                                case TK_SHL:
                                    zc_maybe_emit_shift_count_trap(c, arena, node, (uint32_t)rv);
                                    ir_emit_shl64(c, val, lv, rv);
                                    break;
                                default:       /* TK_SHR */
                                    zc_maybe_emit_shift_count_trap(c, arena, node, (uint32_t)rv);
                                    if (unsigned_64) ir_emit_shr64(c, val, lv, rv);
                                    else              ir_emit_sar64(c, val, lv, rv);
                                    break;
                            }
                        }
                        ir_emit_store64(c, val, target, 0);
                        c->expr.is_float = 0;
                        c->expr.is_64 = 1;  /* the stored value is 64-bit */
                        { *res = val; return true; }
                    }
                }
            }
        }

        /* GNU variably-modified struct/union target: the object is
         * runtime-sized (the static layout size is a 2-element
         * placeholder), so the value copy must use the runtime size.
         * Lower as a runtime-sized memcpy; the assignment's value is the
         * source address (struct values are address-form). */
        if (!is_compound && left_node && node->right != AST_NULL) {
            ZeroCCSym *lhs_sym_v = (left_node->tag == NODE_IDENT)
                ? zero_cc_find_local(c, left_node->s.str) : NULL;
            TypeInfo *lhs_ti_v = ast_node_get_typeinfo(c, left_node);
            const ZeroCCType *vla_v = NULL;
            if (lhs_sym_v) {
                vla_v = zc_find_vla_struct(&lhs_sym_v->type);
            } else if (lhs_ti_v && (lhs_ti_v->kind == TYPE_KIND_STRUCT || lhs_ti_v->kind == TYPE_KIND_UNION) &&
                       lhs_ti_v->details.record.is_vla_struct && lhs_ti_v->details.record.tag) {
                ZeroCCType *reg = zero_cc_find_struct(c, lhs_ti_v->details.record.tag);
                if (reg) vla_v = zc_find_vla_struct(reg);
            }
            if (vla_v && !vla_v->members && vla_v->struct_name[0]) {
                ZeroCCType *reg = zero_cc_find_struct(c, vla_v->struct_name);
                if (reg) vla_v = reg;
            }
            if (vla_v) {
                int dst_v = zero_cc_lower_lvalue_addr(c, arena, node->left);
                int src_v = zero_cc_lower_lvalue_addr(c, arena, node->right);
                if (src_v == TEMP_NONE) src_v = lower_expr(c, arena, node->right);
                if (dst_v == TEMP_NONE) {
                    diag_report_error_at_token(c, "cannot take address of assignment target for variable-length struct copy");
                    { *res = TEMP_NONE; return true; }
                }
                int n_v = TEMP_NONE;
                ASTRef sz_v = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, vla_v, vla_v->struct_name);
                if (sz_v != AST_NULL) n_v = lower_expr(c, arena, sz_v);
                if (n_v == TEMP_NONE) {
                    n_v = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, n_v, (int32_t)vla_v->size);
                }
                zero_cc_emit_vla_struct_copy(c, dst_v, src_v, n_v);
                c->expr.is_float = 0;
                { *res = src_v; return true; }
            }
        }

        /* C99 complex compound assignment (x += y, x -= y, x *= y,
         * x /= y): desugar to x = x OP y via a synthetic complex
         * binop (the full binop path handles the part math, scalar
         * operand conversion, and the __divdc3 delegation for double
         * division), then store the two result halves into the LHS. */
        if (is_compound) {
            TypeInfo *lhs_ti_c = ast_node_get_typeinfo(c, left_node);
            bool lhs_ident = left_node && left_node->tag == NODE_IDENT;
            ZeroCCSym *cx_lsym_c = lhs_ident ? zero_cc_find_local(c, left_node->s.str) : NULL;
            ZeroCCGlobalVar *cx_gv = lhs_ident && (!cx_lsym_c || cx_lsym_c->is_extern)
                ? find_global_var(c, left_node->s.str) : NULL;
            const ZeroCCType *lhs_zt_c = cx_gv ? &cx_gv->type : cx_lsym_c ? &cx_lsym_c->type : NULL;
            bool lhs_cx_c = (lhs_ti_c && lhs_ti_c->kind == TYPE_KIND_COMPLEX) ||
                            (lhs_zt_c && zero_cc_type_is_complex(lhs_zt_c));
            uint32_t cop_c = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                             node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                             node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                             node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
            ZeroCCASTNode *rhs_node_c = node->right != AST_NULL
                ? zero_cc_ast_get(arena, node->right) : NULL;
            TypeInfo *rhs_ti_c = rhs_node_c ? ast_node_get_typeinfo(c, rhs_node_c) : NULL;
            bool rhs_cx_c = rhs_ti_c && rhs_ti_c->kind == TYPE_KIND_COMPLEX;
            if (!rhs_cx_c && rhs_node_c && rhs_node_c->tag == NODE_IDENT) {
                ZeroCCSym *rs_c = zero_cc_find_local(c, rhs_node_c->s.str);
                if (rs_c && zero_cc_type_is_complex(&rs_c->type)) rhs_cx_c = true;
                else {
                    ZeroCCGlobalVar *rg_c = find_global_var(c, rhs_node_c->s.str);
                    if (rg_c && zero_cc_type_is_complex(&rg_c->type)) rhs_cx_c = true;
                }
            }
            if ((lhs_cx_c || rhs_cx_c) && cop_c == 0 && node->right != AST_NULL) {
                diag_report_error_at_token(c,
                    "incompatible types in compound assignment: "
                    "invalid operands to binary operator with complex");
                c->expr.is_float = 0;
                *res = TEMP_NONE;
                return true;
            }
            /* Bitfield LHS, complex RHS: synthetic complex binop, then
             * convert and store through the member path (bitfield RMW). */
            if (!lhs_cx_c && rhs_cx_c && cop_c != 0 && lhs_ti_c &&
                (left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
                ASTRef syn_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
                ZeroCCASTNode *syn = zero_cc_ast_get(arena, syn_ref);
                syn->aux.op = cop_c;
                syn->line = node->line;
                syn->col = node->col;
                syn->left = node->left;
                syn->right = node->right;
                ast_node_set_typeinfo(c, syn, rhs_ti_c);
                int res_addr = lower_expr(c, arena, syn_ref);
                /* _Bool bit-field: lhs_ti_c is the promoted int type;
                 * aux.step bit 22 carries the declared _Bool. */
                bool bf_bool_c = ((left_node->aux.step >> 22) & 1) != 0;
                int stored = zc_complex_to_scalar(c, res_addr, rhs_ti_c,
                                                  type_is_floating(lhs_ti_c),
                                                  bf_bool_c ||
                                                  lhs_ti_c->kind == TYPE_KIND_BOOL,
                                                  bf_bool_c ? 1
                                                            : type_size(lhs_ti_c),
                                                  type_is_unsigned(lhs_ti_c));
                int rt = stored;
                int rif = c->expr.is_float;
                int mres = TEMP_NONE;
                ZeroCCASTNode fake_assign = *node;
                fake_assign.aux.op = TK_ASSIGN;
                if (zc_assign_member_store(c, arena, &fake_assign, false, left_node,
                                           &rt, &rif, 0, 0, 0, &mres)) {
                    *res = mres;
                    return true;
                }
                *res = stored;
                return true;
            }
            /* Scalar LHS, complex RHS (x += cx): the operation is done
             * in the common complex type and the result converted back
             * to the LHS type (real part; either-part-nonzero for
             * _Bool). The LHS address is evaluated once and its value
             * loaded from there; the generic path used to treat the
             * complex object's address as the scalar operand. Sprint
             * 522: _Atomic scalar LHS included - it was excluded here
             * and fell to the generic path, which consumed the complex
             * object's address as the operand (address-like garbage).
             * The load/compute/store is a plain RMW, matching the
             * existing atomic compound shapes that have no fetch-op
             * form (_Atomic double += x, _Atomic int *= x). */
            if (!lhs_cx_c && rhs_cx_c && cop_c != 0 && lhs_ti_c &&
                !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
                const TypeInfo *rhs_el_c = rhs_ti_c ? rhs_ti_c->details.array.base : NULL;
                size_t rhs_esz_c = rhs_el_c ? type_size(rhs_el_c) : 8;
                int rhs_half_c = zc_cx_elem_half_ti(rhs_el_c);
                bool rhs_fp_c = rhs_el_c ? zc_cx_elem_fp_ti(rhs_el_c) : true;
                bool lhs_fp_c = type_is_floating(lhs_ti_c) ||
                                zc_cx_elem_half_ti(lhs_ti_c) != 0;
                bool res_fp_c = rhs_fp_c || lhs_fp_c;
                if (zc_reject_wide_complex_op32(c, rhs_fp_c, rhs_esz_c)) {
                    c->expr.is_float = 0;
                    *res = TEMP_NONE;
                    return true;
                }
                int target_addr_c = zero_cc_lower_lvalue_addr(c, arena, node->left);
                if (target_addr_c != TEMP_NONE) {
                    size_t lhs_sz_c = type_size(lhs_ti_c);
                    int lv_c = zc_alloc_temp(c);
                    if (lhs_fp_c) {
                        lv_c = zc_cx_load_fp_part(c, target_addr_c, lhs_sz_c,
                                                  zc_cx_elem_half_ti(lhs_ti_c));
                    } else {
                        if (lhs_sz_c == 1) ir_emit_load_byte(c, lv_c, target_addr_c);
                        else if (lhs_sz_c == 2) ir_emit_load_16(c, lv_c, target_addr_c);
                        else if (lhs_sz_c == 4) ir_emit_load_32(c, lv_c, target_addr_c);
                        else ir_emit_deref(c, lv_c, target_addr_c);
                        lower_extend_narrow(c, lv_c, lhs_ti_c);
                    }
                    int rhs_addr_c = lower_expr(c, arena, node->right);
                    int rr_c = zc_alloc_temp(c), ri_c = zc_alloc_temp(c);
                    {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)rhs_esz_c);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rhs_addr_c, o2);
                        if (rhs_fp_c) {
                            rr_c = zc_cx_load_fp_part(c, rhs_addr_c, rhs_esz_c, rhs_half_c);
                            ri_c = zc_cx_load_fp_part(c, a2, rhs_esz_c, rhs_half_c);
                        } else {
                            if (rhs_esz_c == 1) { ir_emit_load_byte(c, rr_c, rhs_addr_c); ir_emit_load_byte(c, ri_c, a2); }
                            else if (rhs_esz_c == 2) { ir_emit_load_16(c, rr_c, rhs_addr_c); ir_emit_load_16(c, ri_c, a2); }
                            else if (rhs_esz_c == 4) { ir_emit_load_32(c, rr_c, rhs_addr_c); ir_emit_load_32(c, ri_c, a2); }
                            else { ir_emit_deref(c, rr_c, rhs_addr_c); ir_emit_deref(c, ri_c, a2); }
                            if (rhs_el_c) {
                                lower_extend_narrow(c, rr_c, rhs_el_c);
                                lower_extend_narrow(c, ri_c, rhs_el_c);
                            }
                        }
                    }
                    /* Convert LHS and parts to the common element form. */
                    if (res_fp_c && !lhs_fp_c) {
                        int f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)lv_c);
                        lv_c = f;
                    }
                    if (res_fp_c && !rhs_fp_c) {
                        int fr = zc_alloc_temp(c), fi = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)fr, (uint32_t)rr_c);
                        ir_emit_cvtsi2sd(c, (uint32_t)fi, (uint32_t)ri_c);
                        rr_c = fr; ri_c = fi;
                    }
                    int out_r = zc_alloc_temp(c), out_i = zc_alloc_temp(c);
                    if (res_fp_c) {
                        switch (cop_c) {
                            case TK_PLUS:
                                ir_emit_fadd(c, out_r, lv_c, rr_c);
                                ir_emit_fmov(c, (uint32_t)out_i, (uint32_t)ri_c);
                                break;
                            case TK_MINUS: {
                                ir_emit_fsub(c, out_r, lv_c, rr_c);
                                int zf = zc_alloc_temp(c);
                                ir_emit_fmov_imm(c, (uint32_t)zf,
                                                 (int64_t)zc_rodata_double_offset(c, 0.0));
                                ir_emit_fsub(c, out_i, zf, ri_c);
                                break;
                            }
                            case TK_STAR:
                                ir_emit_fmul(c, out_r, lv_c, rr_c);
                                ir_emit_fmul(c, out_i, lv_c, ri_c);
                                break;
                            default: { /* TK_SLASH: Smith scaled division,
                                        * LHS is (lv, 0). */
                                int fab_r = zc_cx_fabs(c, rr_c);
                                int fab_i = zc_cx_fabs(c, ri_c);
                                int ge = zc_alloc_temp(c);
                                ir_emit_cmp(c, fab_r, fab_i);
                                ir_emit_cond_set(c, ge, CC_GE);
                                /* |rr| >= |ri|: r = ri/rr, den = rr + r*ri,
                                 * real = lv/den, imag = -lv*r/den. */
                                int ra = zc_alloc_temp(c); ir_emit_fdiv(c, ra, ri_c, rr_c);
                                int rai = zc_alloc_temp(c); ir_emit_fmul(c, rai, ra, ri_c);
                                int den_a = zc_alloc_temp(c); ir_emit_fadd(c, den_a, rr_c, rai);
                                int re_a = zc_alloc_temp(c); ir_emit_fdiv(c, re_a, lv_c, den_a);
                                int lvr = zc_alloc_temp(c); ir_emit_fmul(c, lvr, lv_c, ra);
                                int im_a = zc_alloc_temp(c); ir_emit_fdiv(c, im_a, lvr, den_a);
                                int zf = zc_alloc_temp(c);
                                ir_emit_fmov_imm(c, (uint32_t)zf,
                                                 (int64_t)zc_rodata_double_offset(c, 0.0));
                                int nim_a = zc_alloc_temp(c); ir_emit_fsub(c, nim_a, zf, im_a);
                                /* |ri| > |rr|: r = rr/ri, den = ri + r*rr,
                                 * real = lv*r/den, imag = -lv/den. */
                                int rb = zc_alloc_temp(c); ir_emit_fdiv(c, rb, rr_c, ri_c);
                                int rbr = zc_alloc_temp(c); ir_emit_fmul(c, rbr, rb, rr_c);
                                int den_b = zc_alloc_temp(c); ir_emit_fadd(c, den_b, ri_c, rbr);
                                int lvrb = zc_alloc_temp(c); ir_emit_fmul(c, lvrb, lv_c, rb);
                                int re_b = zc_alloc_temp(c); ir_emit_fdiv(c, re_b, lvrb, den_b);
                                int im_b = zc_alloc_temp(c); ir_emit_fdiv(c, im_b, lv_c, den_b);
                                int nim_b = zc_alloc_temp(c); ir_emit_fsub(c, nim_b, zf, im_b);
                                out_r = zc_cx_fselect(c, ge, re_a, re_b);
                                out_i = zc_cx_fselect(c, ge, nim_a, nim_b);
                                break;
                            }
                        }
                    } else {
                        switch (cop_c) {
                            case TK_PLUS:
                                ir_emit_add(c, out_r, lv_c, rr_c);
                                ir_emit_mov_reg(c, out_i, ri_c);
                                break;
                            case TK_MINUS: {
                                ir_emit_sub(c, out_r, lv_c, rr_c);
                                int z0 = zc_alloc_temp(c); ir_emit_mov_imm(c, z0, 0);
                                ir_emit_sub(c, out_i, z0, ri_c);
                                break;
                            }
                            case TK_STAR:
                                ir_emit_mul(c, out_r, lv_c, rr_c);
                                ir_emit_mul(c, out_i, lv_c, ri_c);
                                break;
                            default: { /* integer complex division, real part
                                        * (lv*rr) / (rr*rr + ri*ri) */
                                int num = zc_alloc_temp(c); ir_emit_mul(c, num, lv_c, rr_c);
                                int d1 = zc_alloc_temp(c); ir_emit_mul(c, d1, rr_c, rr_c);
                                int d2 = zc_alloc_temp(c); ir_emit_mul(c, d2, ri_c, ri_c);
                                int den = zc_alloc_temp(c); ir_emit_add(c, den, d1, d2);
                                ir_emit_div(c, out_r, num, den);
                                int num_i = zc_alloc_temp(c); ir_emit_mul(c, num_i, lv_c, ri_c);
                                int z0 = zc_alloc_temp(c); ir_emit_mov_imm(c, z0, 0);
                                int nnum_i = zc_alloc_temp(c); ir_emit_sub(c, nnum_i, z0, num_i);
                                ir_emit_div(c, out_i, nnum_i, den);
                                break;
                            }
                        }
                    }
                    /* Convert the complex result back to the LHS type. */
                    int stored_c;
                    if (lhs_ti_c->kind == TYPE_KIND_BOOL) {
                        if (res_fp_c) {
                            int zf = zc_alloc_temp(c);
                            ir_emit_fmov_imm(c, (uint32_t)zf,
                                             (int64_t)zc_rodata_double_offset(c, 0.0));
                            int cr = zc_alloc_temp(c);
                            ir_emit_cmp(c, out_r, zf);
                            ir_emit_cond_set(c, cr, CC_NE);
                            int ci = zc_alloc_temp(c);
                            ir_emit_cmp(c, out_i, zf);
                            ir_emit_cond_set(c, ci, CC_NE);
                            stored_c = zc_alloc_temp(c);
                            ir_emit_or(c, stored_c, cr, ci);
                        } else {
                            stored_c = zc_alloc_temp(c);
                            ir_emit_or(c, stored_c, out_r, out_i);
                            int z0 = zc_alloc_temp(c); ir_emit_mov_imm(c, z0, 0);
                            ir_emit_cmp(c, stored_c, z0);
                            int nb = zc_alloc_temp(c);
                            ir_emit_cond_set(c, nb, CC_NE);
                            stored_c = nb;
                        }
                        c->expr.is_float = 0;
                    } else if (lhs_fp_c) {
                        stored_c = out_r;
                        c->expr.is_float = 1;
                    } else {
                        if (res_fp_c) {
                            stored_c = zc_alloc_temp(c);
                            ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = stored_c,
                                               .temp_src1 = out_r, .temp_src2 = TEMP_NONE,
                                               .imm = 0, .label_idx = 0});
                        } else {
                            stored_c = out_r;
                            lower_extend_narrow(c, stored_c, lhs_ti_c);
                        }
                        c->expr.is_float = 0;
                    }
                    if (lhs_fp_c) {
                        zc_cx_store_fp_part(c, target_addr_c, stored_c, lhs_sz_c,
                                            zc_cx_elem_half_ti(lhs_ti_c));
                    } else {
                        if (lhs_sz_c == 1) ir_emit_store_byte(c, stored_c, target_addr_c);
                        else if (lhs_sz_c == 2) ir_emit_store_16(c, stored_c, target_addr_c);
                        else if (lhs_sz_c == 4) ir_emit_store_32(c, stored_c, target_addr_c);
                        else ir_emit_store_64(c, stored_c, target_addr_c);
                    }
                    c->expr.is_64 = 0;
                    *res = stored_c;
                    return true;
                }
            }
            if (lhs_cx_c && cop_c != 0 && node->right != AST_NULL) {
                const TypeInfo *el_ti_c = (lhs_ti_c && lhs_ti_c->kind == TYPE_KIND_COMPLEX) ? lhs_ti_c->details.array.base : NULL;
                const ZeroCCType *el_zt_c = lhs_zt_c && zero_cc_type_is_complex(lhs_zt_c) ? lhs_zt_c->base : NULL;
                size_t esz_c = el_ti_c ? type_size(el_ti_c) : (el_zt_c ? el_zt_c->size : 8);
                if (esz_c == 0) esz_c = 8;
                int half_c = el_ti_c ? zc_cx_elem_half_ti(el_ti_c) : zc_cx_elem_half_zt(el_zt_c);
                bool is_fp_c = el_ti_c ? zc_cx_elem_fp_ti(el_ti_c) :
                               (el_zt_c ? zc_cx_elem_fp_zt(el_zt_c) : true);
                if (is_fp_c && half_c == 0 && esz_c != 4 && esz_c != 8 && esz_c != 16) esz_c = 8; /* stride: LD part slot is 16 */
                int target_off = TEMP_NONE, target_addr = TEMP_NONE;
                if (zc_reject_wide_complex_op32(c, is_fp_c, esz_c)) {
                    c->expr.is_float = 0;
                    *res = TEMP_NONE;
                    return true;
                }
                if (cx_gv) {
                    target_addr = zc_alloc_temp(c);
                    ir_emit_global_addr(c, target_addr, cx_gv);
                } else if (cx_lsym_c && lhs_ident) {
                    target_off = cx_lsym_c->stack_offset;
                } else if (left_node->tag == NODE_UNOP &&
                           (left_node->aux.op == '*' || left_node->aux.op == TK_STAR)) {
                    target_addr = lower_expr(c, arena, left_node->left);
                } else {
                    target_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                }
                if (target_off != TEMP_NONE || target_addr != TEMP_NONE) {
                    /* Direct part arithmetic for +,-,*,/: the LHS
                     * address is evaluated once and its parts loaded
                     * from there. Sprint 522: division joins the direct
                     * path (double parts delegate to __divdc3 exactly
                     * as the binop does); the old synthetic-binop
                     * desugar re-evaluated the LHS, double-firing side
                     * effects (`a[idx()] /= cx` called idx twice and
                     * divided the wrong element). */
                    if (target_off != TEMP_NONE) {
                        int sa = zc_alloc_temp(c);
                        ir_emit_lea(c, sa, BE(c)->fp_reg, -target_off);
                        target_addr = sa;
                    }
                    if (zc_cx_f128_el_ti(c, el_ti_c) || zc_cx_f128_el_zt(c, el_zt_c)) {
                        /* Sprint 1430: compound assignment in binary128
                         * (LHS address evaluated once above). */
                        TypeInfo quad_el = {0}, quad_ti = {0};
                        quad_el.is_float128 = true;
                        quad_ti.kind = TYPE_KIND_COMPLEX;
                        quad_ti.details.array.base = &quad_el;
                        int rhs_v = lower_expr(c, arena, node->right);
                        int result = zc_cx_f128_binop(c, cop_c, target_addr,
                                                      &quad_ti, 0, rhs_v,
                                                      rhs_ti_c, c->expr.is_float);
                        zc_emit_mem_copy(c, result, target_addr, 32);
                        c->expr.is_float = 0;
                        *res = target_addr;
                        return true;
                    }
                    int lr = zc_alloc_temp(c), li2 = zc_alloc_temp(c);
                    {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)esz_c);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, target_addr, o2);
                        if (is_fp_c) {
                            lr = zc_cx_load_fp_part(c, target_addr, esz_c, half_c);
                            li2 = zc_cx_load_fp_part(c, a2, esz_c, half_c);
                        } else {
                            if (esz_c == 1) { ir_emit_load_byte(c, lr, target_addr); ir_emit_load_byte(c, li2, a2); }
                            else if (esz_c == 2) { ir_emit_load_16(c, lr, target_addr); ir_emit_load_16(c, li2, a2); }
                            else if (esz_c == 4) { ir_emit_load_32(c, lr, target_addr); ir_emit_load_32(c, li2, a2); }
                            else { ir_emit_deref(c, lr, target_addr); ir_emit_deref(c, li2, a2); }
                            if (el_ti_c) {
                                lower_extend_narrow(c, lr, el_ti_c);
                                lower_extend_narrow(c, li2, el_ti_c);
                            }
                        }
                    }
                    int rhs_v = lower_expr(c, arena, node->right);
                    int rr = zc_alloc_temp(c), ri = zc_alloc_temp(c);
                    bool rhs_fp2;
                    if (rhs_cx_c) {
                        const TypeInfo *rel = rhs_ti_c ? rhs_ti_c->details.array.base : NULL;
                        size_t resz = rel ? type_size(rel) : 8;
                        int rhalf = zc_cx_elem_half_ti(rel);
                        rhs_fp2 = rel ? zc_cx_elem_fp_ti(rel) : true;
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)resz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rhs_v, o2);
                        if (rhs_fp2) {
                            rr = zc_cx_load_fp_part(c, rhs_v, resz, rhalf);
                            ri = zc_cx_load_fp_part(c, a2, resz, rhalf);
                        } else {
                            if (resz == 1) { ir_emit_load_byte(c, rr, rhs_v); ir_emit_load_byte(c, ri, a2); }
                            else if (resz == 2) { ir_emit_load_16(c, rr, rhs_v); ir_emit_load_16(c, ri, a2); }
                            else if (resz == 4) { ir_emit_load_32(c, rr, rhs_v); ir_emit_load_32(c, ri, a2); }
                            else { ir_emit_deref(c, rr, rhs_v); ir_emit_deref(c, ri, a2); }
                            if (rel) {
                                lower_extend_narrow(c, rr, rel);
                                lower_extend_narrow(c, ri, rel);
                            }
                        }
                    } else if (zc_ti_is_quad(c, rhs_ti_c)) {
                        /* Sprint 974: scalar binary128 operand is an
                         * address-form quad object. */
                        rhs_fp2 = true;
                        rr = c->tgt.isa == ISA_AARCH64 ? zc_cx_quad_to_double(c, rhs_v)
                                                        : zc_emit_f128_to_double(c, rhs_v);
                        ir_emit_fmov_imm(c, (uint32_t)ri,
                                         (int64_t)zc_rodata_double_offset(c, 0.0));
                    } else if (c->expr.is_float) {
                        rhs_fp2 = true;
                        ir_emit_fmov(c, (uint32_t)rr, (uint32_t)rhs_v);
                        ir_emit_fmov_imm(c, (uint32_t)ri,
                                         (int64_t)zc_rodata_double_offset(c, 0.0));
                    } else {
                        rhs_fp2 = false;
                        ir_emit_mov_reg(c, rr, rhs_v);
                        ir_emit_mov_imm(c, ri, 0);
                    }
                    bool res_fp2 = is_fp_c || rhs_fp2;
                    if (res_fp2 && !is_fp_c) {
                        int fr = zc_alloc_temp(c), fi = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)fr, (uint32_t)lr);
                        ir_emit_cvtsi2sd(c, (uint32_t)fi, (uint32_t)li2);
                        lr = fr; li2 = fi;
                    }
                    if (res_fp2 && !rhs_fp2) {
                        int fr = zc_alloc_temp(c), fi = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)fr, (uint32_t)rr);
                        ir_emit_cvtsi2sd(c, (uint32_t)fi, (uint32_t)ri);
                        rr = fr; ri = fi;
                    }
                    int out_r = zc_alloc_temp(c), out_i = zc_alloc_temp(c);
                    if (res_fp2) {
                        if (cop_c == TK_PLUS) {
                            ir_emit_fadd(c, out_r, lr, rr);
                            ir_emit_fadd(c, out_i, li2, ri);
                        } else if (cop_c == TK_MINUS) {
                            ir_emit_fsub(c, out_r, lr, rr);
                            ir_emit_fsub(c, out_i, li2, ri);
                        } else if (cop_c == TK_STAR) {
                            int p1 = zc_alloc_temp(c); ir_emit_fmul(c, p1, lr, rr);
                            int p2 = zc_alloc_temp(c); ir_emit_fmul(c, p2, li2, ri);
                            ir_emit_fsub(c, out_r, p1, p2);
                            int p3 = zc_alloc_temp(c); ir_emit_fmul(c, p3, lr, ri);
                            int p4 = zc_alloc_temp(c); ir_emit_fmul(c, p4, li2, rr);
                            ir_emit_fadd(c, out_i, p3, p4);
                        } else if (esz_c == 8 && zc_rv32_softfp(c)) {
                            zc_soft_divdc3_parts(c, (const int[4]){ lr, li2, rr, ri }, out_r, out_i);
                        } else if (esz_c == 8) {
                            /* Double parts: __divdc3, the same call the complex
                             * binop makes (inf/nan/scaling), with the loaded parts. */
                            int div_args[4];
                            int div_vals[4] = { lr, li2, rr, ri };
                            if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
                                !zero_cc_find_function(c, "__divdc3")) {
                                ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                                memset(fn, 0, sizeof(*fn));
                                snprintf(fn->name, sizeof(fn->name), "%s", "__divdc3");
                                fn->is_prototype = true;
                                fn->is_external = true;
                            }
                            for (int h = 0; h < 4; h++) {
                                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                                c->loc.stack_frame += 8;
                                int32_t slot = c->loc.stack_frame;
                                ir_emit_fstore(c, (uint32_t)div_vals[h], TEMP_NONE, -slot);
                                div_args[h] = zc_alloc_temp(c);
                                ir_emit_fload(c, (uint32_t)div_args[h], TEMP_NONE, -slot);
                            }
                            ir_emit_call(c, "__divdc3");
                            if (ir_get_count(c) > 0) {
                                Instr *last_instr = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
                                last_instr->temp_dest = 4;
                                last_instr->temp_src1 = (uint32_t)div_args[0];
                                last_instr->temp_src2 = (uint32_t)div_args[1];
                                last_instr->imm = IR_CALL_ARG01_REG;
                                last_instr->cond = 1;
                                last_instr->width = 1;
                                last_instr->call_fp_regs = 4;
                                last_instr->call_ret_size = 16;
                                ir_emit_call_arg(c, (uint32_t)div_args[2], 1, 255);
                                ir_emit_call_arg(c, (uint32_t)div_args[3], 1, 255);
                                for (int h = 0; h < 4; h++) {
                                    ir_emit_call_fpslot(c, 0, c->loc.stack_frame - (3 - h) * 8);
                                }
                            }
                            ir_emit_fmov(c, (uint32_t)out_r, (uint32_t)VREG_F0);
                            ir_emit_fmov(c, (uint32_t)out_i, (uint32_t)VREG_F1);
                        } else {
                            /* Float / long-double parts: Smith scaled
                             * division, as in the complex binop. */
                            int fab_br = zc_cx_fabs(c, rr);
                            int fab_bi = zc_cx_fabs(c, ri);
                            int ge = zc_alloc_temp(c);
                            ir_emit_cmp(c, fab_br, fab_bi);
                            ir_emit_cond_set(c, ge, CC_GE);
                            int qa1 = zc_alloc_temp(c); ir_emit_fdiv(c, qa1, li2, rr);
                            int qa1b = zc_alloc_temp(c); ir_emit_fmul(c, qa1b, qa1, ri);
                            int re_a = zc_alloc_temp(c); ir_emit_fadd(c, re_a, lr, qa1b);
                            int qa0 = zc_alloc_temp(c); ir_emit_fdiv(c, qa0, lr, rr);
                            int qa0b = zc_alloc_temp(c); ir_emit_fmul(c, qa0b, qa0, ri);
                            int im_a = zc_alloc_temp(c); ir_emit_fsub(c, im_a, li2, qa0b);
                            int da_m = zc_alloc_temp(c); ir_emit_fdiv(c, da_m, ri, rr);
                            int da_m2 = zc_alloc_temp(c); ir_emit_fmul(c, da_m2, da_m, ri);
                            int den_a = zc_alloc_temp(c); ir_emit_fadd(c, den_a, rr, da_m2);
                            int qb0a = zc_alloc_temp(c); ir_emit_fdiv(c, qb0a, lr, ri);
                            int qb0ab = zc_alloc_temp(c); ir_emit_fmul(c, qb0ab, qb0a, rr);
                            int re_b = zc_alloc_temp(c); ir_emit_fadd(c, re_b, li2, qb0ab);
                            int qb0b = zc_alloc_temp(c); ir_emit_fdiv(c, qb0b, li2, ri);
                            int qb0bb = zc_alloc_temp(c); ir_emit_fmul(c, qb0bb, qb0b, rr);
                            int im_b = zc_alloc_temp(c); ir_emit_fsub(c, im_b, qb0bb, lr);
                            int db_m = zc_alloc_temp(c); ir_emit_fdiv(c, db_m, rr, ri);
                            int db_m2 = zc_alloc_temp(c); ir_emit_fmul(c, db_m2, db_m, rr);
                            int den_b = zc_alloc_temp(c); ir_emit_fadd(c, den_b, ri, db_m2);
                            int num_r = zc_cx_fselect(c, ge, re_a, re_b);
                            int num_i = zc_cx_fselect(c, ge, im_a, im_b);
                            int den = zc_cx_fselect(c, ge, den_a, den_b);
                            ir_emit_fdiv(c, out_r, num_r, den);
                            ir_emit_fdiv(c, out_i, num_i, den);
                        }
                    } else {
                        if (cop_c == TK_PLUS) {
                            ir_emit_add(c, out_r, lr, rr);
                            ir_emit_add(c, out_i, li2, ri);
                        } else if (cop_c == TK_MINUS) {
                            ir_emit_sub(c, out_r, lr, rr);
                            ir_emit_sub(c, out_i, li2, ri);
                        } else if (cop_c == TK_STAR) {
                            int p1 = zc_alloc_temp(c); ir_emit_mul(c, p1, lr, rr);
                            int p2 = zc_alloc_temp(c); ir_emit_mul(c, p2, li2, ri);
                            ir_emit_sub(c, out_r, p1, p2);
                            int p3 = zc_alloc_temp(c); ir_emit_mul(c, p3, lr, ri);
                            int p4 = zc_alloc_temp(c); ir_emit_mul(c, p4, li2, rr);
                            ir_emit_add(c, out_i, p3, p4);
                        } else {
                            /* Integer complex division, as in the binop. */
                            bool is_u = el_ti_c && (el_ti_c->modifiers & TYPE_MOD_UNSIGNED);
                            int d1 = zc_alloc_temp(c); ir_emit_mul(c, d1, rr, rr);
                            int d2 = zc_alloc_temp(c); ir_emit_mul(c, d2, ri, ri);
                            int den = zc_alloc_temp(c); ir_emit_add(c, den, d1, d2);
                            int nr1 = zc_alloc_temp(c); ir_emit_mul(c, nr1, lr, rr);
                            int nr2 = zc_alloc_temp(c); ir_emit_mul(c, nr2, li2, ri);
                            int num_r = zc_alloc_temp(c); ir_emit_add(c, num_r, nr1, nr2);
                            int ni1 = zc_alloc_temp(c); ir_emit_mul(c, ni1, li2, rr);
                            int ni2 = zc_alloc_temp(c); ir_emit_mul(c, ni2, lr, ri);
                            int num_i = zc_alloc_temp(c); ir_emit_sub(c, num_i, ni1, ni2);
                            ir_emit_div(c, out_r, num_r, den);
                            if (is_u) ir_mark_last_unsigned(c, 1);
                            ir_emit_div(c, out_i, num_i, den);
                            if (is_u) ir_mark_last_unsigned(c, 1);
                        }
                    }
                    if (res_fp2 && !is_fp_c) {
                        int irh = zc_alloc_temp(c), ili = zc_alloc_temp(c);
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                                           .temp_src1 = out_r, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ili,
                                           .temp_src1 = out_i, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        out_r = irh; out_i = ili;
                    } else if (!is_fp_c && el_ti_c) {
                        lower_extend_narrow(c, out_r, el_ti_c);
                        lower_extend_narrow(c, out_i, el_ti_c);
                    }
                    {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)esz_c);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, target_addr, o2);
                        if (is_fp_c) {
                            zc_cx_store_fp_part(c, target_addr, out_r, esz_c, half_c);
                            zc_cx_store_fp_part(c, a2, out_i, esz_c, half_c);
                        } else {
                            if (esz_c == 1) { ir_emit_store_byte(c, out_r, target_addr); ir_emit_store_byte(c, out_i, a2); }
                            else if (esz_c == 2) { ir_emit_store_16(c, out_r, target_addr); ir_emit_store_16(c, out_i, a2); }
                            else if (esz_c == 4) { ir_emit_store_32(c, out_r, target_addr); ir_emit_store_32(c, out_i, a2); }
                            else { ir_emit_store_64(c, out_r, target_addr); ir_emit_store_64(c, out_i, a2); }
                        }
                    }
                    c->expr.is_float = 0;
                    *res = target_addr;
                    return true;
                }
            }
        }

        /* C99 complex assignment:
         *  - LHS complex local, RHS complex: copy the two halves
         *  - LHS complex local, RHS scalar: real = rhs, imag = 0
         *  - LHS scalar, RHS complex: lhs = real half of rhs
         *  - LHS complex via *ptr: store the halves at the target
         * Complex values are address-form (16 bytes, real first). */
        {
            TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
            TypeInfo *rhs_ti_a = ast_node_get_typeinfo(c,
                (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL);
            bool lhs_cx = (lhs_ti && lhs_ti->kind == TYPE_KIND_COMPLEX);
            bool rhs_cx = (rhs_ti_a && rhs_ti_a->kind == TYPE_KIND_COMPLEX);
            /* GNU part-extractor lvalue: `__real__ a = 9;` / `__imag__ a = 42;`
             * (desugared to `__real__(a) = 9`). Store the RHS scalar into
             * the corresponding half of the complex object. Compound
             * assignment (`__real__(a) += x`, Sprint 931) loads that half,
             * applies the operator and stores it back; it used to fall
             * through to the generic path and silently do nothing (the
             * scalar-LHS/complex-RHS compound above still claims a complex
             * RHS first). Wide parts (long double / __int128) keep their
             * existing wide/ext80 paths, so compound claims only parts
             * up to 8 bytes. */
            {
                bool lhs_is_cxpart = false;
                bool cxpart_imag = false;
                ZeroCCASTNode *lcal = (left_node && left_node->tag == NODE_CALL)
                                          ? zero_cc_ast_get(arena, left_node->left) : NULL;
                if (lcal && lcal->tag == NODE_IDENT && lcal->s.str) {
                    const char *cs = lcal->s.str;
                    if (strcmp(cs, "__real") == 0 || strcmp(cs, "__real__") == 0) lhs_is_cxpart = true;
                    else if (strcmp(cs, "__imag") == 0 || strcmp(cs, "__imag__") == 0) { lhs_is_cxpart = true; cxpart_imag = true; }
                }
                if (lhs_is_cxpart && node->right != AST_NULL) {
                    ZeroCCASTNode *cxan = zero_cc_ast_get(arena, left_node->right);
                    if (!zc_cxpart_operand_is_lvalue(cxan)) {
                        diag_report_error_at_token(c,
                            "lvalue required as left operand of assignment");
                        *res = TEMP_NONE;
                        return true;
                    }
                    TypeInfo *cxati = cxan ? ast_node_get_typeinfo(c, cxan) : NULL;
                    const TypeInfo *pel_ti = (cxati && cxati->kind == TYPE_KIND_COMPLEX) ? cxati->details.array.base : NULL;
                    const ZeroCCType *pel_zt = NULL;
                    if (!pel_ti && cxan && cxan->tag == NODE_IDENT) {
                        ZeroCCSym *sym = zero_cc_find_local(c, cxan->s.str);
                        if (sym && zero_cc_type_is_complex(&sym->type)) pel_zt = sym->type.base;
                        else {
                            ZeroCCGlobalVar *gv = find_global_var(c, cxan->s.str);
                            if (gv && zero_cc_type_is_complex(&gv->type)) pel_zt = gv->type.base;
                        }
                    }
                    if (cxati || pel_zt) {
                        size_t pesz = pel_ti ? type_size(pel_ti) : (pel_zt ? pel_zt->size : 8);
                        if (pesz == 0) pesz = 8;
                        int pel_half = pel_ti ? zc_cx_elem_half_ti(pel_ti) : zc_cx_elem_half_zt(pel_zt);
                        bool pel_is_fp = pel_ti ? zc_cx_elem_fp_ti(pel_ti) :
                                         (pel_zt ? zc_cx_elem_fp_zt(pel_zt) : true);
                        if (pel_is_fp && pel_half == 0 && pesz != 4 && pesz != 8 && pesz != 16) pesz = 8; /* LD stride 16 */
                        if (zc_cx_f128_el_ti(c, pel_ti) || zc_cx_f128_el_zt(c, pel_zt)) {
                            /* Sprint 1430: binary128 part assignment. */
                            bool cx_atomic_q = (cxati && (cxati->modifiers & TYPE_MOD_ATOMIC)) ||
                                (cxan && cxan->tag == NODE_IDENT &&
                                 ((zero_cc_find_local(c, cxan->s.str) &&
                                   zero_cc_find_local(c, cxan->s.str)->is_atomic) ||
                                  (find_global_var(c, cxan->s.str) &&
                                   find_global_var(c, cxan->s.str)->type.is_atomic)));
                            int paddr_q = cx_atomic_q
                                ? zero_cc_lower_lvalue_addr(c, arena, left_node->right)
                                : lower_expr(c, arena, left_node->right);
                            if (cxpart_imag)
                                paddr_q = zc_cx_f128_part_addr(c, paddr_q, 1);
                            int prv_q = lower_expr(c, arena, node->right);
                            c->expr.is_128 = (rhs_ti_a &&
                                              rhs_ti_a->kind == TYPE_KIND_INT128) ? 1 : 0;
                            int val_q = zc_f128_convert_temp(c, prv_q, rhs_ti_a);
                            if (is_compound) {
                                uint32_t pcop_q = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                                                  node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                                                  node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                                                  node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
                                if (!pcop_q) {
                                    diag_report_error_at_token(c,
                                        "invalid operands to binary expression");
                                    c->expr.is_float = 0;
                                    *res = TEMP_NONE;
                                    return true;
                                }
                                const char *fn_q = pcop_q == TK_PLUS ? "__addtf3" :
                                                   pcop_q == TK_MINUS ? "__subtf3" :
                                                   pcop_q == TK_STAR ? "__multf3" : "__divtf3";
                                val_q = zc_emit_f128_binop(c, fn_q, paddr_q, val_q);
                            }
                            zc_copy_quad_obj(c, val_q, paddr_q);
                            c->expr.is_float = 0;
                            *res = zc_emit_f128_copy(c, paddr_q);
                            return true;
                        } else if (is_compound && pesz > 8) {
                            /* Wide part: leave to the wide/ext80 paths. */
                        } else {
                        /* Sprint 978: _Atomic _Complex operand: lower_expr
                         * yields the loaded value, not the object address;
                         * part stores must go through the lvalue address. */
                        bool cx_atomic = (cxati && (cxati->modifiers & TYPE_MOD_ATOMIC)) ||
                            (cxan && cxan->tag == NODE_IDENT &&
                             ((zero_cc_find_local(c, cxan->s.str) &&
                               zero_cc_find_local(c, cxan->s.str)->is_atomic) ||
                              (find_global_var(c, cxan->s.str) &&
                               find_global_var(c, cxan->s.str)->type.is_atomic)));
                        int paddr = cx_atomic
                            ? zero_cc_lower_lvalue_addr(c, arena, left_node->right)
                            : lower_expr(c, arena, left_node->right);
                        if (cxpart_imag) {
                            int po = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, po, (int)pesz);
                            int pa = zc_alloc_temp(c);
                            ir_emit_add(c, pa, paddr, po);
                            paddr = pa;
                        }
                        if (is_compound) {
                            uint32_t pcop = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                                            node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                                            node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                                            node->aux.op == TK_DIV_ASSIGN ? TK_SLASH :
                                            node->aux.op == TK_MOD_ASSIGN ? TK_PERCENT :
                                            node->aux.op == TK_AND_ASSIGN ? TK_AMP :
                                            node->aux.op == TK_OR_ASSIGN ? TK_PIPE :
                                            node->aux.op == TK_XOR_ASSIGN ? TK_CARET :
                                            node->aux.op == TK_SHL_ASSIGN ? TK_SHL :
                                            node->aux.op == TK_SHR_ASSIGN ? TK_SHR : 0;
                            if (pel_is_fp) {
                                if (pcop != TK_PLUS && pcop != TK_MINUS &&
                                    pcop != TK_STAR && pcop != TK_SLASH) {
                                    diag_report_error_at_token(c,
                                        "invalid operands to binary expression");
                                    c->expr.is_float = 0;
                                    *res = TEMP_NONE;
                                    return true;
                                }
                                int pold = zc_cx_load_fp_part(c, paddr, pesz, pel_half);
                                int prv = lower_expr(c, arena, node->right);
                                if (!c->expr.is_float)
                                    prv = zc_emit_int_to_double(c, prv, rhs_ti_a);
                                int pnv = zc_alloc_temp(c);
                                if (pcop == TK_PLUS) ir_emit_fadd(c, pnv, pold, prv);
                                else if (pcop == TK_MINUS) ir_emit_fsub(c, pnv, pold, prv);
                                else if (pcop == TK_STAR) ir_emit_fmul(c, pnv, pold, prv);
                                else ir_emit_fdiv(c, pnv, pold, prv);
                                pnv = lower_round_float_result(c, pnv, pel_ti);
                                zc_cx_store_fp_part(c, paddr, pnv, pesz, pel_half);
                                c->expr.is_float = 1;
                                c->expr.is_64 = 0;
                                *res = pnv;
                                return true;
                            }
                            bool pel_unsigned = pel_ti ? type_is_unsigned(pel_ti) :
                                                (pel_zt ? zero_cc_type_is_unsigned(pel_zt) : false);
                            int pold = zc_alloc_temp(c);
                            if (pesz == 1) ir_emit_load_byte(c, pold, paddr);
                            else if (pesz == 2) ir_emit_load_16(c, pold, paddr);
                            else if (pesz == 4) ir_emit_load_32(c, pold, paddr);
                            else ir_emit_deref(c, pold, paddr);
                            if (pel_ti) lower_extend_narrow(c, pold, pel_ti);
                            int prv = lower_expr(c, arena, node->right);
                            if (c->expr.is_float) {
                                int pt = zc_alloc_temp(c);
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = pt,
                                    .temp_src1 = prv, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                                prv = pt;
                            } else if (rhs_ti_a) {
                                lower_extend_narrow(c, prv, rhs_ti_a);
                            }
                            int pnv = zc_alloc_temp(c);
                            switch (pcop) {
                                case TK_PLUS: ir_emit_add(c, pnv, pold, prv); break;
                                case TK_MINUS: ir_emit_sub(c, pnv, pold, prv); break;
                                case TK_STAR: ir_emit_mul(c, pnv, pold, prv); break;
                                case TK_SLASH:
                                    zc_maybe_emit_div_zero_trap(c, arena, node, (uint32_t)prv);
                                    ir_emit_div(c, pnv, pold, prv);
                                    if (pel_unsigned) ir_mark_last_unsigned(c, 1);
                                    break;
                                case TK_PERCENT:
                                    zc_maybe_emit_rem_zero_trap(c, arena, node, (uint32_t)prv);
                                    ir_emit_mod(c, pnv, pold, prv);
                                    if (pel_unsigned) ir_mark_last_unsigned(c, 1);
                                    break;
                                case TK_AMP: ir_emit_and(c, pnv, pold, prv); break;
                                case TK_PIPE: ir_emit_or(c, pnv, pold, prv); break;
                                case TK_CARET: ir_emit_xor(c, pnv, pold, prv); break;
                                case TK_SHL:
                                    zc_maybe_emit_shift_count_trap(c, arena, node, (uint32_t)prv);
                                    ir_emit_shl(c, pnv, pold, prv);
                                    break;
                                default:
                                    zc_maybe_emit_shift_count_trap(c, arena, node, (uint32_t)prv);
                                    if (pel_unsigned) ir_emit_shr(c, pnv, pold, prv);
                                    else ir_emit_sar(c, pnv, pold, prv);
                                    break;
                            }
                            if (pel_ti) lower_extend_narrow(c, pnv, pel_ti);
                            if (pesz == 1) ir_emit_store_byte(c, pnv, paddr);
                            else if (pesz == 2) ir_emit_store_16(c, pnv, paddr);
                            else if (pesz == 4) ir_emit_store_32(c, pnv, paddr);
                            else ir_emit_store_64(c, pnv, paddr);
                            c->expr.is_float = 0;
                            *res = pnv;
                            return true;
                        }
                        int prv = lower_expr(c, arena, node->right);
                        if (pel_is_fp) {
                            if (c->expr.is_float) {
                                zc_cx_store_fp_part(c, paddr, prv, pesz, pel_half);
                                { *res = prv; return true; }
                            } else {
                                int pdv = zc_emit_int_to_double(c, prv, rhs_ti_a);
                                zc_cx_store_fp_part(c, paddr, pdv, pesz, pel_half);
                                c->expr.is_float = 1;
                                { *res = pdv; return true; }
                            }
                        } else {
                            int piv = prv;
                            if (c->expr.is_float) {
                                piv = zc_alloc_temp(c);
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = piv,
                                    .temp_src1 = prv, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                            }
                            if (pesz == 1) ir_emit_store_byte(c, piv, paddr);
                            else if (pesz == 2) ir_emit_store_16(c, piv, paddr);
                            else if (pesz == 4) ir_emit_store_32(c, piv, paddr);
                            else ir_emit_store_64(c, piv, paddr);
                            c->expr.is_float = 0;
                            { *res = piv; return true; }
                        }
                        }
                    }
                }
            }
            if (is_compound) return false;
            ZeroCCSym *cx_lsym = (left_node && left_node->tag == NODE_IDENT &&
                                  zero_cc_find_local(c, left_node->s.str))
                                     ? zero_cc_find_local(c, left_node->s.str) : NULL;
            const ZeroCCType *lhs_zt = cx_lsym ? &cx_lsym->type : NULL;
            if (!lhs_zt && left_node && left_node->tag == NODE_IDENT) {
                ZeroCCGlobalVar *gv = find_global_var(c, left_node->s.str);
                if (gv && zero_cc_type_is_complex(&gv->type)) {
                    lhs_zt = &gv->type;
                    lhs_cx = true;
                }
            }
            if (!lhs_ti && left_node && left_node->tag == NODE_INDEX) {
                ZeroCCASTNode *an = zero_cc_ast_get(arena, left_node->left);
                if (an && an->tag == NODE_IDENT) {
                    ZeroCCSym *asym = zero_cc_find_local(c, an->s.str);
                    if (asym && asym->type.base && zero_cc_type_is_complex(asym->type.base)) {
                        lhs_zt = asym->type.base;
                        lhs_cx = true;
                    } else {
                        ZeroCCGlobalVar *agv = find_global_var(c, an->s.str);
                        if (agv && agv->type.base && zero_cc_type_is_complex(agv->type.base)) {
                            lhs_zt = agv->type.base;
                            lhs_cx = true;
                        }
                    }
                }
            }
            if (!lhs_cx && !rhs_cx && cx_lsym && zero_cc_type_is_complex(&cx_lsym->type)) {
                lhs_cx = true;
            }
            /* Sprint 753: _Complex _Float16 ident/member typeinfo is the
             * element type, not TYPE_KIND_COMPLEX, so detect the complex
             * object from the symbol/member record instead. */
            const ZeroCCType *lhs_el_zt = NULL, *rhs_el_zt = NULL;
            if (!rhs_cx && node->right != AST_NULL) {
                ZeroCCASTNode *rn = zero_cc_ast_get(arena, node->right);
                if (rn && rn->tag == NODE_IDENT) {
                    ZeroCCSym *rs = zero_cc_find_local(c, rn->s.str);
                    ZeroCCGlobalVar *rg = rs ? NULL : find_global_var(c, rn->s.str);
                    const ZeroCCType *rt = rs ? &rs->type : rg ? &rg->type : NULL;
                    if (rt && zero_cc_type_is_complex(rt)) {
                        rhs_cx = true;
                        rhs_el_zt = rt->base;
                    }
                }
            }
            if (!lhs_cx && left_node && left_node->tag == NODE_MEMBER &&
                left_node->member_name) {
                ZeroCCASTNode *bn = zero_cc_ast_get(arena, left_node->left);
                if (bn && bn->tag == NODE_IDENT) {
                    ZeroCCSym *bs = zero_cc_find_local(c, bn->s.str);
                    ZeroCCGlobalVar *bg = bs ? NULL : find_global_var(c, bn->s.str);
                    const ZeroCCType *st = bs ? &bs->type : bg ? &bg->type : NULL;
                    if (st && st->tag == TYPE_PTR) st = st->base;
                    const ZeroCCStructMember *hm =
                        st ? zero_cc_type_find_member_info(st, left_node->member_name) : NULL;
                    if (hm && hm->is_complex) {
                        lhs_cx = true;
                        lhs_el_zt = hm->base;
                    }
                }
            }
            if (lhs_cx || rhs_cx) {
                const TypeInfo *lhs_el = (lhs_cx && lhs_ti && lhs_ti->kind == TYPE_KIND_COMPLEX && lhs_ti->details.array.base) ? lhs_ti->details.array.base : NULL;
                const TypeInfo *rhs_el = (rhs_cx && rhs_ti_a && rhs_ti_a->kind == TYPE_KIND_COMPLEX && rhs_ti_a->details.array.base) ? rhs_ti_a->details.array.base : NULL;
                if (!lhs_el_zt && lhs_zt) lhs_el_zt = lhs_zt->base;
                int lhs_half = lhs_el ? zc_cx_elem_half_ti(lhs_el) :
                               zc_cx_elem_half_zt(lhs_el_zt);
                int rhs_half = rhs_el ? zc_cx_elem_half_ti(rhs_el) :
                               zc_cx_elem_half_zt(rhs_el_zt);
                bool lhs_is_fp = lhs_el ? zc_cx_elem_fp_ti(lhs_el) :
                                 (lhs_el_zt ? zc_cx_elem_fp_zt(lhs_el_zt) :
                                  (lhs_zt ? zc_cx_elem_fp_zt(lhs_zt) : true));
                bool rhs_is_fp = rhs_el ? zc_cx_elem_fp_ti(rhs_el) :
                                 (rhs_el_zt ? zc_cx_elem_fp_zt(rhs_el_zt) : true);
                size_t lhs_esz = lhs_el ? type_size(lhs_el) :
                                 (lhs_el_zt ? lhs_el_zt->size :
                                  (lhs_zt ? (lhs_zt->base ? lhs_zt->base->size : lhs_zt->size) : 8));
                if (lhs_esz == 0) lhs_esz = 8;
                if (lhs_is_fp && lhs_half == 0 && lhs_esz != 4 && lhs_esz != 8 && lhs_esz != 16) lhs_esz = 8; /* LD stride 16 */
                size_t rhs_esz = rhs_el ? type_size(rhs_el) :
                                 (rhs_el_zt ? rhs_el_zt->size : 8);
                if (rhs_esz == 0) rhs_esz = 8;
                if (rhs_is_fp && rhs_half == 0 && rhs_esz != 4 && rhs_esz != 8 && rhs_esz != 16) rhs_esz = 8; /* LD stride 16 */

                int target_off = TEMP_NONE; /* local slot offset if LHS ident */
                int target_addr = TEMP_NONE;
                int member_off = !lhs_cx ? zero_cc_sroa_member_offset(c, arena, node->left) : TEMP_NONE;
                if (member_off != TEMP_NONE) {
                    target_off = member_off;
                } else if (cx_lsym && left_node->tag == NODE_IDENT) {
                    target_off = cx_lsym->stack_offset;
                } else if (left_node && left_node->tag == NODE_UNOP &&
                           (left_node->aux.op == '*' || left_node->aux.op == TK_STAR)) {
                    target_addr = lower_expr(c, arena, left_node->left);
                } else {
                    target_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target_addr == TEMP_NONE) {
                        goto zc_complex_assign_generic;
                    }
                }

                /* A same-width integer complex copy is two scalar pair
                 * loads followed by two pair stores on ILP32. Loading both
                 * components first also handles aliasing and self-copy. */
                if (zc_target_is_32bit(c) && lhs_cx && rhs_cx && !lhs_is_fp && !rhs_is_fp &&
                    lhs_esz == 8 && rhs_esz == 8) {
                    if (target_off != TEMP_NONE) {
                        target_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, target_addr, BE(c)->fp_reg, -target_off);
                    }
                    int src = lower_expr(c, arena, node->right);
                    int off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off, 8);
                    int src_im = zc_alloc_temp(c), dst_im = zc_alloc_temp(c);
                    ir_emit_add(c, src_im, src, off);
                    ir_emit_add(c, dst_im, target_addr, off);
                    int real = zc_alloc_temp(c), imag = zc_alloc_temp(c);
                    ir_emit_load64(c, real, src, 0);
                    ir_emit_load64(c, imag, src_im, 0);
                    ir_emit_store64(c, real, target_addr, 0);
                    ir_emit_store64(c, imag, dst_im, 0);
                    c->expr.is_float = 0;
                    c->expr.is_64 = 0;
                    *res = target_addr;
                    return true;
                }
                bool lhs_quad_cx = lhs_cx && lhs_is_fp && zc_rv_cx_quad_storage(c, lhs_esz);
                if (lhs_cx && lhs_is_fp &&
                    (zc_cx_f128_el_ti(c, lhs_el) ||
                     zc_cx_f128_el_zt(c, lhs_el_zt))) {
                    if (target_off != TEMP_NONE) {
                        target_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, target_addr, BE(c)->fp_reg, -target_off);
                    }
                    int value = lower_expr(c, arena, node->right);
                    zc_cx_f128_convert_store(c, target_addr, value, rhs_ti_a,
                                             c->expr.is_float);
                    *res = target_addr;
                    return true;
                }
                if (lhs_quad_cx && (!rhs_cx || (rhs_is_fp && rhs_esz == 16))) {
                    if (target_off != TEMP_NONE) {
                        target_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, target_addr, BE(c)->fp_reg, -target_off);
                    }
                    int value = lower_expr(c, arena, node->right);
                    if (rhs_cx) zc_emit_mem_copy(c, value, target_addr, 32);
                    else zc_init_rv_quad_complex(c, target_addr, zc_f128_convert_temp(c, value, rhs_ti_a));
                    c->expr.is_float = 0;
                    *res = target_addr;
                    return true;
                }

                ZcExprVal rval = lower_expr_val(c, arena, node->right);
                int rv = rval.temp;
                bool rv_is_float = rval.is_float;
                int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                if (rhs_cx) {
                    if (rval.cx_valid && (size_t)rval.cx_esz == rhs_esz) {
                        rh = rval.cx_rr;
                        li = rval.cx_ri;
                    } else if (rhs_is_fp) {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)rhs_esz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rv, o2);
                        rh = zc_cx_load_fp_part(c, rv, rhs_esz, rhs_half);
                        li = zc_cx_load_fp_part(c, a2, rhs_esz, rhs_half);
                    } else {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)rhs_esz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rv, o2);
                        if (rhs_esz == 1) { ir_emit_load_byte(c, rh, rv); ir_emit_load_byte(c, li, a2); }
                        else if (rhs_esz == 2) { ir_emit_load_16(c, rh, rv); ir_emit_load_16(c, li, a2); }
                        else if (rhs_esz == 4) { ir_emit_load_32(c, rh, rv); ir_emit_load_32(c, li, a2); }
                        else { ir_emit_deref(c, rh, rv); ir_emit_deref(c, li, a2); }
                        if (rhs_el) { lower_extend_narrow(c, rh, rhs_el); lower_extend_narrow(c, li, rhs_el); }
                        else if (rhs_esz < 8) { ir_emit_sext(c, rh, (int)rhs_esz); ir_emit_sext(c, li, (int)rhs_esz); }
                    }
                } else {
                    if (lhs_is_fp) {
                        if (zc_ti_is_quad(c, rhs_ti_a)) {
                            rh = c->tgt.isa == ISA_AARCH64 ? zc_cx_quad_to_double(c, rv)
                                                        : zc_emit_f128_to_double(c, rv);
                        } else if (rv_is_float) {
                            ir_emit_fmov(c, rh, (uint32_t)rv);
                        } else {
                            rh = zc_emit_int_to_double(c, rv, rhs_ti_a);
                        }
                        ir_emit_fmov_imm(c, (uint32_t)li, (int64_t)zc_rodata_double_offset(c, 0.0));
                    } else {
                        if (rv_is_float) {
                            rh = zc_alloc_temp(c);
                            ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = rh,
                                .temp_src1 = rv, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        } else {
                            rh = rv;
                        }
                        ir_emit_mov_imm(c, li, 0);
                    }
                }

                /* Convert (rh, li) from (rhs_is_fp, rhs_esz) to (lhs_is_fp, lhs_esz) */
                if (rhs_cx && rhs_is_fp && !lhs_is_fp) {
                    int irh = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                                       .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    int ili = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ili,
                                       .temp_src1 = li, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    rh = irh;
                    li = ili;
                } else if (rhs_cx && !rhs_is_fp && lhs_is_fp) {
                    int frh = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)frh, (uint32_t)rh);
                    int fli = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)fli, (uint32_t)li);
                    rh = frh;
                    li = fli;
                } else if (rhs_cx && !rhs_is_fp && !lhs_is_fp) {
                    if (lhs_el) { lower_extend_narrow(c, rh, lhs_el); lower_extend_narrow(c, li, lhs_el); }
                    else if (lhs_zt && lhs_zt->base) { lower_assign_conv_zt(c, rh, lhs_zt->base); lower_assign_conv_zt(c, li, lhs_zt->base); }
                    else if (lhs_esz < 8) { ir_emit_sext(c, rh, (int)lhs_esz); ir_emit_sext(c, li, (int)lhs_esz); }
                }
                if (lhs_cx) {
                    if (target_off != TEMP_NONE) {
                        int sa = zc_alloc_temp(c);
                        ir_emit_lea(c, sa, BE(c)->fp_reg, -target_off);
                        target_addr = sa;
                    }
                    if (lhs_is_fp) {
                        int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, (int)lhs_esz);
                        int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                        zc_cx_store_fp_part(c, target_addr, rh, lhs_esz, lhs_half);
                        zc_cx_store_fp_part(c, sa3, li, lhs_esz, lhs_half);
                    } else {
                        int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, (int)lhs_esz);
                        int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                        if (lhs_esz == 1) {
                            ir_emit_store_byte(c, rh, target_addr);
                            ir_emit_store_byte(c, li, sa3);
                        } else if (lhs_esz == 2) {
                            ir_emit_store_16(c, rh, target_addr);
                            ir_emit_store_16(c, li, sa3);
                        } else if (lhs_esz == 4) {
                            ir_emit_store_32(c, rh, target_addr);
                            ir_emit_store_32(c, li, sa3);
                        } else {
                            ir_emit_store_64(c, rh, target_addr);
                            ir_emit_store_64(c, li, sa3);
                        }
                    }
                    c->expr.is_float = 0;
                    { *res = target_addr; return true; }
                } else {
                    /* Scalar LHS = complex RHS: convert (real part, or
                     * either-part-nonzero for _Bool) and STORE it. This
                     * branch used to return the converted temp without
                     * storing, so `d = cx` left d unchanged. */
                    (void)rh; (void)li;
                    bool dst_fp = lhs_ti ? type_is_floating(lhs_ti)
                                  : (cx_lsym && (cx_lsym->type.tag == TYPE_FLOAT ||
                                                 cx_lsym->type.tag == TYPE_DOUBLE));
                    bool bf_bool = left_node &&
                        (left_node->flags & NODE_MEMBER_IS_BITFIELD) &&
                        ((left_node->aux.step >> 22) & 1) != 0;
                    bool dst_bool = bf_bool ||
                        (lhs_ti ? lhs_ti->kind == TYPE_KIND_BOOL
                                : (cx_lsym && cx_lsym->type.tag == TYPE_BOOL));
                    size_t dst_sz = bf_bool ? 1
                                    : lhs_ti ? type_size(lhs_ti)
                                    : (cx_lsym ? cx_lsym->type.size : 8);
                    bool dst_uns = lhs_ti ? type_is_unsigned(lhs_ti)
                                   : (cx_lsym && zero_cc_type_is_unsigned(&cx_lsym->type));
                    int stored = zc_complex_to_scalar(c, rv, rhs_ti_a,
                                                      dst_fp, dst_bool,
                                                      dst_sz, dst_uns);
                    if (left_node && (left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
                        int rt = stored;
                        int rif = c->expr.is_float;
                        int mres = TEMP_NONE;
                        if (zc_assign_member_store(c, arena, node, false, left_node,
                                                   &rt, &rif, 0, 0, 0, &mres)) {
                            *res = mres;
                            return true;
                        }
                    }
                    if (member_off != TEMP_NONE) {
                        /* Match the normal SROA member store and load width. */
                        if (dst_fp) ir_emit_fstore(c, (uint32_t)stored, TEMP_NONE, -member_off);
                        else ir_emit_store(c, stored, BE(c)->fp_reg, -member_off);
                        *res = stored;
                        return true;
                    }
                    if (target_off != TEMP_NONE) {
                        int sa = zc_alloc_temp(c);
                        ir_emit_lea(c, sa, BE(c)->fp_reg, -target_off);
                        target_addr = sa;
                    }
                    if (target_addr != TEMP_NONE) {
                        if (dst_fp) {
                            if (dst_sz == 4) ir_emit_vstoress(c, (uint32_t)target_addr, (uint32_t)stored);
                            else ir_emit_vstoresd(c, (uint32_t)target_addr, (uint32_t)stored);
                        } else {
                            if (dst_sz == 1) ir_emit_store_byte(c, stored, target_addr);
                            else if (dst_sz == 2) ir_emit_store_16(c, stored, target_addr);
                            else if (dst_sz == 4) ir_emit_store_32(c, stored, target_addr);
                            else ir_emit_store_64(c, stored, target_addr);
                        }
                    }
                    *res = stored;
                    return true;
                }
            }
            zc_complex_assign_generic:
        ;}
    return false;
}

bool zc_incdec_complex_part(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            ZeroCCASTNode *node, ZeroCCASTNode *operand,
                            int *res) {
    /* Sprint 931: GNU part-extractor and complex ++/--.
     * Prefix `++__imag__(c)` and parenthesized postfix
     * `(__imag__(c))++` modify the named half; unparenthesized
     * `__imag__(c)++` parses as `__imag__((c)++)`, so the complex
     * operand path below (real half +-1, postfix yields a copy of
     * the old object) gives the GCC result. Both shapes used to
     * fall through to the non-ident path, find no lvalue address
     * and silently do nothing (postfix __imag__ at -O0 then loaded
     * through TEMP_NONE and segfaulted). Wide parts (long double,
     * __int128) keep their existing ext80/wide paths. */
    {
        bool cxpart = false, cxpart_imag = false;
        ZeroCCASTNode *cal = (operand->tag == NODE_CALL)
                                 ? zero_cc_ast_get(arena, operand->left) : NULL;
        if (cal && cal->tag == NODE_IDENT && cal->s.str) {
            if (strcmp(cal->s.str, "__real") == 0 ||
                strcmp(cal->s.str, "__real__") == 0) cxpart = true;
            else if (strcmp(cal->s.str, "__imag") == 0 ||
                     strcmp(cal->s.str, "__imag__") == 0) {
                cxpart = true;
                cxpart_imag = true;
            }
        }
        ZeroCCASTNode *cxan = cxpart ? zero_cc_ast_get(arena, operand->right)
                                     : operand;
        if (cxpart && !zc_cxpart_operand_is_lvalue(cxan)) {
            diag_report_error_at_token(c,
                "lvalue required as increment/decrement operand");
            *res = TEMP_NONE;
            return true;
        }
        TypeInfo *cxati = cxan ? ast_node_get_typeinfo(c, cxan) : NULL;
        const TypeInfo *pel_ti = (cxati && cxati->kind == TYPE_KIND_COMPLEX)
                                     ? cxati->details.array.base : NULL;
        const ZeroCCType *pel_zt = NULL;
        if (!pel_ti && cxan && cxan->tag == NODE_IDENT && cxan->s.str) {
            ZeroCCSym *sym = zero_cc_find_local(c, cxan->s.str);
            if (sym && zero_cc_type_is_complex(&sym->type)) pel_zt = sym->type.base;
            else {
                ZeroCCGlobalVar *gv = find_global_var(c, cxan->s.str);
                if (gv && zero_cc_type_is_complex(&gv->type)) pel_zt = gv->type.base;
            }
        }
        if ((cxpart || pel_ti || pel_zt) && (cxati || pel_zt) &&
            !(cxati && (cxati->modifiers & TYPE_MOD_ATOMIC))) {
            size_t pesz = pel_ti ? type_size(pel_ti) : (pel_zt ? pel_zt->size : 8);
            if (pesz == 0) pesz = 8;
            int pel_half = pel_ti ? zc_cx_elem_half_ti(pel_ti)
                                  : zc_cx_elem_half_zt(pel_zt);
            bool pel_fp = pel_ti ? zc_cx_elem_fp_ti(pel_ti)
                                 : (pel_zt ? zc_cx_elem_fp_zt(pel_zt) : true);
            if (pel_fp && pel_half == 0 && pesz != 4 && pesz != 8 && pesz != 16)
                pesz = 8; /* LD stride 16 */
            if (pesz <= 8) {
                int base = cxpart ? lower_expr(c, arena, operand->right)
                                  : zero_cc_lower_lvalue_addr(c, arena, node->left);
                if (base != TEMP_NONE) {
                    int paddr = base;
                    if (cxpart && cxpart_imag) {
                        int po = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, po, (int)pesz);
                        paddr = zc_alloc_temp(c);
                        ir_emit_add(c, paddr, base, po);
                    }
                    int old_copy = TEMP_NONE;
                    if (!cxpart && (node->flags & 1)) {
                        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                        c->loc.stack_frame += (int32_t)(2 * pesz);
                        old_copy = zc_alloc_temp(c);
                        ir_emit_lea(c, old_copy, BE(c)->fp_reg,
                                    -c->loc.stack_frame);
                        zc_emit_mem_copy(c, base, old_copy, 2 * pesz);
                    }
                    int delta = (node->aux.op == TK_INC) ? 1 : -1;
                    if (pel_fp) {
                        int old_v = zc_cx_load_fp_part(c, paddr, pesz, pel_half);
                        int one_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_i, 1);
                        int one_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)one_i);
                        int nv = zc_alloc_temp(c);
                        if (delta > 0) ir_emit_fadd(c, nv, old_v, one_f);
                        else ir_emit_fsub(c, nv, old_v, one_f);
                        nv = lower_round_float_result(c, nv, pel_ti);
                        zc_cx_store_fp_part(c, paddr, nv, pesz, pel_half);
                        if (cxpart) {
                            c->expr.is_float = 1;
                            *res = (node->flags & 1) ? old_v : nv;
                                return true;
                        }
                    } else {
                        int old_v = zc_alloc_temp(c);
                        if (pesz == 1) ir_emit_load_byte(c, old_v, paddr);
                        else if (pesz == 2) ir_emit_load_16(c, old_v, paddr);
                        else if (pesz == 4) ir_emit_load_32(c, old_v, paddr);
                        else ir_emit_deref(c, old_v, paddr);
                        if (pel_ti) lower_extend_narrow(c, old_v, pel_ti);
                        int dt = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, dt, delta);
                        int nv = zc_alloc_temp(c);
                        ir_emit_add(c, nv, old_v, dt);
                        if (pel_ti) lower_extend_narrow(c, nv, pel_ti);
                        if (pesz == 1) ir_emit_store_byte(c, nv, paddr);
                        else if (pesz == 2) ir_emit_store_16(c, nv, paddr);
                        else if (pesz == 4) ir_emit_store_32(c, nv, paddr);
                        else ir_emit_store_64(c, nv, paddr);
                        if (cxpart) {
                            c->expr.is_float = 0;
                            *res = (node->flags & 1) ? old_v : nv;
                                return true;
                        }
                    }
                    c->expr.is_float = 0;
                    *res = (node->flags & 1) ? old_copy : base;
                            return true;
                }
            }
        }
    }
    return false;
}
