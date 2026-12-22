/* AST Lowering - overflow builtins (Sprint 378, from lowering/builtins/g3.c) */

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

/* Sprint 1001: on ILP32 a __int128 temp is a slot address (wide32
 * model), so marshal by copying words, not OP_STORE128. */
static void zc_ovf_copy16(ZeroCCCompiler *c, int dst, int src) {
    for (int i = 0; i < 4; i++) {
        int off = zc_alloc_temp(c);
        ir_emit_mov_imm(c, off, i * 4);
        int sa = zc_alloc_temp(c);
        ir_emit_add(c, sa, src, off);
        int w = zc_alloc_temp(c);
        ir_emit_load_32(c, w, sa);
        int da = zc_alloc_temp(c);
        ir_emit_add(c, da, dst, off);
        ir_emit_store_32(c, w, da);
    }
}

/* Marshal two's-complement limbs for the exact wide checked-arithmetic helper. */
static void zc_ovf_wide_arg(ZeroCCCompiler *c, int addr, int value, int width, bool is_unsigned) {
    if (zc_target_is_32bit(c)) {
        if (width == 16) { zc_ovf_copy16(c, addr, value); return; }
        if (width == 8) {
            ir_emit_store64(c, value, addr, 0);
            int hi = zc_alloc_temp(c);
            ir_emit_mov_imm(c, hi, is_unsigned ? 0 : -1);
            /* sign fill overwritten below when value is negative:
             * store64 wrote both words; extend from bit 63 via
             * arithmetic shift of the high word. */
            int off = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off, 4);
            int ha = zc_alloc_temp(c);
            ir_emit_add(c, ha, addr, off);
            int hw = zc_alloc_temp(c);
            ir_emit_load_32(c, hw, ha);
            int sh = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sh, 31);
            if (!is_unsigned) ir_emit_sar(c, hi, hw, sh);
            int off8 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off8, 8);
            int a8 = zc_alloc_temp(c);
            ir_emit_add(c, a8, addr, off8);
            ir_emit_store_32(c, hi, a8);
            int off12 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off12, 12);
            int a12 = zc_alloc_temp(c);
            ir_emit_add(c, a12, addr, off12);
            ir_emit_store_32(c, hi, a12);
            return;
        }
        int v = value;
        if (width < 4) {
            v = zc_alloc_temp(c);
            ir_emit_mov_reg(c, v, value);
            if (is_unsigned) ir_emit_zext(c, v, width);
            else ir_emit_sext(c, v, width);
        }
        ir_emit_store_32(c, v, addr);
        int hi = zc_alloc_temp(c);
        if (is_unsigned) ir_emit_mov_imm(c, hi, 0);
        else {
            int sh = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sh, 31);
            ir_emit_sar(c, hi, v, sh);
        }
        for (int i = 1; i < 4; i++) {
            int off = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off, i * 4);
            int da = zc_alloc_temp(c);
            ir_emit_add(c, da, addr, off);
            ir_emit_store_32(c, hi, da);
        }
        return;
    }
    if (width < 16) {
        if (width < 8) {
            int normalized = zc_alloc_temp(c);
            ir_emit_mov_reg(c, normalized, value);
            value = normalized;
            if (is_unsigned) ir_emit_zext(c, value, width);
            else ir_emit_sext(c, value, width);
        }
        int w = zc_alloc_temp(c);
        if (is_unsigned) ir_emit_zext64_128(c, w, value);
        else ir_emit_sext64_128(c, w, value);
        value = w;
    }
    ir_emit_store128(c, value, addr);
}

