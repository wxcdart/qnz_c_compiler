/* AST Lowering - builtin lowering groups, part 3 (split from lowering/builtins/builtins.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/builtins/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/ir/lowering/builtins/sve_pred.h"


/* Builtin lowering group 8: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp8(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        /* GCC & C23 Integer Overflow Builtins:
         * 1. Value predicates: __builtin_{add,sub,mul}_overflow_p(a, b, (type)0)
         * 2. Store variants: __builtin_{add,sub,mul}_overflow(a, b, &r)
         * 3. C23 checked arithmetic: ckd_add(&r, a, b), ckd_sub, ckd_mul,
         *    and __builtin_ckd_{add,sub,mul}(&r, a, b) */
        if (callee_is_ident && callee->s.str &&
            (strstr(callee->s.str, "overflow_p") != NULL ||
             strstr(callee->s.str, "add_overflow") != NULL ||
             strstr(callee->s.str, "sub_overflow") != NULL ||
             strstr(callee->s.str, "mul_overflow") != NULL ||
             strstr(callee->s.str, "ckd_add") != NULL ||
             strstr(callee->s.str, "ckd_sub") != NULL ||
             strstr(callee->s.str, "ckd_mul") != NULL)) {
            int is_ckd = (strstr(callee->s.str, "ckd_") != NULL);
            int is_pred = (strstr(callee->s.str, "overflow_p") != NULL);

            int is_add = (strstr(callee->s.str, "add") != NULL);
            int is_sub = (strstr(callee->s.str, "sub") != NULL);
            int is_mul = !(is_add || is_sub);

            ASTRef mo_arg = node->right;
            ASTRef arg_a_ref = AST_NULL;
            ASTRef arg_b_ref = AST_NULL;
            int t_a = 0, t_b = 0, t_ptr = 0;
            ZeroCCASTNode *an2 = NULL;

            if (is_ckd) {
                /* C23 ckd_*(result, a, b): arg 0 is pointer, args 1 & 2 are operands */
                t_ptr = lower_expr(c, arena, mo_arg);
                an2 = zero_cc_ast_get(arena, mo_arg);
                ZeroCCASTNode *an0 = an2;
                mo_arg = (an0 && an0->next != AST_NULL) ? an0->next : AST_NULL;
                arg_a_ref = mo_arg;
                t_a = lower_expr(c, arena, mo_arg);
                ZeroCCASTNode *an1 = zero_cc_ast_get(arena, mo_arg);
                mo_arg = (an1 && an1->next != AST_NULL) ? an1->next : AST_NULL;
                arg_b_ref = mo_arg;
                t_b = lower_expr(c, arena, mo_arg);
            } else {
                /* GCC __builtin_*_overflow(a, b, result): args 0 & 1 operands, arg 2 pointer */
                arg_a_ref = mo_arg;
                t_a = lower_expr(c, arena, mo_arg);
                ZeroCCASTNode *an0 = zero_cc_ast_get(arena, mo_arg);
                mo_arg = (an0 && an0->next != AST_NULL) ? an0->next : AST_NULL;
                arg_b_ref = mo_arg;
                t_b = lower_expr(c, arena, mo_arg);
                ZeroCCASTNode *an1 = zero_cc_ast_get(arena, mo_arg);
                mo_arg = (an1 && an1->next != AST_NULL) ? an1->next : AST_NULL;
                t_ptr = lower_expr(c, arena, mo_arg);
                an2 = zero_cc_ast_get(arena, mo_arg);
            }

            int width = an2 ? zc_atomic_access_width(c, an2) : 4;
            int t_signed = 1;

            TypeInfo *ptr_ti = an2 ? ast_node_get_typeinfo(c, an2) : NULL;
            if (ptr_ti && ptr_ti->kind == TYPE_KIND_POINTER && ptr_ti->details.pointer.base) {
                TypeInfo *pointee = ptr_ti->details.pointer.base;
                size_t sz = type_size(pointee);
                if (sz == 1 || sz == 2 || sz == 4 || sz == 8) {
                    width = (int)sz;
                    t_signed = !type_is_unsigned(pointee);
                }
            } else {
                /* *r target width/signedness: the argument may be `&x`
                 * (address-of) or a bare pointer variable/parameter. */
                ZeroCCASTNode *target = NULL;
                if (an2 && an2->tag == NODE_UNOP && an2->aux.op == TK_AMP) {
                    target = zero_cc_ast_get(arena, an2->left);
                } else if (an2 && an2->tag == NODE_IDENT) {
                    target = an2;
                }
                if (target && target->tag == NODE_IDENT) {
                    ZeroCCSym *sym = zero_cc_find_local(c, target->s.str);
                    const ZeroCCType *zt = NULL;
                    if (sym) zt = &sym->type;
                    if (!zt) {
                        ZeroCCGlobalVar *gv = find_global_var(c, target->s.str);
                        if (gv) zt = &gv->type;
                    }
                    if (zt) {
                        const ZeroCCType *pt = zt;
                        if (pt->tag == TYPE_PTR && pt->base) pt = pt->base; /* bare pointer arg: look at the pointee */
                        if (pt->size == 1 || pt->size == 2 || pt->size == 4 || pt->size == 8) {
                            width = (int)pt->size;
                            t_signed = !(pt->tag == TYPE_UINT8 || pt->tag == TYPE_UINT16 ||
                                          pt->tag == TYPE_UINT32 || pt->tag == TYPE_UINT64);
                        }
                    }
                }
            }
            if (is_pred) {
                /* `_p` variant: the third argument is an rvalue whose type
                 * is the overflow target (width/signedness), not a pointer. */
                TypeInfo *r3 = ast_node_get_typeinfo(c, an2);
                if (r3) {
                    size_t r3sz = type_size(r3);
                    if (r3sz == 1 || r3sz == 2 || r3sz == 4 || r3sz == 8) {
                        width = (int)r3sz;
                        t_signed = !type_is_unsigned(r3);
                    }
                }
            }
            /* Real overflow detection (replaces the old conservative 0).
             * Each operand is normalized to 64 bits - zero-extended when
             * unsigned, sign-extended when signed - and the mathematical
             * a OP b is formed with 64-bit wrap; the overflow flag is 1
             * when that value cannot be represented in the type of *r
             * (width bytes, signedness t_signed). Mixed signed/unsigned
             * operand pairs use signed 64-bit math (exact for the operand
             * widths that occur in practice). */
            int au = 0, bu = 0;
            int aw = zero_cc_expr_int_info(c, arena, arg_a_ref, &au);
            int bw = zero_cc_expr_int_info(c, arena, arg_b_ref, &bu);
            /* GCC's overflow-builtin model (calibrated against gcc-15 on
             * the c-torture corpus): each operand keeps its OWN signedness
             * (unsigned zero-extends, signed sign-extends to 64 bits),
             * the math domain is unsigned only when BOTH operands are
             * unsigned (pr71554: 2u32 * -1073741824 with an int r must
             * compute the signed product == INT_MIN, which fits), and the
             * exact mathematical a OP b is checked against the RANGE OF
             * r - an unsigned r rejects P < 0 (pr91450-1: -4 * 2 == -8
             * overflows the u64 r), a signed r rejects |P| past its
             * symmetric bounds (pr30314 qux: 42 * 439208192231179800 ==
             * 2^64-16 fits the u64 r even though the 64-bit wrap is
             * negative). */
            int use_unsigned_math = (au && bu);
            int t_a64 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, t_a64, t_a);
            if (aw < 8) {
                if (au) {
                    int m = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, m, (int64_t)((1ULL << (aw * 8)) - 1));
                    ir_emit_and(c, t_a64, t_a64, m);
                } else {
                    ir_emit_sext(c, t_a64, aw);
                }
            }
            int t_b64 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, t_b64, t_b);
            if (bw < 8) {
                if (bu) {
                    int m = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, m, (int64_t)((1ULL << (bw * 8)) - 1));
                    ir_emit_and(c, t_b64, t_b64, m);
                } else {
                    ir_emit_sext(c, t_b64, bw);
                }
            }
            int t_res = zc_alloc_temp(c);
            if (is_add) {
                ir_emit(c, (Instr){.op=OP_ADD,.temp_dest=(uint32_t)t_res,
                    .temp_src1=(uint32_t)t_a64,.temp_src2=(uint32_t)t_b64});
            } else if (is_sub) {
                ir_emit(c, (Instr){.op=OP_SUB,.temp_dest=(uint32_t)t_res,
                    .temp_src1=(uint32_t)t_a64,.temp_src2=(uint32_t)t_b64});
            } else {
                ir_emit(c, (Instr){.op=OP_MUL,.temp_dest=(uint32_t)t_res,
                    .temp_src1=(uint32_t)t_a64,.temp_src2=(uint32_t)t_b64});
            }
            if (!is_pred) {
                if (width == 1) ir_emit_store_byte(c, t_res, t_ptr);
                else if (width == 2) ir_emit_store_16(c, t_res, t_ptr);
                else if (width == 8) ir_emit_store_64(c, t_res, t_ptr);
                else ir_emit_store_32(c, t_res, t_ptr);
            }
            int t_ovf;
            if (use_unsigned_math) {
                uint64_t target_hi = (width == 8)
                    ? (t_signed ? (uint64_t)1 << 63 : UINT64_MAX)
                    : ((uint64_t)1 << (t_signed ? (width * 8 - 1) : (width * 8)));
                uint64_t target_lo = t_signed
                    ? ((width == 8) ? (uint64_t)1 << 63 : (uint64_t)(UINT64_MAX - (((uint64_t)1 << (width * 8 - 1)) - 1)))
                    : 0;
                if (is_mul) {
                    /* P = a*b (a,b >= 0) fits the target iff
                     * (b == 0) || (a <= LIMIT / b); the division is
                     * branch-guarded against a zero divisor. */
                    uint64_t limit = t_signed ? (target_hi - 1)
                                              : (width == 8 ? UINT64_MAX : ((uint64_t)1 << (width * 8)) - 1);
                    int t_lim = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_lim, (int64_t)limit);
                    int t_bz = zc_ovf_cmp_set_imm(c, t_b64, 0, CC_EQ);
                    int lab_no = c->ir_next_label++;
                    ir_emit_jne(c, (uint32_t)t_bz, (uint32_t)lab_no);
                    int t_q = zc_alloc_temp(c);
                    ir_emit_div(c, t_q, t_lim, t_b64);
                    ir_mark_last_unsigned(c, 1);
                    int t_gt = zc_ovf_cmp_set(c, t_a64, t_q, CC_FLT_GT);
                    ir_emit_label(c, lab_no);
                    t_ovf = zc_ovf_and(c, zc_ovf_not1(c, t_bz), t_gt);
                } else if (is_add) {
                    /* carry64 = (res < a) unsigned; the mathematical sum
                     * exceeds the target when carry64 or the top bits
                     * (above the target width) are set. */
                    int t_carry = zc_ovf_cmp_set(c, t_res, t_a64, CC_FLT_LT);
                    if (width < 8) {
                        int t_hi = zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_GE);
                        t_ovf = zc_ovf_or(c, t_carry, t_hi);
                    } else {
                        t_ovf = (t_signed ? zc_ovf_or(c, t_carry, zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_GE)) : t_carry);
                    }
                } else {
                    /* borrow = (a < b) unsigned; the mathematical
                     * difference a-b (negative when borrow) fits the
                     * target per the target's range. */
                    int t_borrow = zc_ovf_cmp_set(c, t_a64, t_b64, CC_FLT_LT);
                    if (!t_signed) {
                        if (width < 8) {
                            t_ovf = zc_ovf_or(c, t_borrow, zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_GE));
                        } else {
                            t_ovf = t_borrow;
                        }
                    } else if (width < 8) {
                        /* -2^(W-1) <= a-b < 2^(W-1): with borrow, res
                         * must be >= 2^64 - 2^(W-1); without, < 2^(W-1). */
                        int t_ge = zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_GE);
                        int t_lt = zc_ovf_cmp_set_imm(c, t_res, target_lo, CC_FLT_LT);
                        t_ovf = zc_ovf_or(c, zc_ovf_and(c, t_borrow, t_lt),
                                          zc_ovf_and(c, zc_ovf_not1(c, t_borrow), t_ge));
                    } else {
                        int t_ge = zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_GE);
                        int t_lt = zc_ovf_cmp_set_imm(c, t_res, target_hi, CC_FLT_LT);
                        t_ovf = zc_ovf_or(c, zc_ovf_and(c, t_borrow, t_lt),
                                          zc_ovf_and(c, zc_ovf_not1(c, t_borrow), t_ge));
                    }
                }
            } else {
                /* Signed 64-bit math (a mixed or all-signed pair): t_res
                 * is the 2^64 wrap of the exact P = a OP b, which lies
                 * in (-2^126, 2^126).  The wrap loses information in
                 * [2^63, 2^64) and (-2^64, -2^63) - pr30314 qux's
                 * 42 * 439208192231179800 == 2^64-16 wraps to -16 but
                 * fits the u64 r - so the checks below use magnitude
                 * limit tests (|A| > BOUND/|B|, exact for |B| >= 1 via
                 * the floor-division argument) instead of the wrapped
                 * value, plus a 64-bit-overflow (OF) analysis for
                 * add/sub. */
                int t_an = zc_ovf_cmp_set_imm(c, t_a64, 0, CC_LT);
                int t_bn = zc_ovf_cmp_set_imm(c, t_b64, 0, CC_LT);
                int t_az = zc_ovf_cmp_set_imm(c, t_a64, 0, CC_EQ);
                int t_bz = zc_ovf_cmp_set_imm(c, t_b64, 0, CC_EQ);
                int t_zero = zc_ovf_or(c, t_az, t_bz);  /* P == 0: fits */
                int t_opp = zc_ovf_or(c,
                            zc_ovf_and(c, t_an, zc_ovf_not1(c, t_bn)),
                            zc_ovf_and(c, zc_ovf_not1(c, t_an), t_bn));
                if (is_mul) {
                    /* P == 0 (either operand zero) always fits - and the
                     * limit division below needs |B| != 0, so skip the
                     * whole magnitude check on the zero path.  Both
                     * paths assign the same t_ovf temp. */
                    t_ovf = zc_alloc_temp(c);
                    int lab_zero = c->ir_next_label++, lab_md = c->ir_next_label++;
                    ir_emit_jne(c, (uint32_t)t_zero, (uint32_t)lab_zero);
                    /* |A|, |B| via branch select (the IR has no CMOV). */
                    int t_Aabs = zc_alloc_temp(c);
                    int lab_ad = c->ir_next_label++, lab_aneg = c->ir_next_label++;
                    ir_emit_jne(c, (uint32_t)t_an, (uint32_t)lab_aneg);
                    ir_emit_mov_reg(c, t_Aabs, t_a64);
                    ir_emit_jmp(c, (uint32_t)lab_ad);
                    ir_emit_label(c, lab_aneg);
                    ir_emit_neg(c, t_Aabs, t_a64);
                    ir_emit_label(c, lab_ad);
                    int t_Babs = zc_alloc_temp(c);
                    int lab_bd = c->ir_next_label++, lab_bneg = c->ir_next_label++;
                    ir_emit_jne(c, (uint32_t)t_bn, (uint32_t)lab_bneg);
                    ir_emit_mov_reg(c, t_Babs, t_b64);
                    ir_emit_jmp(c, (uint32_t)lab_bd);
                    ir_emit_label(c, lab_bneg);
                    ir_emit_neg(c, t_Babs, t_b64);
                    ir_emit_label(c, lab_bd);
                    /* overflow iff P < 0 (unsigned r) or |P| past r's
                     * bound: the NEGATIVE side reaches -2^(8W-1)
                     * (inclusive), the positive side stops at
                     * 2^(8W-1) - 1 (signed r) / 2^(8W) - 1 (unsigned). */
                    int t_q = zc_alloc_temp(c);
                    int t_lim = zc_alloc_temp(c);
                    int t_gt_neg = -1;
                    if (t_signed) {
                        /* negative-side bound 2^(8W-1) (used when t_opp) */
                        ir_emit_mov_imm(c, t_lim, (int64_t)((uint64_t)1 << (width * 8 - 1)));
                        ir_emit_div(c, t_q, t_lim, t_Babs);
                        ir_mark_last_unsigned(c, 1);
                        t_gt_neg = zc_ovf_cmp_set(c, t_Aabs, t_q, CC_FLT_GT);
                    }
                    /* positive-side bound 2^(8W-1)-1 / 2^(8W)-1 */
                    uint64_t b_pos = t_signed ? (((uint64_t)1 << (width * 8 - 1)) - 1)
                                              : (width == 8 ? UINT64_MAX
                                                            : ((uint64_t)1 << (width * 8)) - 1);
                    ir_emit_mov_imm(c, t_lim, (int64_t)b_pos);
                    ir_emit_div(c, t_q, t_lim, t_Babs);
                    ir_mark_last_unsigned(c, 1);
                    int t_gt_pos = zc_ovf_cmp_set(c, t_Aabs, t_q, CC_FLT_GT);
                    int t_gt;
                    if (!t_signed) {
                        /* P < 0 overflows an unsigned r outright. */
                        t_gt = zc_ovf_or(c, t_opp, t_gt_pos);
                    } else {
                        t_gt = zc_ovf_or(c,
                                zc_ovf_and(c, t_opp, t_gt_neg),
                                zc_ovf_and(c, zc_ovf_not1(c, t_opp), t_gt_pos));
                    }
                    int t_final = zc_ovf_and(c, zc_ovf_not1(c, t_zero), t_gt);
                    ir_emit_mov_reg(c, t_ovf, t_final);
                    ir_emit_jmp(c, (uint32_t)lab_md);
                    ir_emit_label(c, lab_zero);
                    ir_emit_mov_imm(c, t_ovf, 0);
                    ir_emit_label(c, lab_md);
                } else {
                    int t_res_neg = zc_ovf_cmp_set_imm(c, t_res, 0, CC_LT);
                    int t_of, t_of_posP;  /* OF = 64-bit wrap; P's sign */
                    if (is_add) {
                        int t1 = zc_ovf_and(c, zc_ovf_and(c,
                                    zc_ovf_cmp_set_imm(c, t_a64, 0, CC_GT),
                                    zc_ovf_cmp_set_imm(c, t_b64, 0, CC_GT)),
                                    t_res_neg);                 /* P in (2^63, 2^64) */
                        int t2 = zc_ovf_and(c, zc_ovf_and(c,
                                    zc_ovf_cmp_set_imm(c, t_a64, 0, CC_LT),
                                    zc_ovf_cmp_set_imm(c, t_b64, 0, CC_LT)),
                                    zc_ovf_not1(c, t_res_neg));  /* P in (-2^64, -2^63) */
                        t_of = zc_ovf_or(c, t1, t2);
                        t_of_posP = t1;
                    } else {
                        int t1 = zc_ovf_and(c, zc_ovf_and(c,
                                    zc_ovf_cmp_set_imm(c, t_a64, 0, CC_GE),
                                    zc_ovf_cmp_set_imm(c, t_b64, 0, CC_LT)),
                                    t_res_neg);                 /* P in (2^63, 2^64) */
                        int t2 = zc_ovf_and(c, zc_ovf_and(c,
                                    zc_ovf_cmp_set_imm(c, t_a64, 0, CC_LT),
                                    zc_ovf_cmp_set_imm(c, t_b64, 0, CC_GE)),
                                    zc_ovf_not1(c, t_res_neg));  /* P in (-2^64, -2^63) */
                        t_of = zc_ovf_or(c, t1, t2);
                        t_of_posP = t1;
                    }
                    /* OF puts |P| in [2^63, 2^64): that overflows every
                     * r EXCEPT an unsigned 64-bit one with P > 0
                     * (then P < 2^64). */
                    int t_of_ovf;
                    if (!t_signed && width == 8)
                        t_of_ovf = zc_ovf_and(c, t_of, zc_ovf_not1(c, t_of_posP));
                    else
                        t_of_ovf = t_of;
                    /* No OF: t_res is the exact P - plain range check. */
                    int t_exact;
                    if (!t_signed) {
                        t_exact = t_res_neg;
                        if (width < 8)
                            t_exact = zc_ovf_or(c, t_exact,
                                zc_ovf_cmp_set_imm(c, t_res, ((uint64_t)1 << (width * 8)), CC_FLT_GE));
                    } else if (width < 8) {
                        int t_lo = zc_ovf_cmp_set_imm(c, t_res, (-((uint64_t)1 << (width * 8 - 1))), CC_LT);
                        int t_hi = zc_ovf_cmp_set_imm(c, t_res, (((uint64_t)1 << (width * 8 - 1)) - 1), CC_GT);
                        t_exact = zc_ovf_or(c, t_lo, t_hi);
                    } else {
                        int t_c0 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, t_c0, 0);   /* i64 P: always in range */
                        t_exact = t_c0;
                    }
                    t_ovf = zc_ovf_or(c, t_of_ovf,
                            zc_ovf_and(c, zc_ovf_not1(c, t_of), t_exact));
                }
            }
            c->last_expr_is_float = 0;
            *out_temp = t_ovf;
            return true;
        }
    return false;
}

