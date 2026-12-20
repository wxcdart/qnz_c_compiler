#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"
#include "zero_cc/ir/lowering/x87_ext80_value.h"

/* Sprint 769: __int128 compound-assign with an FP RHS follows the usual
 * arithmetic conversions: the LHS converts to double, the operation is
 * FP, and the result converts back (so `x += 2^70` loses the low bits
 * exactly as GCC does). */
static int zc_i128_fp_compound(ZeroCCCompiler *c, int lhs_fp, int rv, uint32_t cop) {
    int r = zc_alloc_temp(c);
    switch (cop) {
        case TK_PLUS:  ir_emit_fadd(c, (uint32_t)r, (uint32_t)lhs_fp, (uint32_t)rv); break;
        case TK_MINUS: ir_emit_fsub(c, (uint32_t)r, (uint32_t)lhs_fp, (uint32_t)rv); break;
        case TK_STAR:  ir_emit_fmul(c, (uint32_t)r, (uint32_t)lhs_fp, (uint32_t)rv); break;
        default:       ir_emit_fdiv(c, (uint32_t)r, (uint32_t)lhs_fp, (uint32_t)rv); break;
    }
    return r;
}
static bool zc_i128_fp_cop(uint32_t cop) {
    return cop == TK_PLUS || cop == TK_MINUS || cop == TK_STAR || cop == TK_SLASH;
}

/* Sprint 378/379: decimal, 128-bit and float128 assignments, split out of lower_expr_assign. Returns true when it lowered the assignment. */