static int zc_ovf_wide(ZeroCCCompiler *c, int a, int b, int target, int aw, int bw,
                       bool au, bool bu, int width, bool dest_signed, int op, bool pred) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 48;
    int32_t off = -c->loc.stack_frame;
    int a_addr = zc_alloc_temp(c), b_addr = zc_alloc_temp(c), r_addr = zc_alloc_temp(c);
    ir_emit_lea(c, a_addr, BE(c)->fp_reg, off);
    ir_emit_lea(c, b_addr, BE(c)->fp_reg, off + 16);
    ir_emit_lea(c, r_addr, BE(c)->fp_reg, off + 32);
    zc_ovf_wide_arg(c, a_addr, a, aw, au);
    zc_ovf_wide_arg(c, b_addr, b, bw, bu);
    int flags = zc_alloc_temp(c);
    /* Bits 0-1: op; 2,3: unsigned operands; 4: signed target; 5+: width in bits. */
    ir_emit_mov_imm(c, flags, op | (au ? 4 : 0) | (bu ? 8 : 0) |
                    (dest_signed ? 16 : 0) | ((width * 8) << 5));
    int args[4] = {a_addr, b_addr, flags, r_addr};
    zc_emit_rt_call_4int(c, "zc_checked_overflow128", args);
    int overflow = zc_alloc_temp(c);
    ir_emit_mov_reg(c, overflow, VREG_0);
    if (!pred) {
        int value = zc_alloc_temp(c);
        if (width == 16 && zc_target_is_32bit(c)) {
            zc_ovf_copy16(c, target, r_addr);
        } else if (width == 16) {
            ir_emit_load128(c, value, r_addr);
            ir_emit_store128(c, value, target);
        } else if (width == 8 && zc_target_is_32bit(c)) {
            ir_emit_load64(c, value, r_addr, 0);
            ir_emit_store64(c, value, target, 0);
        } else {
            ir_emit_deref(c, value, r_addr);
            if (width == 1) ir_emit_store_byte(c, value, target);
            else if (width == 2) ir_emit_store_16(c, value, target);
            else if (width == 4) ir_emit_store_32(c, value, target);
            else ir_emit_store_64(c, value, target);
        }
    }
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    c->expr.is_float = 0;
    return overflow;
}

/* Builtin lowering (overflow arithmetic and ckd_*): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_overflow(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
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

            /* Sprint 1001: wide __int128 path on every ISA (was
             * x86-64 only; off-x86 fell into the 64-bit path and
             * returned garbage). zc_checked_overflow128 is in
             * zero_rt for all targets. */
            bool wide = !c->is_win64_abi;
            int width = an2 ? zc_atomic_access_width(c, an2) : 4;
            int t_signed = 1;

            TypeInfo *ptr_ti = an2 ? ast_node_get_typeinfo(c, an2) : NULL;
            if (ptr_ti && ptr_ti->kind == TYPE_KIND_POINTER && ptr_ti->details.pointer.base) {
                TypeInfo *pointee = ptr_ti->details.pointer.base;
                size_t sz = type_size(pointee);
                if (sz == 1 || sz == 2 || sz == 4 || sz == 8 || (wide && sz == 16)) {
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
                        if (pt->size == 1 || pt->size == 2 || pt->size == 4 || pt->size == 8 ||
                            (wide && pt->size == 16)) {
                            width = (int)pt->size;
                            t_signed = !(pt->tag == TYPE_UINT8 || pt->tag == TYPE_UINT16 ||
                                          pt->tag == TYPE_UINT32 || pt->tag == TYPE_UINT64 ||
                                          pt->tag == TYPE_UINT128);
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
                    if (r3sz == 1 || r3sz == 2 || r3sz == 4 || r3sz == 8 ||
                        (wide && r3sz == 16)) {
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
            if (wide && (width == 16 || aw == 16 || bw == 16)) {
                *out_temp = zc_ovf_wide(c, t_a, t_b, t_ptr, aw, bw, au, bu,
                                        width, t_signed, is_add ? 0 : is_sub ? 1 : 2, is_pred);
                return true;
            }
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
                    int lab_no = c->ir.next_label++;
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
                    int lab_zero = c->ir.next_label++, lab_md = c->ir.next_label++;
                    ir_emit_jne(c, (uint32_t)t_zero, (uint32_t)lab_zero);
                    /* |A|, |B| via branch select (the IR has no CMOV). */
                    int t_Aabs = zc_alloc_temp(c);
                    int lab_ad = c->ir.next_label++, lab_aneg = c->ir.next_label++;
                    ir_emit_jne(c, (uint32_t)t_an, (uint32_t)lab_aneg);
                    ir_emit_mov_reg(c, t_Aabs, t_a64);
                    ir_emit_jmp(c, (uint32_t)lab_ad);
                    ir_emit_label(c, lab_aneg);
                    ir_emit_neg(c, t_Aabs, t_a64);
                    ir_emit_label(c, lab_ad);
                    int t_Babs = zc_alloc_temp(c);
                    int lab_bd = c->ir.next_label++, lab_bneg = c->ir.next_label++;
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
            c->expr.is_float = 0;
            *out_temp = t_ovf;
            return true;
        }
    return false;
}
