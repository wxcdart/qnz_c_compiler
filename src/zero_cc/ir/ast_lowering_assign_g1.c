#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ast_lowering_internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/ast_lowering_assign_internal.h"

/* Sprint 373: guard blocks split out of lower_expr_assign. Each returns true
 * and sets *res when it lowered the assignment; otherwise lowering continues. */

bool zc_assign_guard_g0(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {
        if (left_node && node->right != AST_NULL && !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
            TypeInfo *half_ti = ast_node_get_typeinfo(c, left_node);
            if (half_ti && half_ti->is_half && half_ti->kind == TYPE_KIND_SHORT) {
                int hr = lower_half_assign(c, arena, node, is_compound);
                if (hr != TEMP_NONE) { *res = hr; return true; }
            }
            if (half_ti && half_ti->is_bf16 && half_ti->kind == TYPE_KIND_SHORT) {
                int hr = lower_bf16_assign(c, arena, node, is_compound);
                if (hr != TEMP_NONE) { *res = hr; return true; }
            }
        }

        /* C23 decimal assignment (x86-64): a decimal LHS stores the
         * converted RHS in the width's value form (compound ops run as
         * decimal helper binops); a decimal RHS with a scalar LHS
         * converts out (compound ops run in decimal, per the usual
         * arithmetic conversions, and convert the result back). */
        if (zc_dec_active(c) && left_node && node->right != AST_NULL &&
            !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
            TypeInfo *lhs_ti_d = ast_node_get_typeinfo(c, left_node);
            ZeroCCASTNode *rhs_nd = zero_cc_ast_get(arena, node->right);
            TypeInfo *rhs_ti_d = rhs_nd ? ast_node_get_typeinfo(c, rhs_nd) : NULL;
            int lhs_w = zc_dec_width_ti(lhs_ti_d);
            if (!lhs_w && left_node->tag == NODE_IDENT) {
                ZeroCCSym *ls = zero_cc_find_local(c, left_node->s.str);
                ZeroCCGlobalVar *lg = left_node->s.str ? find_global_var(c, left_node->s.str) : NULL;
                if (ls) lhs_w = zc_dec_width_zt(&ls->type);
                else if (lg) lhs_w = zc_dec_width_zt(&lg->type);
            }
            int rhs_w = zc_dec_width_ti(rhs_ti_d);
            uint32_t cop_d = 0;
            if (is_compound) {
                cop_d = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                        node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                        node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                        node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
            }
            const char *opn_d = cop_d == TK_PLUS ? "add" : cop_d == TK_MINUS ? "sub" :
                                cop_d == TK_STAR ? "mul" : "div";
            if (lhs_w && (!is_compound || cop_d != 0)) {
                int target = zero_cc_lower_lvalue_addr_sroa(c, arena, node->left);
                if (target != TEMP_NONE) {
                    int val;
                    if (!is_compound) {
                        val = zc_dec_lower_value(c, arena, node->right, lhs_w);
                    } else if (lhs_w == 128) {
                        int rv = zc_dec_lower_value(c, arena, node->right, lhs_w);
                        val = zc_emit_dec_binop(c, lhs_w, opn_d, target, rv);
                    } else {
                        int cur = zc_alloc_temp(c);
                        if (lhs_w == 32) ir_emit_load_32(c, (uint32_t)cur, (uint32_t)target);
                        else ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)target);
                        int rv = zc_dec_lower_value(c, arena, node->right, lhs_w);
                        val = zc_emit_dec_binop(c, lhs_w, opn_d, cur, rv);
                    }
                    if (lhs_w == 32) ir_emit_store_32(c, (uint32_t)val, (uint32_t)target);
                    else if (lhs_w == 64) ir_emit_vstoresd(c, (uint32_t)target, (uint32_t)val);
                    else {
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, (uint32_t)t128, (uint32_t)val);
                        ir_emit_store128(c, (uint32_t)t128, (uint32_t)target);
                        val = target;
                    }
                    c->last_expr_is_float = (lhs_w == 64);
                    c->last_expr_is_128 = 0;
                    { *res = val; return true; }
                }
            }
            if (!lhs_w && rhs_w && lhs_ti_d &&
                (lhs_ti_d->kind == TYPE_KIND_BOOL || lhs_ti_d->kind == TYPE_KIND_CHAR ||
                 lhs_ti_d->kind == TYPE_KIND_SHORT || lhs_ti_d->kind == TYPE_KIND_INT ||
                 lhs_ti_d->kind == TYPE_KIND_LONG || lhs_ti_d->kind == TYPE_KIND_ENUM ||
                 lhs_ti_d->kind == TYPE_KIND_FLOAT || lhs_ti_d->kind == TYPE_KIND_DOUBLE) &&
                (!is_compound || cop_d != 0)) {
                int target = zero_cc_lower_lvalue_addr_sroa(c, arena, node->left);
                if (target != TEMP_NONE) {
                    int val;
                    if (!is_compound) {
                        int rv = lower_expr(c, arena, node->right);
                        val = zc_dec_to_value_ti(c, rv, rhs_w, lhs_ti_d);
                    } else {
                        int cur = zc_alloc_temp(c);
                        if (lhs_ti_d->kind == TYPE_KIND_FLOAT) {
                            ir_emit_vloadss(c, (uint32_t)cur, (uint32_t)target);
                            c->last_expr_is_float = 1;
                        } else if (lhs_ti_d->kind == TYPE_KIND_DOUBLE) {
                            ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)target);
                            c->last_expr_is_float = 1;
                        } else {
                            size_t lsz = type_size(lhs_ti_d);
                            if (lsz == 1) ir_emit_load_byte(c, (uint32_t)cur, (uint32_t)target);
                            else if (lsz == 2) ir_emit_load_16(c, (uint32_t)cur, (uint32_t)target);
                            else if (lsz == 4) ir_emit_load_32(c, (uint32_t)cur, (uint32_t)target);
                            else ir_emit_deref(c, (uint32_t)cur, (uint32_t)target);
                            lower_extend_narrow(c, cur, lhs_ti_d);
                            c->last_expr_is_float = 0;
                        }
                        int dlhs = zc_dec_from_value(c, cur, lhs_ti_d, rhs_w);
                        int drhs = zc_dec_lower_value(c, arena, node->right, rhs_w);
                        int dres = zc_emit_dec_binop(c, rhs_w, opn_d, dlhs, drhs);
                        val = zc_dec_to_value_ti(c, dres, rhs_w, lhs_ti_d);
                    }
                    if (lhs_ti_d->kind == TYPE_KIND_FLOAT) {
                        ir_emit_vstoress(c, (uint32_t)target, (uint32_t)val);
                    } else if (lhs_ti_d->kind == TYPE_KIND_DOUBLE) {
                        ir_emit_vstoresd(c, (uint32_t)target, (uint32_t)val);
                    } else {
                        size_t lsz = type_size(lhs_ti_d);
                        if (lsz == 1) ir_emit_store_byte(c, (uint32_t)val, (uint32_t)target);
                        else if (lsz == 2) ir_emit_store_16(c, (uint32_t)val, (uint32_t)target);
                        else if (lsz == 4) ir_emit_store_32(c, (uint32_t)val, (uint32_t)target);
                        else ir_emit_store_64(c, (uint32_t)val, (uint32_t)target);
                    }
                    c->last_expr_is_128 = 0;
                    { *res = val; return true; }
                }
            }
        }

        /* GNU __int128 (Sprint 109): assignment to a 128-bit scalar lvalue
         * (local, global, or element). Store the full 16 bytes. Compound ops
         * (+=, -=, *=, &=, |=, ^=) desugar to a 128-bit binop on the loaded
         * LHS and the RHS. */
        if (left_node && node->right != AST_NULL) {
            TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
            ZeroCCSym *lhs_sym = (left_node->tag == NODE_IDENT) ? zero_cc_find_local(c, left_node->s.str) : NULL;
            ZeroCCGlobalVar *lhs_gv = (left_node->tag == NODE_IDENT && left_node->s.str) ? find_global_var(c, left_node->s.str) : NULL;
            bool lhs_is128 = (lhs_ti && lhs_ti->kind == TYPE_KIND_INT128 && type_size(lhs_ti) == 16) ||
                             (lhs_sym && (lhs_sym->type.tag == TYPE_INT128 || lhs_sym->type.tag == TYPE_UINT128)) ||
                             (lhs_gv && (lhs_gv->type.tag == TYPE_INT128 || lhs_gv->type.tag == TYPE_UINT128));
            /* Bit-field members (Sprint 113): a 128-bit-typed field is a
             * sub-unit value - the raw 16-byte store would skip the
             * read-modify-write and clobber the field's neighbours. The
             * member-assignment path below does the field RMW. */
            if (lhs_is128 && left_node->flags & NODE_MEMBER_IS_BITFIELD) lhs_is128 = false;
            if (lhs_is128) {
                bool unsigned_ = lhs_ti ? type_is_unsigned(lhs_ti) :
                              (lhs_sym ? zero_cc_type_is_unsigned(&lhs_sym->type) :
                               (lhs_gv ? zero_cc_type_is_unsigned(&lhs_gv->type) : false));
                /* Decide whether the 128-bit path can handle this assignment:
                 * plain `=`, arithmetic/bitwise compounds (including
                 * div/mod via zc_emit_128_divmod), and shift compounds. */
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
                bool shift_op = (cop == TK_SHL || cop == TK_SHR);
                bool shift_const = !shift_op;
                if (shift_op) {
                    ZeroCCASTNode *rc = zero_cc_ast_get(arena, node->right);
                    shift_const = (rc && rc->tag == NODE_INT);
                }
                bool supported = !is_compound || cop != 0;
                if (supported) {
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val;
                        int val_is128 = 0;
                        if (!is_compound) {
                            val = lower_expr(c, arena, node->right);
                            val_is128 = c->last_expr_is_128;
                        } else if (shift_op && shift_const) {
                            int64_t N = zero_cc_ast_get(arena, node->right)->int_val;
                            int lv = lower_expr(c, arena, node->left);
                            int lv128 = c->last_expr_is_128;
                            if (!lv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, lv); else ir_emit_sext64_128(c, d, lv); lv = d; }
                            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, lv);
                            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, lv);
                            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                            if (N <= 0) { ir_emit_mov_reg(c, dlo, s_lo); ir_emit_mov_reg(c, dhi, s_hi); }
                            else zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, N, cop, !unsigned_);
                            val = zc_alloc_temp(c); ir_emit_mk128(c, val, dlo, dhi);
                            val_is128 = 1;
                        } else if (shift_op) {
                            /* Variable-count compound shift. */
                            int lv = lower_expr(c, arena, node->left);
                            int lv128 = c->last_expr_is_128;
                            int rv = lower_expr(c, arena, node->right);
                            if (!lv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, lv); else ir_emit_sext64_128(c, d, lv); lv = d; }
                            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, lv);
                            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, lv);
                            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                            zc_emit_128_shift_var(c, dlo, dhi, s_lo, s_hi, rv, cop, !unsigned_);
                            val = zc_alloc_temp(c); ir_emit_mk128(c, val, dlo, dhi);
                            val_is128 = 1;
                        } else {
                            int lv = lower_expr(c, arena, node->left);
                            int lv128 = c->last_expr_is_128;
                            int rv = lower_expr(c, arena, node->right);
                            int rv128 = c->last_expr_is_128;
                            if (!lv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, lv); else ir_emit_sext64_128(c, d, lv); lv = d; }
                            if (!rv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, rv); else ir_emit_sext64_128(c, d, rv); rv = d; }
                            if (cop == TK_SLASH || cop == TK_PERCENT) {
                                val = zc_emit_128_divmod(c, lv, rv, cop, unsigned_);
                            } else {
                                val = zc_alloc_temp(c);
                                switch (cop) {
                                    case TK_PLUS:  ir_emit_add128(c, val, lv, rv); break;
                                    case TK_MINUS: ir_emit_sub128(c, val, lv, rv); break;
                                    case TK_STAR:  ir_emit_mul128(c, val, lv, rv); break;
                                    case TK_AMP:   ir_emit_and128(c, val, lv, rv); break;
                                    case TK_PIPE:  ir_emit_or128(c, val, lv, rv);  break;
                                    case TK_CARET: ir_emit_xor128(c, val, lv, rv); break;
                                }
                            }
                            val_is128 = 1;  /* 128-bit binop result is GPR128 */
                        }
                        if (!val_is128) {
                            int d = zc_alloc_temp(c);
                            if (unsigned_) ir_emit_zext64_128(c, d, val); else ir_emit_sext64_128(c, d, val);
                            val = d;
                        }
                        ir_emit_store128(c, val, target);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 1;  /* the stored value is 128-bit */
                        { *res = val; return true; }
                    }
                }
            }
        }

        /* __float128 assignment (quad model, x86-64): the value is an
         * address-form 16-byte object; assignment is a 16-byte copy
         * into the lvalue. Compound ops desugar to a helper-call binop
         * on the current object and the converted RHS. */
        if (zc_f128_active(c) && left_node && node->right != AST_NULL &&
            !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
            TypeInfo *lhs_ti_q = ast_node_get_typeinfo(c, left_node);
            ZeroCCSym *lhs_sym_q = (left_node->tag == NODE_IDENT) ? zero_cc_find_local(c, left_node->s.str) : NULL;
            ZeroCCGlobalVar *lhs_gv_q = (left_node->tag == NODE_IDENT && left_node->s.str) ? find_global_var(c, left_node->s.str) : NULL;
            bool lhs_is_q = (lhs_ti_q && lhs_ti_q->is_float128) ||
                            (lhs_sym_q && lhs_sym_q->type.is_float128) ||
                            (lhs_gv_q && lhs_gv_q->type.is_float128);
            if (lhs_is_q) {
                uint32_t cop_q = 0;
                if (is_compound) {
                    cop_q = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                            node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                            node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                            node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
                }
                if (!is_compound || cop_q != 0) {
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val_addr;
                        if (!is_compound) {
                            val_addr = zc_f128_lower_value(c, arena, node->right);
                        } else {
                            const char *fn = cop_q == TK_PLUS ? "__addtf3" :
                                             cop_q == TK_MINUS ? "__subtf3" :
                                             cop_q == TK_STAR ? "__multf3" : "__divtf3";
                            int rv = zc_f128_lower_value(c, arena, node->right);
                            val_addr = zc_emit_f128_binop(c, fn, target, rv);
                        }
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, val_addr);
                        ir_emit_store128(c, t128, target);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        { *res = target; return true; }
                    }
                }
            }
        }

        /* __float128 RHS with a non-quad scalar LHS (quad model,
         * x86-64): the RHS is an address-form object; convert it to
         * the LHS type's value form and store that (the generic paths
         * would store the object's address). Compound ops run in quad
         * - the usual arithmetic conversions promote the LHS - and
         * convert the result back. */
        if (zc_f128_active(c) && left_node && node->right != AST_NULL &&
            !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
            ZeroCCASTNode *rhs_nq = zero_cc_ast_get(arena, node->right);
            TypeInfo *rhs_ti_q = rhs_nq ? ast_node_get_typeinfo(c, rhs_nq) : NULL;
            TypeInfo *lhs_ti_s = ast_node_get_typeinfo(c, left_node);
            bool lhs_scalar = lhs_ti_s && !lhs_ti_s->is_float128 &&
                !lhs_ti_s->is_half && !lhs_ti_s->is_bf16 &&
                (lhs_ti_s->kind == TYPE_KIND_BOOL || lhs_ti_s->kind == TYPE_KIND_CHAR ||
                 lhs_ti_s->kind == TYPE_KIND_SHORT || lhs_ti_s->kind == TYPE_KIND_INT ||
                 lhs_ti_s->kind == TYPE_KIND_LONG || lhs_ti_s->kind == TYPE_KIND_ENUM ||
                 lhs_ti_s->kind == TYPE_KIND_FLOAT || lhs_ti_s->kind == TYPE_KIND_DOUBLE);
            if (rhs_ti_q && rhs_ti_q->is_float128 && lhs_scalar) {
                uint32_t cop_q = 0;
                if (is_compound) {
                    cop_q = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                            node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                            node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                            node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
                }
                if (!is_compound || cop_q != 0) {
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val;
                        if (!is_compound) {
                            int obj = zc_f128_lower_value(c, arena, node->right);
                            val = zc_f128_convert_from_ti(c, obj, lhs_ti_s);
                        } else {
                            const char *fn = cop_q == TK_PLUS ? "__addtf3" :
                                             cop_q == TK_MINUS ? "__subtf3" :
                                             cop_q == TK_STAR ? "__multf3" : "__divtf3";
                            int cur = zc_alloc_temp(c);
                            if (lhs_ti_s->kind == TYPE_KIND_FLOAT) {
                                ir_emit_vloadss(c, (uint32_t)cur, (uint32_t)target);
                                c->last_expr_is_float = 1;
                            } else if (lhs_ti_s->kind == TYPE_KIND_DOUBLE) {
                                ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)target);
                                c->last_expr_is_float = 1;
                            } else {
                                size_t lsz = type_size(lhs_ti_s);
                                if (lsz == 1) ir_emit_load_byte(c, (uint32_t)cur, (uint32_t)target);
                                else if (lsz == 2) ir_emit_load_16(c, (uint32_t)cur, (uint32_t)target);
                                else if (lsz == 4) ir_emit_load_32(c, (uint32_t)cur, (uint32_t)target);
                                else ir_emit_deref(c, (uint32_t)cur, (uint32_t)target);
                                lower_extend_narrow(c, cur, lhs_ti_s);
                                c->last_expr_is_float = 0;
                            }
                            int qlhs = zc_f128_convert_temp(c, cur, lhs_ti_s);
                            int qrhs = zc_f128_lower_value(c, arena, node->right);
                            int qres = zc_emit_f128_binop(c, fn, qlhs, qrhs);
                            val = zc_f128_convert_from_ti(c, qres, lhs_ti_s);
                        }
                        if (lhs_ti_s->kind == TYPE_KIND_FLOAT) {
                            ir_emit_vstoress(c, (uint32_t)target, (uint32_t)val);
                        } else if (lhs_ti_s->kind == TYPE_KIND_DOUBLE) {
                            ir_emit_vstoresd(c, (uint32_t)target, (uint32_t)val);
                        } else {
                            size_t lsz = type_size(lhs_ti_s);
                            if (lsz == 1) ir_emit_store_byte(c, (uint32_t)val, (uint32_t)target);
                            else if (lsz == 2) ir_emit_store_16(c, (uint32_t)val, (uint32_t)target);
                            else if (lsz == 4) ir_emit_store_32(c, (uint32_t)val, (uint32_t)target);
                            else ir_emit_store_64(c, (uint32_t)val, (uint32_t)target);
                        }
                        c->last_expr_is_128 = 0;
                        { *res = val; return true; }
                    }
                }
            }
        }
    return false;
}