bool zc_assign_wide_scalar(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *res) {
        if (left_node && node->right != AST_NULL && !(left_node->flags & NODE_MEMBER_IS_BITFIELD)) {
            TypeInfo *half_ti = ast_node_get_typeinfo(c, left_node);
            /* Sprint 753: a _Complex _Float16 member's typeinfo is its
             * element, so this scalar-half path would intercept the
             * complex assignment and convert the RHS object's address.
             * A complex RHS belongs to the complex assign path (which
             * also handles scalar-half LHS = complex RHS). */
            ZeroCCASTNode *half_rhs = zero_cc_ast_get(arena, node->right);
            TypeInfo *half_rhs_ti = half_rhs ? ast_node_get_typeinfo(c, half_rhs) : NULL;
            bool half_rhs_cx = half_rhs_ti && half_rhs_ti->kind == TYPE_KIND_COMPLEX;
            if (!half_rhs_cx && half_rhs && half_rhs->tag == NODE_IDENT) {
                ZeroCCSym *hs = zero_cc_find_local(c, half_rhs->s.str);
                ZeroCCGlobalVar *hg = hs ? NULL : find_global_var(c, half_rhs->s.str);
                if ((hs && zero_cc_type_is_complex(&hs->type)) ||
                    (hg && zero_cc_type_is_complex(&hg->type)))
                    half_rhs_cx = true;
            }
            if (!half_rhs_cx && left_node->tag == NODE_MEMBER && left_node->member_name) {
                ZeroCCASTNode *hb = zero_cc_ast_get(arena, left_node->left);
                if (hb && hb->tag == NODE_IDENT) {
                    ZeroCCSym *bs = zero_cc_find_local(c, hb->s.str);
                    ZeroCCGlobalVar *bg = bs ? NULL : find_global_var(c, hb->s.str);
                    const ZeroCCType *st = bs ? &bs->type : bg ? &bg->type : NULL;
                    if (st && st->tag == TYPE_PTR) st = st->base;
                    const ZeroCCStructMember *hm =
                        st ? zero_cc_type_find_member_info(st, left_node->member_name) : NULL;
                    if (hm && hm->is_complex) half_rhs_cx = true;
                }
            }
            if (!half_rhs_cx && half_ti && half_ti->is_half && half_ti->kind == TYPE_KIND_SHORT) {
                int hr = lower_half_assign(c, arena, node, is_compound);
                if (hr != TEMP_NONE) { *res = hr; return true; }
            }
            if (!half_rhs_cx && half_ti && half_ti->is_bf16 && half_ti->kind == TYPE_KIND_SHORT) {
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
                    c->expr.is_float = (lhs_w == 64);
                    c->expr.is_128 = 0;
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
                            c->expr.is_float = 1;
                        } else if (lhs_ti_d->kind == TYPE_KIND_DOUBLE) {
                            ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)target);
                            c->expr.is_float = 1;
                        } else {
                            size_t lsz = type_size(lhs_ti_d);
                            if (lsz == 1) ir_emit_load_byte(c, (uint32_t)cur, (uint32_t)target);
                            else if (lsz == 2) ir_emit_load_16(c, (uint32_t)cur, (uint32_t)target);
                            else if (lsz == 4) ir_emit_load_32(c, (uint32_t)cur, (uint32_t)target);
                            else ir_emit_deref(c, (uint32_t)cur, (uint32_t)target);
                            lower_extend_narrow(c, cur, lhs_ti_d);
                            c->expr.is_float = 0;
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
                    c->expr.is_128 = 0;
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
                /* Sprint 809: 32-bit div/mod compounds route to the
                 * zero_rt address-form helper below. */
                if (supported && zc_target_is_32bit(c)) {
                    /* Sprint 716: address-form __int128 store. */
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val;
                        if (!is_compound) {
                            ZcExprVal rv = lower_expr_val(c, arena, node->right);
                            val = rv.is_float ? zc_emit_fp_to_i128(c, rv.temp, unsigned_)
                                : rv.is_128 ? rv.temp
                                : zc_w32_i128_from_scalar(c, rv.temp, rv.is_64 != 0, unsigned_);
                        } else if (shift_op) {
                            int count = lower_expr(c, arena, node->right);
                            val = zc_w32_i128_shift(c, cop, target, count, unsigned_);
                        } else {
                            ZcExprVal rv = lower_expr_val(c, arena, node->right);
                            if (rv.is_float && zc_i128_fp_cop(cop)) {
                                int lhs_fp = zc_w32_i128_to_fp(c, target, unsigned_, false);
                                val = zc_emit_fp_to_i128(c,
                                    zc_i128_fp_compound(c, lhs_fp, rv.temp, cop), unsigned_);
                            } else {
                                int r = rv.is_float ? zc_emit_fp_to_i128(c, rv.temp, unsigned_)
                                    : rv.is_128 ? rv.temp
                                    : zc_w32_i128_from_scalar(c, rv.temp, rv.is_64 != 0, unsigned_);
                                val = (cop == TK_SLASH || cop == TK_PERCENT)
                                    ? zc_w32_i128_divmod(c, cop, target, r, unsigned_)
                                    : zc_w32_i128_binop(c, cop, target, r, unsigned_);
                            }
                        }
                        if (val != TEMP_NONE) {
                            zc_w32_i128_copy(c, target, val);
                            c->expr.is_float = 0;
                            c->expr.is_128 = 1;
                            *res = target;
                            return true;
                        }
                    }
                }
                if (supported) {
                    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (target != TEMP_NONE) {
                        int val;
                        int val_is128 = 0;
                        if (!is_compound) {
                            ZcExprVal rv = lower_expr_val(c, arena, node->right);
                            val = rv.is_float ? zc_emit_fp_to_i128(c, rv.temp, unsigned_) : rv.temp;
                            val_is128 = rv.is_128 || rv.is_float;
                        } else if (shift_op && shift_const) {
                            int64_t N = zero_cc_ast_get(arena, node->right)->int_val;
                            ZcExprVal lval = lower_expr_val(c, arena, node->left);
                            int lv = lval.temp;
                            int lv128 = lval.is_128;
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
                            ZcExprVal lval = lower_expr_val(c, arena, node->left);
                            int lv = lval.temp;
                            int lv128 = lval.is_128;
                            int rv = lower_expr(c, arena, node->right);
                            if (!lv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, lv); else ir_emit_sext64_128(c, d, lv); lv = d; }
                            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, lv);
                            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, lv);
                            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                            zc_emit_128_shift_var(c, dlo, dhi, s_lo, s_hi, rv, cop, !unsigned_);
                            val = zc_alloc_temp(c); ir_emit_mk128(c, val, dlo, dhi);
                            val_is128 = 1;
                        } else {
                            ZcExprVal lval = lower_expr_val(c, arena, node->left);
                            int lv = lval.temp;
                            int lv128 = lval.is_128;
                            ZcExprVal rval = lower_expr_val(c, arena, node->right);
                            int rv = rval.temp;
                            int rv128 = rval.is_128;
                            if (!lv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, lv); else ir_emit_sext64_128(c, d, lv); lv = d; }
                            if (rval.is_float && zc_i128_fp_cop(cop)) {
                                int lhs_fp = zc_emit_128_to_fp(c, lv, unsigned_, false);
                                val = zc_emit_fp_to_i128(c,
                                    zc_i128_fp_compound(c, lhs_fp, rv, cop), unsigned_);
                                val_is128 = 1;
                            } else if (cop == TK_SLASH || cop == TK_PERCENT) {
                                if (!rv128 && rval.is_float) { rv = zc_emit_fp_to_i128(c, rv, unsigned_); rv128 = 1; }
                                if (!rv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, rv); else ir_emit_sext64_128(c, d, rv); rv = d; }
                                val = zc_emit_128_divmod(c, lv, rv, cop, unsigned_);
                            } else {
                                if (!rv128 && rval.is_float) { rv = zc_emit_fp_to_i128(c, rv, unsigned_); rv128 = 1; }
                                if (!rv128) { int d = zc_alloc_temp(c); if (unsigned_) ir_emit_zext64_128(c, d, rv); else ir_emit_sext64_128(c, d, rv); rv = d; }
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
                        c->expr.is_float = 0;
                        c->expr.is_128 = 1;  /* the stored value is 128-bit */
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
            bool lhs_is_q = zc_ti_is_quad(c, lhs_ti_q) ||
                            (lhs_sym_q && zc_zt_is_quad(c, &lhs_sym_q->type)) ||
                            (lhs_gv_q && zc_zt_is_quad(c, &lhs_gv_q->type));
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
                        c->expr.is_float = 0;
                        c->expr.is_128 = 0;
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
            bool lhs_scalar = lhs_ti_s && !zc_ti_is_quad(c, lhs_ti_s) &&
                !lhs_ti_s->is_half && !lhs_ti_s->is_bf16 &&
                (lhs_ti_s->kind == TYPE_KIND_BOOL || lhs_ti_s->kind == TYPE_KIND_CHAR ||
                 lhs_ti_s->kind == TYPE_KIND_SHORT || lhs_ti_s->kind == TYPE_KIND_INT ||
                 lhs_ti_s->kind == TYPE_KIND_LONG || lhs_ti_s->kind == TYPE_KIND_ENUM ||
                 lhs_ti_s->kind == TYPE_KIND_FLOAT || lhs_ti_s->kind == TYPE_KIND_DOUBLE);
            bool rhs_ext80 = zc_ext80_exp_type(c, rhs_ti_q);
            if ((zc_ti_is_quad(c, rhs_ti_q) || rhs_ext80) && lhs_scalar) {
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
                            if (rhs_ext80) val = zc_ext80_exp_to_ti(c, lower_expr(c, arena, node->right), lhs_ti_s);
                            else {
                                int obj = zc_f128_lower_value(c, arena, node->right);
                                val = zc_f128_convert_from_ti(c, obj, lhs_ti_s);
                            }
                        } else {
                            const char *fn = cop_q == TK_PLUS ? "__addtf3" :
                                             cop_q == TK_MINUS ? "__subtf3" :
                                             cop_q == TK_STAR ? "__multf3" : "__divtf3";
                            int cur = zc_alloc_temp(c);
                            if (lhs_ti_s->kind == TYPE_KIND_FLOAT) {
                                ir_emit_vloadss(c, (uint32_t)cur, (uint32_t)target);
                                c->expr.is_float = 1;
                            } else if (lhs_ti_s->kind == TYPE_KIND_DOUBLE) {
                                ir_emit_vloadsd(c, (uint32_t)cur, (uint32_t)target);
                                c->expr.is_float = 1;
                            } else {
                                size_t lsz = type_size(lhs_ti_s);
                                if (lsz == 1) ir_emit_load_byte(c, (uint32_t)cur, (uint32_t)target);
                                else if (lsz == 2) ir_emit_load_16(c, (uint32_t)cur, (uint32_t)target);
                                else if (lsz == 4) ir_emit_load_32(c, (uint32_t)cur, (uint32_t)target);
                                else ir_emit_deref(c, (uint32_t)cur, (uint32_t)target);
                                lower_extend_narrow(c, cur, lhs_ti_s);
                                c->expr.is_float = 0;
                            }
                            if (rhs_ext80) {
                                int lhs = zc_ext80_exp_convert(c, cur, lhs_ti_s);
                                int rhs = zc_ext80_exp_operand(c, arena, node->right);
                                ZcX87BinOp op = cop_q == TK_PLUS ? ZC_X87_ADD : cop_q == TK_MINUS ? ZC_X87_SUB :
                                    cop_q == TK_STAR ? ZC_X87_MUL : ZC_X87_DIV;
                                val = zc_ext80_exp_to_ti(c, zc_ext80_binop(c, lhs, rhs, op), lhs_ti_s);
                            } else {
                                int qlhs = zc_f128_convert_temp(c, cur, lhs_ti_s);
                                int qrhs = zc_f128_lower_value(c, arena, node->right);
                                int qres = zc_emit_f128_binop(c, fn, qlhs, qrhs);
                                val = zc_f128_convert_from_ti(c, qres, lhs_ti_s);
                            }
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
                        c->expr.is_128 = 0;
                        { *res = val; return true; }
                    }
                }
            }
        }
    return false;
}