/* Builtin lowering group 9: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp9(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        if (callee_is_ident) {
            /* Intercept __zerocc_syscall (zero_rt OS boundary):
             * __zerocc_syscall(number, a, b, c, d, e, f) - 1..7 integer
             * arguments, returns the kernel result. Lowers to OP_SYSCALL;
             * the backend moves the arguments into the target's syscall
             * argument registers and issues the instruction. The result
             * is in VREG_0 (the ABI return register). */
            if (strcmp(name, "__zerocc_syscall") == 0) {
                int sys_arg_temps[8] = {0};
                int sys_arg_count = 0;
                ASTRef sys_arg = node->right;
                while (sys_arg != AST_NULL && sys_arg_count < 8) {
                    sys_arg_temps[sys_arg_count++] = (int)lower_expr(c, arena, sys_arg);
                    ZeroCCASTNode *an = zero_cc_ast_get(arena, sys_arg);
                    sys_arg = (an && an->next != AST_NULL) ? an->next : AST_NULL;
                }
                if (sys_arg_count == 0) {
                    diag_report_error_at_token(c,
                        "__zerocc_syscall requires a syscall number argument");
                    *out_temp = VREG_0;
                    return true;
                }
                if (sys_arg_count > 7) {
                    diag_report_error_at_token(c,
                        "__zerocc_syscall takes at most 7 arguments (number + 6 operands)");
                    *out_temp = VREG_0;
                    return true;
                }
                ir_emit_syscall(c, sys_arg_count, sys_arg_temps);
                c->last_expr_is_float = 0;
                *out_temp = VREG_0;
                return true;
            }

            /* Intercept __zerocc_clone (zero_rt thread boundary):
             * __zerocc_clone(flags, child_sp, ptid, tls, ctid) - 5 integer
             * arguments, returns child TID in parent (0 in child). Lowers
             * to OP_CLONE; backend sets up SYS_clone arguments and emits
             * the child entry trampoline. */
            if (strcmp(name, "__zerocc_clone") == 0) {
                int clone_arg_temps[8] = {0};
                int clone_arg_count = 0;
                ASTRef clone_arg = node->right;
                while (clone_arg != AST_NULL && clone_arg_count < 8) {
                    clone_arg_temps[clone_arg_count++] = (int)lower_expr(c, arena, clone_arg);
                    ZeroCCASTNode *an = zero_cc_ast_get(arena, clone_arg);
                    clone_arg = (an && an->next != AST_NULL) ? an->next : AST_NULL;
                }
                if (clone_arg_count < 2) {
                    diag_report_error_at_token(c,
                        "__zerocc_clone requires at least flags and child_sp arguments");
                    *out_temp = VREG_0;
                    return true;
                }
                ir_emit_clone(c, clone_arg_count, clone_arg_temps);
                c->last_expr_is_float = 0;
                *out_temp = VREG_0;
                return true;
            }

            /* C11/GNU atomic-builtin intercept (table: zc_atomic_builtin_table).
             * Access width comes from the pointer operand's pointee type;
             * narrow integer value operands are extended at the value
             * boundary (C99 6.3.1.2, see lower_extend_narrow). */
            for (size_t zc_at_i = 0;
                 zc_at_i < sizeof(zc_atomic_builtin_table) / sizeof(zc_atomic_builtin_table[0]);
                 zc_at_i++) {
                if (strcmp(name, zc_atomic_builtin_table[zc_at_i].name) != 0) continue;
                ZCAtomicKind kind = zc_atomic_builtin_table[zc_at_i].kind;
                ASTRef a0 = node->right;
                ASTRef a1 = (a0 != AST_NULL) ? zero_cc_ast_get(arena, a0)->next : AST_NULL;
                ASTRef a2 = (a1 != AST_NULL) ? zero_cc_ast_get(arena, a1)->next : AST_NULL;
                ZeroCCASTNode *a0_node = zero_cc_ast_get(arena, a0);
                ZeroCCASTNode *a1_node = (a1 != AST_NULL) ? zero_cc_ast_get(arena, a1) : NULL;
                ZeroCCASTNode *a2_node = (a2 != AST_NULL) ? zero_cc_ast_get(arena, a2) : NULL;
                int width = zc_atomic_access_width(c, a0_node);
                int res_temp = -1;

                if (kind == ZC_AT_FENCE) {
                    /* __sync_synchronize / __atomic_thread_fence: x86-64 TSO
                     * gives full ordering, so MFENCE is a valid (over-strong)
                     * lowering for every memory order, incl. seq_cst. */
                    ir_emit_mfence(c);
                    res_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, res_temp, 0);
                } else if (kind == ZC_AT_IS_LOCK_FREE) {
                    /* C11 7.17.2: aligned integer atomics up to 8 bytes are
                     * lock-free on x86-64. */
                    res_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, res_temp, 1);
                } else {
                    int ptr_temp = lower_expr(c, arena, a0);
                    switch (kind) {
                    case ZC_AT_LOAD: {
                        res_temp = zc_alloc_temp(c);
                        if (width == 1) ir_emit_load_byte(c, res_temp, ptr_temp);
                        else if (width == 2) ir_emit_load_16(c, res_temp, ptr_temp);
                        else if (width == 8) ir_emit_deref(c, res_temp, ptr_temp);
                        else ir_emit_load_32(c, res_temp, ptr_temp);
                        TypeInfo *pti = ast_node_get_typeinfo(c, a0_node);
                        if (pti && pti->kind == TYPE_KIND_POINTER && pti->details.pointer.base) {
                            lower_extend_narrow(c, res_temp, pti->details.pointer.base);
                        }
                        break;
                    }
                    case ZC_AT_STORE:
                    case ZC_AT_EXCHANGE: {
                        /* (ptr, val, order) for both __atomic_store_n and the
                         * bare __atomic_store (GCC's documented convention).
                         * xchg returns the old value (exchange semantics);
                         * store discards it (returned as a dead temp). */
                        int val_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, res_temp, ptr_temp, val_temp, width);
                        break;
                    }
                    case ZC_AT_STORE_0: {
                        /* __sync_lock_release: store 0 at the pointee. */
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        if (width == 1) ir_emit_store_byte(c, zero_temp, ptr_temp);
                        else if (width == 2) ir_emit_store_16(c, zero_temp, ptr_temp);
                        else if (width == 8) ir_emit_store_64(c, zero_temp, ptr_temp);
                        else ir_emit_store_32(c, zero_temp, ptr_temp);
                        res_temp = zero_temp;
                        break;
                    }
                    case ZC_AT_FETCH_ADD:
                    case ZC_AT_ADD_FETCH:
                    case ZC_AT_FETCH_SUB:
                    case ZC_AT_SUB_FETCH: {
                        int is_sub = (kind == ZC_AT_FETCH_SUB || kind == ZC_AT_SUB_FETCH);
                        int val_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        if (is_sub) {
                            int neg_temp = zc_alloc_temp(c);
                            ir_emit_neg(c, neg_temp, val_temp);
                            val_temp = neg_temp;
                        }
                        int val_copy = zc_alloc_temp(c);
                        ir_emit_mov_reg(c, val_copy, val_temp);
                        int old_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xadd(c, old_temp, ptr_temp, val_temp, width);
                        if (kind == ZC_AT_FETCH_ADD || kind == ZC_AT_FETCH_SUB) {
                            res_temp = old_temp;
                        } else {
                            res_temp = zc_alloc_temp(c);
                            if (kind == ZC_AT_ADD_FETCH) ir_emit_add(c, res_temp, old_temp, val_copy);
                            else if (kind == ZC_AT_SUB_FETCH) ir_emit_add(c, res_temp, old_temp, val_copy);
                            else ir_emit_sub(c, res_temp, old_temp, val_copy);
                        }
                        break;
                    }
                    case ZC_AT_FETCH_OR:
                    case ZC_AT_OR_FETCH:
                    case ZC_AT_FETCH_AND:
                    case ZC_AT_AND_FETCH:
                    case ZC_AT_FETCH_XOR:
                    case ZC_AT_XOR_FETCH: {
                        int val_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        int old_temp = zc_alloc_temp(c);
                        if (kind == ZC_AT_FETCH_OR || kind == ZC_AT_OR_FETCH) ir_emit_atomic_or(c, old_temp, ptr_temp, val_temp, width);
                        else if (kind == ZC_AT_FETCH_AND || kind == ZC_AT_AND_FETCH) ir_emit_atomic_and(c, old_temp, ptr_temp, val_temp, width);
                        else ir_emit_atomic_xor(c, old_temp, ptr_temp, val_temp, width);
                        if (kind == ZC_AT_OR_FETCH || kind == ZC_AT_AND_FETCH || kind == ZC_AT_XOR_FETCH) {
                            res_temp = zc_alloc_temp(c);
                            if (kind == ZC_AT_OR_FETCH) ir_emit_or(c, res_temp, old_temp, val_temp);
                            else if (kind == ZC_AT_AND_FETCH) ir_emit_and(c, res_temp, old_temp, val_temp);
                            else ir_emit_xor(c, res_temp, old_temp, val_temp);
                        } else {
                            res_temp = old_temp;
                        }
                        break;
                    }
                    case ZC_AT_CAS_OLD: {
                        /* __sync_val_compare_and_swap(ptr, expected, desired) */
                        int exp_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        int des_temp = lower_expr(c, arena, a2);
                        zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg(c, res_temp, ptr_temp, exp_temp, des_temp, width);
                        break;
                    }
                    case ZC_AT_CAS_BOOL_SYNC: {
                        /* __sync_bool_compare_and_swap(ptr, expected, desired) */
                        int exp_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        int des_temp = lower_expr(c, arena, a2);
                        zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg_bool(c, res_temp, ptr_temp, exp_temp, des_temp, width);
                        break;
                    }
                    case ZC_AT_CAS_BOOL: {
                        /* __atomic_compare_exchange[_n](ptr, &expected, desired, ...) */
                        int exp_ptr_temp = lower_expr(c, arena, a1);
                        int exp_temp = zc_alloc_temp(c);
                        if (width == 1) ir_emit_load_byte(c, exp_temp, exp_ptr_temp);
                        else if (width == 2) ir_emit_load_16(c, exp_temp, exp_ptr_temp);
                        else if (width == 8) ir_emit_deref(c, exp_temp, exp_ptr_temp);
                        else ir_emit_load_32(c, exp_temp, exp_ptr_temp);
                        TypeInfo *epti = ast_node_get_typeinfo(c, a1_node);
                        if (epti && epti->kind == TYPE_KIND_POINTER && epti->details.pointer.base) {
                            lower_extend_narrow(c, exp_temp, epti->details.pointer.base);
                        }
                        int des_temp = lower_expr(c, arena, a2);
                        zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        int actual_old = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg(c, actual_old, ptr_temp, exp_temp, des_temp, width);
                        if (width == 1) ir_emit_store_byte(c, actual_old, exp_ptr_temp);
                        else if (width == 2) ir_emit_store_16(c, actual_old, exp_ptr_temp);
                        else if (width == 8) ir_emit_store_64(c, actual_old, exp_ptr_temp);
                        else ir_emit_store_32(c, actual_old, exp_ptr_temp);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_cmp(c, actual_old, exp_temp);
                        ir_emit_cond_set(c, res_temp, CC_EQ);
                        break;
                    }
                    case ZC_AT_TEST_AND_SET: {
                        /* exchange(ptr, 1), return (old != 0). */
                        int one_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_temp, 1);
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        int old_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, old_temp, ptr_temp, one_temp, width);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_cmp(c, old_temp, zero_temp);
                        ir_emit_cond_set(c, res_temp, CC_NE);
                        break;
                    }
                    case ZC_AT_CLEAR: {
                        /* xchg(ptr, 0); the old value is dead (void op). */
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, res_temp, ptr_temp, zero_temp, width);
                        break;
                    }
                    default:
                        break;
                    }
                }
                c->last_expr_is_float = 0;
                *out_temp = res_temp;
                return true;
            }
        }
    return false;
}