bool zc_assign_guard_g1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {

        /* Sprint 170 (rv32 i64): assignment to a 64-bit scalar lvalue (local,
         * global, or element). Store the full 8 bytes as a (lo,hi) GPR64 pair.
         * Compound ops (+= -= *= &= |= ^= <<= >>=) desugar to a 64-bit binop
         * on the loaded LHS and the RHS; div/mod are Phase 3 (libgcc). */
        if (zc_target_is_32bit(c) && left_node && node->right != AST_NULL) {
            TypeInfo *lhs_ti64 = ast_node_get_typeinfo(c, left_node);
            ZeroCCSym *lhs_sym64 = (left_node->tag == NODE_IDENT) ? zero_cc_find_local(c, left_node->s.str) : NULL;
            ZeroCCGlobalVar *lhs_gv64 = (left_node->tag == NODE_IDENT && left_node->s.str) ? find_global_var(c, left_node->s.str) : NULL;
            bool lhs_is64 = (lhs_ti64 && lhs_ti64->kind == TYPE_KIND_LONG && type_size(lhs_ti64) == 8) ||
                            (lhs_sym64 && (lhs_sym64->type.tag == TYPE_INT64 || lhs_sym64->type.tag == TYPE_UINT64)) ||
                            (lhs_gv64 && (lhs_gv64->type.tag == TYPE_INT64 || lhs_gv64->type.tag == TYPE_UINT64));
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
                        if (!is_compound) {
                            val = zc_operand_to64(c, arena, node->right);
                        } else {
                            int lv = zc_operand_to64(c, arena, node->left);
                            int rv;
                            if (shift64) {
                                /* shift count is 32-bit (trunc a 64-bit count) */
                                rv = lower_expr(c, arena, node->right);
                                if (c->last_expr_is_64) {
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
                        c->last_expr_is_float = 0;
                        c->last_expr_is_64 = 1;  /* the stored value is 64-bit */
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
                c->last_expr_is_float = 0;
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
            ZeroCCSym *cx_lsym_c = (left_node && left_node->tag == NODE_IDENT &&
                                    zero_cc_find_local(c, left_node->s.str))
                                       ? zero_cc_find_local(c, left_node->s.str) : NULL;
            bool lhs_cx_c = (lhs_ti_c && lhs_ti_c->kind == TYPE_KIND_COMPLEX);
            if (!lhs_cx_c && cx_lsym_c && zero_cc_type_is_complex(&cx_lsym_c->type)) {
                lhs_cx_c = true;
            }
            uint32_t cop_c = node->aux.op == TK_ADD_ASSIGN ? TK_PLUS :
                             node->aux.op == TK_SUB_ASSIGN ? TK_MINUS :
                             node->aux.op == TK_MUL_ASSIGN ? TK_STAR :
                             node->aux.op == TK_DIV_ASSIGN ? TK_SLASH : 0;
            if (lhs_cx_c && cop_c != 0 && node->right != AST_NULL) {
                const TypeInfo *el_ti_c = (lhs_ti_c && lhs_ti_c->kind == TYPE_KIND_COMPLEX) ? lhs_ti_c->details.array.base : NULL;
                const ZeroCCType *el_zt_c = (cx_lsym_c && zero_cc_type_is_complex(&cx_lsym_c->type)) ? cx_lsym_c->type.base : NULL;
                size_t esz_c = el_ti_c ? type_size(el_ti_c) : (el_zt_c ? el_zt_c->size : 8);
                if (esz_c == 0) esz_c = 8;
                bool is_fp_c = el_ti_c ? type_is_floating(el_ti_c) :
                               (el_zt_c ? (el_zt_c->tag == TYPE_FLOAT || el_zt_c->tag == TYPE_DOUBLE) : true);
                if (is_fp_c && esz_c != 4 && esz_c != 8) esz_c = 8;
                int target_off = TEMP_NONE, target_addr = TEMP_NONE;
                if (cx_lsym_c && left_node->tag == NODE_IDENT) {
                    target_off = cx_lsym_c->stack_offset;
                } else if (left_node->tag == NODE_UNOP &&
                           (left_node->aux.op == '*' || left_node->aux.op == TK_STAR)) {
                    target_addr = lower_expr(c, arena, left_node->left);
                } else if (left_node->tag == NODE_MEMBER) {
                    target_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                }
                if (target_off != TEMP_NONE || target_addr != TEMP_NONE) {
                    ASTRef syn_ref = zero_cc_ast_alloc_node(arena, NODE_BINOP);
                    ZeroCCASTNode *syn = zero_cc_ast_get(arena, syn_ref);
                    syn->aux.op = cop_c;
                    syn->line = node->line;
                    syn->col = node->col;
                    syn->left = node->left;
                    syn->right = node->right;
                    ast_node_set_typeinfo(c, syn, lhs_ti_c);
                    int res_addr = lower_expr(c, arena, syn_ref);

                    int rhc = zc_alloc_temp(c), lic = zc_alloc_temp(c);
                    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)esz_c);
                    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, res_addr, o2);
                    if (is_fp_c) {
                        if (esz_c == 4) {
                            ir_emit_vloadss(c, rhc, (uint32_t)res_addr);
                            ir_emit_vloadss(c, lic, (uint32_t)a2);
                        } else {
                            ir_emit_vloadsd(c, rhc, (uint32_t)res_addr);
                            ir_emit_vloadsd(c, lic, (uint32_t)a2);
                        }
                    } else {
                        if (esz_c == 1) {
                            ir_emit_load_byte(c, rhc, res_addr);
                            ir_emit_load_byte(c, lic, a2);
                        } else if (esz_c == 2) {
                            ir_emit_load_16(c, rhc, res_addr);
                            ir_emit_load_16(c, lic, a2);
                        } else if (esz_c == 4) {
                            ir_emit_load_32(c, rhc, res_addr);
                            ir_emit_load_32(c, lic, a2);
                        } else {
                            ir_emit_deref(c, rhc, res_addr);
                            ir_emit_deref(c, lic, a2);
                        }
                    }
                    if (target_off != TEMP_NONE) {
                        int sa = zc_alloc_temp(c);
                        ir_emit_lea(c, sa, BE(c)->fp_reg, -target_off);
                        target_addr = sa;
                    }
                    if (is_fp_c) {
                        if (esz_c == 4) {
                            ir_emit_vstoress(c, target_addr, (uint32_t)rhc);
                            int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, 4);
                            int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                            ir_emit_vstoress(c, sa3, (uint32_t)lic);
                        } else {
                            ir_emit_vstoresd(c, target_addr, (uint32_t)rhc);
                            int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, 8);
                            int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                            ir_emit_vstoresd(c, sa3, (uint32_t)lic);
                        }
                    } else {
                        int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, (int)esz_c);
                        int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                        if (esz_c == 1) {
                            ir_emit_store_byte(c, rhc, target_addr);
                            ir_emit_store_byte(c, lic, sa3);
                        } else if (esz_c == 2) {
                            ir_emit_store_16(c, rhc, target_addr);
                            ir_emit_store_16(c, lic, sa3);
                        } else if (esz_c == 4) {
                            ir_emit_store_32(c, rhc, target_addr);
                            ir_emit_store_32(c, lic, sa3);
                        } else {
                            ir_emit_store_64(c, rhc, target_addr);
                            ir_emit_store_64(c, lic, sa3);
                        }
                    }
                    c->last_expr_is_float = 0;
                    int zt = zc_alloc_temp(c); ir_emit_mov_imm(c, zt, 0);
                    { *res = zt; return true; }
                }
            }
        }

        /* C99 complex assignment:
         *  - LHS complex local, RHS complex: copy the two halves
         *  - LHS complex local, RHS scalar: real = rhs, imag = 0
         *  - LHS scalar, RHS complex: lhs = real half of rhs
         *  - LHS complex via *ptr: store the halves at the target
         * Complex values are address-form (16 bytes, real first). */
        if (!is_compound) {
            TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
            TypeInfo *rhs_ti_a = ast_node_get_typeinfo(c,
                (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL);
            bool lhs_cx = (lhs_ti && lhs_ti->kind == TYPE_KIND_COMPLEX);
            bool rhs_cx = (rhs_ti_a && rhs_ti_a->kind == TYPE_KIND_COMPLEX);
            /* GNU part-extractor lvalue: `__real__ a = 9;` / `__imag__ a = 42;`
             * (desugared to `__real__(a) = 9`). Store the RHS scalar into
             * the corresponding half of the complex object. */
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
                        bool pel_is_fp = pel_ti ? type_is_floating(pel_ti) :
                                         (pel_zt ? (pel_zt->tag == TYPE_FLOAT || pel_zt->tag == TYPE_DOUBLE) : true);
                        if (pel_is_fp && pesz != 4 && pesz != 8) pesz = 8;
                        int paddr = lower_expr(c, arena, left_node->right);
                        if (cxpart_imag) {
                            int po = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, po, (int)pesz);
                            int pa = zc_alloc_temp(c);
                            ir_emit_add(c, pa, paddr, po);
                            paddr = pa;
                        }
                        int prv = lower_expr(c, arena, node->right);
                        if (pel_is_fp) {
                            if (c->last_expr_is_float) {
                                if (pesz == 4) ir_emit_vstoress(c, (uint32_t)paddr, (uint32_t)prv);
                                else ir_emit_vstoresd(c, (uint32_t)paddr, (uint32_t)prv);
                                { *res = prv; return true; }
                            } else {
                                int pdv = zc_emit_int_to_double(c, prv, rhs_ti_a);
                                if (pesz == 4) ir_emit_vstoress(c, (uint32_t)paddr, (uint32_t)pdv);
                                else ir_emit_vstoresd(c, (uint32_t)paddr, (uint32_t)pdv);
                                c->last_expr_is_float = 1;
                                { *res = pdv; return true; }
                            }
                        } else {
                            int piv = prv;
                            if (c->last_expr_is_float) {
                                piv = zc_alloc_temp(c);
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = piv,
                                    .temp_src1 = prv, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                            }
                            if (pesz == 1) ir_emit_store_byte(c, piv, paddr);
                            else if (pesz == 2) ir_emit_store_16(c, piv, paddr);
                            else if (pesz == 4) ir_emit_store_32(c, piv, paddr);
                            else ir_emit_store_64(c, piv, paddr);
                            c->last_expr_is_float = 0;
                            { *res = piv; return true; }
                        }
                    }
                }
            }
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
            if (lhs_cx || rhs_cx) {
                const TypeInfo *lhs_el = (lhs_cx && lhs_ti && lhs_ti->details.array.base) ? lhs_ti->details.array.base : NULL;
                const TypeInfo *rhs_el = (rhs_cx && rhs_ti_a && rhs_ti_a->details.array.base) ? rhs_ti_a->details.array.base : NULL;
                bool lhs_is_fp = lhs_el ? type_is_floating(lhs_el) :
                                 (lhs_zt ? ((lhs_zt->base ? lhs_zt->base->tag : lhs_zt->tag) == TYPE_FLOAT ||
                                            (lhs_zt->base ? lhs_zt->base->tag : lhs_zt->tag) == TYPE_DOUBLE) : true);
                bool rhs_is_fp = rhs_el ? type_is_floating(rhs_el) : true;
                size_t lhs_esz = lhs_el ? type_size(lhs_el) : (lhs_zt ? (lhs_zt->base ? lhs_zt->base->size : lhs_zt->size) : 8);
                if (lhs_esz == 0) lhs_esz = 8;
                if (lhs_is_fp && lhs_esz != 4 && lhs_esz != 8) lhs_esz = 8;
                size_t rhs_esz = rhs_el ? type_size(rhs_el) : 8;
                if (rhs_esz == 0) rhs_esz = 8;
                if (rhs_is_fp && rhs_esz != 4 && rhs_esz != 8) rhs_esz = 8;

                int target_off = TEMP_NONE; /* local slot offset if LHS ident */
                int target_addr = TEMP_NONE;
                if (cx_lsym && left_node->tag == NODE_IDENT) {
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

                int rv = lower_expr(c, arena, node->right);
                bool rv_is_float = c->last_expr_is_float;
                int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                if (rhs_cx) {
                    if (c->last_cx_valid && (size_t)c->last_cx_esz == rhs_esz) {
                        rh = c->last_cx_rr;
                        li = c->last_cx_ri;
                        c->last_cx_valid = 0;
                    } else if (rhs_is_fp) {
                        if (rhs_esz == 4) { ir_emit_vloadss(c, rh, (uint32_t)rv); int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, 4); int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rv, o2); ir_emit_vloadss(c, li, (uint32_t)a2); }
                        else { ir_emit_vloadsd(c, rh, (uint32_t)rv); int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, 8); int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rv, o2); ir_emit_vloadsd(c, li, (uint32_t)a2); }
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
                        if (rv_is_float) {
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
                        if (lhs_esz == 4) {
                            ir_emit_vstoress(c, target_addr, (uint32_t)rh);
                            int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, 4);
                            int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                            ir_emit_vstoress(c, sa3, (uint32_t)li);
                        } else {
                            ir_emit_vstoresd(c, target_addr, (uint32_t)rh);
                            int sa2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sa2, 8);
                            int sa3 = zc_alloc_temp(c); ir_emit_add(c, sa3, target_addr, sa2);
                            ir_emit_vstoresd(c, sa3, (uint32_t)li);
                        }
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
                    c->last_expr_is_float = 0;
                    { *res = target_addr; return true; }
                } else {
                    /* scalar LHS = complex RHS: real half */
                    (void)li;
                    if (lhs_ti && (lhs_ti->kind == TYPE_KIND_FLOAT || lhs_ti->kind == TYPE_KIND_DOUBLE)) {
                        if (rhs_is_fp) {
                            c->last_expr_is_float = 1;
                            { *res = rh; return true; }
                        } else {
                            int fd = zc_alloc_temp(c);
                            ir_emit_cvtsi2sd(c, (uint32_t)fd, (uint32_t)rh);
                            c->last_expr_is_float = 1;
                            { *res = fd; return true; }
                        }
                    }
                    /* integral LHS */
                    if (rhs_is_fp) {
                        int zt2 = zc_alloc_temp(c);
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = zt2,
                            .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        c->last_expr_is_float = 0;
                        { *res = zt2; return true; }
                    } else {
                        c->last_expr_is_float = 0;
                        { *res = rh; return true; }
                    }
                }
            }
            zc_complex_assign_generic:
        ;}
    return false;
}

bool zc_assign_guard_g2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {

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

            ir_emit_asan_check(c, (uint32_t)ptr_temp, (uint32_t)p_size, 1);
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
                    c->last_expr_is_float = 0;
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
                c->last_expr_is_float = 0;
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
                        } else if (c->last_expr_is_float) {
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
                        case TK_SHR_ASSIGN: ir_emit_shr(c, res, cur, rvl); break;
                        default: res = rvl; break;
                    }
                    if (elsz == 1) ir_emit_store_byte(c, res, laddr);
                    else if (elsz == 2) ir_emit_store_16(c, res, laddr);
                    else if (elsz == 4) ir_emit_store_32(c, res, laddr);
                    else ir_emit_store_64(c, res, laddr);
                }
                final_val = zc_alloc_temp(c);
                ir_emit_mov_imm(c, final_val, 0);
                c->last_expr_is_float = 0;
                { *res = final_val; return true; }
            }
            if (is_compound) {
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
                    c->last_expr_is_float = 1;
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
                        case TK_SHR_ASSIGN: ir_emit_shr(c, op_res, curr_val, right_temp); break;
                        default: op_res = right_temp; break;
                    }
                    final_val = op_res;
                }
            }
            if (!c->last_expr_is_float && !is_compound &&
                target_ti && type_is_floating(target_ti)) {
                /* C11 6.5.16.1: `*p = <int>` into a float/double pointee
                 * must convert before the FP store (c-torture pr47538). */
                int cvt_t = zc_alloc_temp(c);
                cvt_t = zc_emit_int_to_double_node(c, arena, node->right, final_val, zc_node_is_f32(c, node));
                final_val = cvt_t;
                c->last_expr_is_float = 1;
            }
            if (c->last_expr_is_float) {
                if (p_size == 4) ir_emit_vstoress(c, (uint32_t)ptr_temp, (uint32_t)final_val);
                else ir_emit_vstoresd(c, (uint32_t)ptr_temp, (uint32_t)final_val);
                c->last_expr_is_float = 1;
            } else if (target_ti && type_is_vector(target_ti)) {
                /* Vector target: the RHS is in address form (binop temp,
                 * compound literal, local decay, call result); copy the
                 * 8-byte chunk(s) through the address. */
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->last_expr_is_float = 0;
            } else if (p_size <= 8 && !is_compound &&
                       target_ti && (target_ti->kind == TYPE_KIND_STRUCT || target_ti->kind == TYPE_KIND_UNION) &&
                       ast_expr_is_struct_addr(c, arena, node->right)) {
                /* Struct member RHS (`*tp = q->d`, d <= 8B) lowers to the
                 * member's address - copy through it, don't store the
                 * pointer value. */
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->last_expr_is_float = 0;
            } else if (p_size <= 8) {
                if (p_size == 1) ir_emit_store_byte(c, final_val, ptr_temp);
                else if (p_size == 2) ir_emit_store_16(c, final_val, ptr_temp);
                else if (p_size == 4) ir_emit_store_32(c, final_val, ptr_temp);
                else ir_emit_store_64(c, final_val, ptr_temp);
                c->last_expr_is_float = 0;
            } else if (p_size > 8 && !is_compound) {
                zero_cc_emit_struct_copy_to_addr(c, arena, ptr_temp, p_size, node->right, right_temp);
                c->last_expr_is_float = 0;
                /* The assignment expression's value is its destination:
                 * report the pointee's address (chained `*p = *q = r` etc.
                 * copy from there). */
                final_val = ptr_temp;
            }
            if (!c->last_expr_is_float) {
                lower_extend_narrow(c, final_val, target_ti);
            }
            { *res = final_val; return true; }
        }

    return false;
}
