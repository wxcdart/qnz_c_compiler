/* AST Lowering - fpclass builtins (Sprint 378, from lowering/builtins/g2.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/x87_ext80_class.h"
#include "zero_cc/ir/lowering/builtins/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/ir/lowering/builtins/sve_pred.h"

static int32_t zc_f64_spill(ZeroCCCompiler *c, int value) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, value, TEMP_NONE, -slot);
    return slot;
}

/* The supported scalar layouts are little-endian. Use a 32-bit load
 * at the address of the high word, never a truncated machine-word shift. */
static int zc_f64_hi_addr(ZeroCCCompiler *c, int32_t slot) {
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, 4 - slot);
    return addr;
}

static int zc_fp_exponent(ZeroCCCompiler *c, int upper, int bits, int max_exp) {
    int shift = zc_alloc_temp(c), mask = zc_alloc_temp(c), exp = zc_alloc_temp(c);
    ir_emit_mov_imm(c, shift, bits);
    ir_emit_mov_imm(c, mask, max_exp);
    ir_emit_shr(c, exp, upper, shift);
    ir_emit_and(c, exp, exp, mask);
    return exp;
}

static int zc_f64_high(ZeroCCCompiler *c, int32_t slot) {
    int upper = zc_alloc_temp(c);
    ir_emit_load_32(c, upper, zc_f64_hi_addr(c, slot));
    return upper;
}

static int zc_f64_exponent(ZeroCCCompiler *c, int value) {
    int upper = zc_f64_high(c, zc_f64_spill(c, value));
    return zc_fp_exponent(c, upper, 20, 0x7FF);
}

/* Keep every magnitude/payload bit, including the untouched low word. */
static int zc_f64_copysign_ilp32(ZeroCCCompiler *c, int x, int y) {
    int32_t slot = zc_f64_spill(c, y);
    int addr = zc_f64_hi_addr(c, slot);
    int hy = zc_alloc_temp(c), hx = zc_alloc_temp(c);
    ir_emit_load_32(c, hy, addr);
    ir_emit_fstore(c, x, TEMP_NONE, -slot);
    ir_emit_load_32(c, hx, addr);
    int sign = zc_alloc_temp(c), mag = zc_alloc_temp(c);
    int mask = zc_alloc_temp(c), out = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, INT32_MIN);
    ir_emit_and(c, sign, hy, mask);
    ir_emit_mov_imm(c, mask, INT32_MAX);
    ir_emit_and(c, mag, hx, mask);
    ir_emit_or(c, mag, mag, sign);
    ir_emit_store_32(c, mag, addr);
    ir_emit_fload(c, out, TEMP_NONE, -slot);
    return out;
}

enum { ZC_CLASS_NAN, ZC_CLASS_INFINITY, ZC_CLASS_NORMAL, ZC_CLASS_SUBNORMAL, ZC_CLASS_ZERO, ZC_CLASS_COUNT };

static bool zc_fpclass_result_is_const(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (zc_node_is_const_expr(c, arena, ref)) return true;
    const ZeroCCASTNode *arg = zero_cc_ast_get(arena, ref);
    const ZeroCCASTNode *fun = arg && arg->tag == NODE_CALL ? zero_cc_ast_get(arena, arg->left) : NULL;
    return fun && fun->tag == NODE_IDENT && fun->s.str &&
           strcmp(fun->s.str, "__builtin_constant_p") == 0;
}

static void zc_fpclass_move_result(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arm, int out) {
    int value = lower_expr(c, arena, arm);
    if (zc_target_is_32bit(c) && c->expr.is_64) ir_emit_trunc64_32(c, out, value);
    else ir_emit_mov_reg(c, out, value);
    if (!zc_target_is_32bit(c)) ir_emit_sext(c, out, 4);
}

static int zc_fpclassify_call(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    ASTRef arms[ZC_CLASS_COUNT];
    int out = zc_alloc_temp(c);
    for (unsigned i = 0; i < ZC_CLASS_COUNT; i++) {
        const ZeroCCASTNode *arg = zero_cc_ast_get(arena, ref);
        const TypeInfo *type = arg ? ast_node_get_typeinfo(c, arg) : NULL;
        if (!type || !type_is_integer(type) || !zc_fpclass_result_is_const(c, arena, ref)) {
            diag_report_error_at_token(c, "argument %u of __builtin_fpclassify must be an integer constant", i + 1);
            ir_emit_mov_imm(c, out, 0);
            return out;
        }
        arms[i] = ref;
        ref = arg->next;
    }
    const ZeroCCASTNode *arg = zero_cc_ast_get(arena, ref);
    const TypeInfo *type = arg ? ast_node_get_typeinfo(c, arg) : NULL;
    if (!type || arg->next != AST_NULL || !zc_cx_elem_fp_ti(type)) {
        diag_report_error_at_token(c, "__builtin_fpclassify requires five integer constants and one real floating operand");
        ir_emit_mov_imm(c, out, 0);
        return out;
    }
    bool quad = zc_arg_is_f128(c, arena, ref);
    int val = lower_expr(c, arena, ref);
    int exponent, max_exp, min_exp, hi, lo;
    int64_t fraction_mask;
    if (zc_ext80_exp_type(c, type)) {
        hi = zc_alloc_temp(c);
        ir_emit_deref(c, hi, val);
        lo = zc_x87_imm(c, 0);
        fraction_mask = INT64_MAX;
        max_exp = 0x7fff;
        min_exp = 1;
        exponent = zc_ext80_bit_and(c, zc_ext80_signexp(c, val), max_exp);
    } else if (quad) {
        hi = zc_f128_high_word(c, val);
        lo = zc_f128_significand_bits(c, val, hi);
        fraction_mask = 0;
        max_exp = 0x7FFF;
        min_exp = 1;
        exponent = zc_fp_exponent(c, hi, zc_f128_sign_shift(c) - 15, max_exp);
    } else {
        int32_t slot = zc_f64_spill(c, val);
        int low_addr = zc_alloc_temp(c);
        ir_emit_lea(c, low_addr, BE(c)->fp_reg, -slot);
        lo = zc_alloc_temp(c);
        ir_emit_load_32(c, lo, low_addr);
        hi = zc_f64_high(c, slot);
        fraction_mask = 0x000FFFFF;
        max_exp = 0x7FF;
        min_exp = type->is_half ? 1023 - 14 :
            (type->is_bf16 || type->kind == TYPE_KIND_FLOAT ? 1023 - 126 : 1);
        exponent = zc_fp_exponent(c, hi, 20, max_exp);
    }
    int mask = zc_alloc_temp(c), fraction = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, fraction_mask);
    ir_emit_and(c, fraction, hi, mask);
    ir_emit_or(c, fraction, fraction, lo);
    int magnitude = zc_alloc_temp(c);
    ir_emit_or(c, magnitude, fraction, exponent);

    uint16_t finite = c->ir.next_label++, inf = c->ir.next_label++;
    uint16_t tiny = c->ir.next_label++, zero = c->ir.next_label++, done = c->ir.next_label++;
    int special = zc_ovf_cmp_set_imm(c, exponent, max_exp, CC_EQ);
    ir_emit_je(c, special, finite);
    ir_emit_je(c, fraction, inf);
    zc_fpclass_move_result(c, arena, arms[ZC_CLASS_NAN], out);
    ir_emit_jmp(c, done);
    ir_emit_label(c, inf);
    zc_fpclass_move_result(c, arena, arms[ZC_CLASS_INFINITY], out);
    ir_emit_jmp(c, done);
    ir_emit_label(c, finite);
    int normal = zc_ovf_cmp_set_imm(c, exponent, min_exp, CC_GE);
    ir_emit_je(c, normal, tiny);
    zc_fpclass_move_result(c, arena, arms[ZC_CLASS_NORMAL], out);
    ir_emit_jmp(c, done);
    ir_emit_label(c, tiny);
    ir_emit_je(c, magnitude, zero);
    zc_fpclass_move_result(c, arena, arms[ZC_CLASS_SUBNORMAL], out);
    ir_emit_jmp(c, done);
    ir_emit_label(c, zero);
    zc_fpclass_move_result(c, arena, arms[ZC_CLASS_ZERO], out);
    ir_emit_label(c, done);
    return out;
}

/* Builtin lowering (isinf, signbit, float comparisons, copysign): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_fpclass(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        if (callee_is_ident && strcmp(name, "__builtin_fpclassify") == 0) {
            *out_temp = zc_fpclassify_call(c, arena, node->right);
            c->expr.is_float = 0;
            c->expr.is_64 = 0;
            return true;
        }

        if (c->opts.ext80_long_double && callee_is_ident && name) {
            const TypeInfo *type = zc_ext80_exp_typeof(c, arena, node->right);
            bool ext_arg = zc_ext80_exp_type(c, type);
            static const struct {
                const char *name, *plain_alias;
                ZcExt80ClassOp op;
                bool suffix;
            } unary[] = {
                {"__builtin_isinf", "isinf", ZC_XC_ISINF, true},
                {"__builtin_isinf_sign", NULL, ZC_XC_ISINF_SIGN, false},
                {"__builtin_isnan", "isnan", ZC_XC_ISNAN, true},
                {"__builtin_isfinite", NULL, ZC_XC_ISFINITE, true},
                {"__builtin_isnormal", NULL, ZC_XC_ISNORMAL, true},
                {"__builtin_signbit", NULL, ZC_XC_SIGNBIT, true},
            };
            for (size_t i = 0; i < sizeof unary / sizeof unary[0]; i++) {
                size_t n = strlen(unary[i].name);
                bool decay_l = unary[i].suffix && strncmp(name, unary[i].name, n) == 0 &&
                               name[n] == 'l' && name[n + 1] == 0;
                /* Recognize the plain names intercepted by the legacy
                 * handlers too; an ext80 operand is an address, not an int. */
                const char *alias = unary[i].plain_alias;
                bool plain = ext_arg && alias && strcmp(name, alias) == 0 &&
                             !zero_cc_find_local(c, name);
                if (decay_l || plain || (ext_arg && strcmp(name, unary[i].name) == 0)) {
                    int obj = zc_ext80_exp_operand(c, arena, node->right);
                    *out_temp = zc_ext80_classify(c, obj, unary[i].op);
                    c->expr.is_float = 0;
                    return true;
                }
            }
            if (strcmp(name, "__builtin_copysignl") == 0) {
                ASTRef left = node->right;
                const ZeroCCASTNode *arg = zero_cc_ast_get(arena, left);
                if (arg && arg->next != AST_NULL) {
                    int x = zc_ext80_exp_operand(c, arena, left);
                    int y = zc_ext80_exp_operand(c, arena, arg->next);
                    *out_temp = zc_ext80_copy_sign(c, x, y);
                    return true;
                }
            }
        }

        /* __builtin_isinf() / __builtin_isinff() / isinf() - infinity test.
         * In IEEE 754, x != 0.0 && (x * 2.0 == x) holds iff x is +/-inf. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_isinf") == 0 ||
             strcmp(callee->s.str, "__builtin_isinff") == 0 ||
             strcmp(callee->s.str, "__builtin_isinfl") == 0 ||
             (!zero_cc_find_local(c, callee->s.str) &&
              (strcmp(callee->s.str, "isinf") == 0 ||
               strcmp(callee->s.str, "isinff") == 0 ||
               strcmp(callee->s.str, "isinfl") == 0)))) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISINF);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            int two_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, two_i, 2);
            int two_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)two_f, (uint32_t)two_i);

            int zero_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_i, 0);
            int zero_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);

            int mul_temp = zc_alloc_temp(c);
            ir_emit_fmul(c, (uint32_t)mul_temp, (uint32_t)arg_temp, (uint32_t)two_f);

            int c1 = zc_alloc_temp(c);
            ir_emit_cmp(c, arg_temp, zero_f);
            ir_emit_cond_set(c, c1, CC_NE);

            int c2 = zc_alloc_temp(c);
            ir_emit_cmp(c, mul_temp, arg_temp);
            ir_emit_cond_set(c, c2, CC_EQ);

            int res_temp = zc_alloc_temp(c);
            ir_emit_and(c, res_temp, c1, c2);
            c->expr.is_float = 0;
            *out_temp = res_temp;
            return true;
        }

        /* __builtin_isinf_sign(x): -1, 0 or 1. It has no libm symbol. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_isinf_sign") == 0) {
            int inf, sign;
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                inf = zc_f128_classify(c, addr, ZC_F128_CLASS_ISINF);
                sign = zc_f128_classify(c, addr, ZC_F128_CLASS_SIGNBIT);
            } else {
                int value = lower_expr(c, arena, node->right);
                if (!c->expr.is_float) {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)value);
                    value = conv;
                }
                int exp = zc_f64_exponent(c, value);
                int32_t slot = zc_f64_spill(c, value);
                int hi = zc_alloc_temp(c);
                bool ilp32 = zc_target_is_32bit(c);
                if (ilp32) ir_emit_load_32(c, hi, zc_f64_hi_addr(c, slot));
                else ir_emit_load(c, hi, BE(c)->fp_reg, -slot);
                int shift = zc_alloc_temp(c);
                ir_emit_mov_imm(c, shift, ilp32 ? 31 : 63);
                sign = zc_alloc_temp(c);
                ir_emit_shr(c, sign, hi, shift);
                /* x * 2 == x also holds for zero, so require the all-ones
                 * exponent and an ordered value. */
                int top = zc_ovf_cmp_set_imm(c, exp, 0x7FF, CC_EQ);
                int twice = zc_alloc_temp(c);
                ir_emit_fadd(c, (uint32_t)twice, (uint32_t)value, (uint32_t)value);
                int same = zc_alloc_temp(c);
                ir_emit_cmp(c, twice, value);
                ir_emit_cond_set(c, same, CC_EQ);
                int ordered = zc_alloc_temp(c);
                ir_emit_cmp(c, value, value);
                ir_emit_cond_set(c, ordered, CC_EQ);
                inf = zc_ovf_and(c, zc_ovf_and(c, top, same), ordered);
            }
            int negative = zc_ovf_and(c, inf, sign);
            int once = zc_alloc_temp(c);
            ir_emit_sub(c, once, inf, negative);
            int res_temp = zc_alloc_temp(c);
            ir_emit_sub(c, res_temp, once, negative);
            c->expr.is_float = 0;
            c->expr.is_64 = 0;
            *out_temp = res_temp;
            return true;
        }

        /* __builtin_signbit() / __builtin_signbitf() - sign bit test.
         * Returns 1 if sign bit is set (negative), 0 otherwise. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_signbit") == 0 ||
             strcmp(callee->s.str, "__builtin_signbitf") == 0 ||
             strcmp(callee->s.str, "__builtin_signbitl") == 0)) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_SIGNBIT);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            int32_t slot = zc_f64_spill(c, arg_temp);
            int int_temp = zc_alloc_temp(c);
            bool ilp32 = zc_target_is_32bit(c);
            if (ilp32) {
                ir_emit_load_32(c, int_temp, zc_f64_hi_addr(c, slot));
            } else {
                ir_emit_load(c, int_temp, BE(c)->fp_reg, -slot);
            }
            int shift_imm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, shift_imm, ilp32 ? 31 : 63);
            int res_temp = zc_alloc_temp(c);
            ir_emit_shr(c, res_temp, int_temp, shift_imm);
            c->expr.is_float = 0;
            *out_temp = res_temp;
            return true;
        }

        /* IEEE 754-2008 comparison predicates (C11 <math.h>), also
         * available as GCC builtins.  All reduce to ordinary FP
         * compares: in IEEE 754 a relational compare being true
         * already implies both operands are ordered (non-NaN).
         *   isless(x,y)         == x < y
         *   islessequal(x,y)    == x <= y
         *   isgreater(x,y)      == x > y
         *   isgreaterequal(x,y) == x >= y
         *   islessgreater(x,y)  == (x < y) || (x > y)
         *   isunordered(x,y)    == !((x <= y) || (x >= y))
         * Return int 0/1; the f/l width variants are accepted
         * (ZeroCC holds all FP values as 64-bit double).  Note the
         * prefix order below: islessequal/islessgreater must be
         * tested before isless, isgreaterequal before isgreater. */
        if (callee_is_ident && callee->s.str) {
            const char *bn = callee->s.str;
            if (strncmp(bn, "__builtin_islessequal", 19) == 0 ||
                strncmp(bn, "__builtin_islessgreater", 21) == 0 ||
                strncmp(bn, "__builtin_isunordered", 19) == 0 ||
                strncmp(bn, "__builtin_isless", 14) == 0 ||
                strncmp(bn, "__builtin_isgreater", 17) == 0 ||
                strncmp(bn, "__builtin_isgreaterequal", 22) == 0) {
                ASTRef ia1 = node->right;
                ZeroCCASTNode *a1n = zero_cc_ast_get(arena, ia1);
                ASTRef ia2 = (a1n && a1n->next != AST_NULL) ? a1n->next : AST_NULL;
                if (!zc_arg_is_f128(c, arena, ia1) && !zc_arg_is_f128(c, arena, ia2) &&
                    (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, ia1)) ||
                     zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, ia2)))) {
                    int x = zc_ext80_exp_operand(c, arena, ia1);
                    int y = zc_ext80_exp_operand(c, arena, ia2);
                    if (strncmp(bn, "__builtin_isunordered", 19) == 0) {
                        int xn = zc_ext80_classify(c, x, ZC_XC_ISNAN);
                        int yn = zc_ext80_classify(c, y, ZC_XC_ISNAN);
                        *out_temp = zc_alloc_temp(c);
                        ir_emit_or(c, *out_temp, xn, yn);
                    } else if (strncmp(bn, "__builtin_islessgreater", 21) == 0) {
                        int lt = zc_ext80_compare(c, x, y, TK_LT);
                        int gt = zc_ext80_compare(c, x, y, TK_GT);
                        *out_temp = zc_alloc_temp(c);
                        ir_emit_or(c, *out_temp, lt, gt);
                    } else {
                        ZeroCCTokType op = strncmp(bn, "__builtin_islessequal", 19) == 0 ? TK_LE :
                            strncmp(bn, "__builtin_isgreaterequal", 22) == 0 ? TK_GE :
                            strncmp(bn, "__builtin_isless", 14) == 0 ? TK_LT : TK_GT;
                        *out_temp = zc_ext80_compare(c, x, y, op);
                    }
                    c->expr.is_float = 0;
                    return true;
                }
                if (zc_arg_is_f128(c, arena, ia1) || zc_arg_is_f128(c, arena, ia2)) {
                    /* Quad operands: the tf2 compare helpers return
                     * -1/0/+1 (unordtf2: 1 iff unordered); the scalar
                     * predicates map onto compares against 0. A
                     * non-quad operand converts through the usual
                     * value path. */
                    int xa = zc_f128_lower_value(c, arena, ia1);
                    int ya = zc_f128_lower_value(c, arena, ia2);
                    int res_temp;
                    if (strncmp(bn, "__builtin_isunordered", 19) == 0) {
                        int cr = zc_emit_f128_cmp_call(c, "__unordtf2", xa, ya);
                        res_temp = zc_ovf_cmp_set_imm(c, cr, 0, CC_NE);
                    } else if (strncmp(bn, "__builtin_islessgreater", 21) == 0) {
                        int cl = zc_emit_f128_cmp_call(c, "__lttf2", xa, ya);
                        int ls = zc_ovf_cmp_set_imm(c, cl, 0, CC_LT);
                        int cg = zc_emit_f128_cmp_call(c, "__gttf2", xa, ya);
                        int gs = zc_ovf_cmp_set_imm(c, cg, 0, CC_GT);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_or(c, (uint32_t)res_temp, (uint32_t)ls, (uint32_t)gs);
                    } else if (strncmp(bn, "__builtin_islessequal", 19) == 0) {
                        int cr = zc_emit_f128_cmp_call(c, "__letf2", xa, ya);
                        res_temp = zc_ovf_cmp_set_imm(c, cr, 0, CC_LE);
                    } else if (strncmp(bn, "__builtin_isgreaterequal", 22) == 0) {
                        int cr = zc_emit_f128_cmp_call(c, "__getf2", xa, ya);
                        res_temp = zc_ovf_cmp_set_imm(c, cr, 0, CC_GE);
                    } else if (strncmp(bn, "__builtin_isless", 14) == 0) {
                        int cr = zc_emit_f128_cmp_call(c, "__lttf2", xa, ya);
                        res_temp = zc_ovf_cmp_set_imm(c, cr, 0, CC_LT);
                    } else {
                        int cr = zc_emit_f128_cmp_call(c, "__gttf2", xa, ya);
                        res_temp = zc_ovf_cmp_set_imm(c, cr, 0, CC_GT);
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_temp;
                    return true;
                }
                int t_x = lower_expr(c, arena, ia1);
                if (!c->expr.is_float) {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                    t_x = conv;
                }
                int t_y = lower_expr(c, arena, ia2);
                if (!c->expr.is_float) {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_y);
                    t_y = conv;
                }
                int res_temp = zc_alloc_temp(c);
                if (strncmp(bn, "__builtin_isunordered", 19) == 0) {
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, res_temp, 12); /* CC_FP_UNORD */
                } else if (strncmp(bn, "__builtin_islessgreater", 21) == 0) {
                    int t_lt = zc_alloc_temp(c);
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, t_lt, CC_LT);
                    int t_gt = zc_alloc_temp(c);
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, t_gt, CC_GT);
                    ir_emit_or(c, res_temp, t_lt, t_gt);
                } else if (strncmp(bn, "__builtin_islessequal", 19) == 0) {
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, res_temp, CC_LE);
                } else if (strncmp(bn, "__builtin_isgreaterequal", 22) == 0) {
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, res_temp, CC_GE);
                } else if (strncmp(bn, "__builtin_isless", 14) == 0) {
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, res_temp, CC_LT);
                } else { /* __builtin_isgreater[f/l] */
                    ir_emit_cmp(c, t_x, t_y);
                    ir_emit_cond_set(c, res_temp, CC_GT);
                }
                c->expr.is_float = 0;
                *out_temp = res_temp;
                return true;
            }
        }

        /* __builtin_isnan(x) / isnan(x) - NaN is the only value that is not
         * equal to itself. The strncmp length must be the full 15 chars:
         * at 13 ("__builtin_isn") this block also captured
         * __builtin_isnormal, shadowing its handler below. */
        if (callee_is_ident && callee->s.str &&
            (strncmp(callee->s.str, "__builtin_isnan", 15) == 0 ||
             (!zero_cc_find_local(c, callee->s.str) &&
              (strcmp(callee->s.str, "isnan") == 0 ||
               strcmp(callee->s.str, "isnanf") == 0 ||
               strcmp(callee->s.str, "isnanl") == 0)))) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISNAN);
                return true;
            }
            int t_x = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int res_temp = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x, t_x);
            ir_emit_cond_set(c, res_temp, 12); /* CC_FP_UNORD (setp) */
            c->expr.is_float = 0;
            *out_temp = res_temp;
            return true;
        }

        /* __builtin_isfinite(x) - neither inf nor NaN:
         * (x * 0 == 0) && (x == x).  x*0 is NaN for inf/NaN (unordered
         * -> false), 0 for finite (ordered -> true). */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_isfinite", 18) == 0) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISFINITE);
                return true;
            }
            int t_x = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int zero_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_i, 0);
            int zero_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
            int t_x0 = zc_alloc_temp(c);
            ir_emit_fmul(c, (uint32_t)t_x0, (uint32_t)t_x, (uint32_t)zero_f);
            int t_zero = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x0, zero_f);
            ir_emit_cond_set(c, t_zero, CC_EQ);
            int t_eq = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x, t_x);
            ir_emit_cond_set(c, t_eq, CC_EQ);
            int res_temp = zc_alloc_temp(c);
            ir_emit_and(c, res_temp, t_zero, t_eq);
            c->expr.is_float = 0;
            *out_temp = res_temp;
            return true;
        }

        /* Test the exponent, not an arithmetic approximation. */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_isnormal", 18) == 0) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISNORMAL);
                return true;
            }
            const ZeroCCASTNode *arg = zero_cc_ast_get(arena, node->right);
            const TypeInfo *type = arg ? ast_node_get_typeinfo(c, arg) : NULL;
            int value = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, conv, value);
                value = conv;
            }
            int exp = zc_f64_exponent(c, value);
            /* Widened float subnormals are normal as doubles. The smallest
             * normal float has binary64 biased exponent 1023 - 126. */
            int min_exp = type && type->kind == TYPE_KIND_FLOAT ? 1023 - 126 : 1;
            int above_subnormal = zc_ovf_cmp_set_imm(c, exp, min_exp, CC_GE);
            int finite = zc_ovf_cmp_set_imm(c, exp, 0x7FF, CC_LT);
            *out_temp = zc_ovf_and(c, above_subnormal, finite);
            c->expr.is_float = 0;
            return true;
        }

        /* __builtin_copysign(x, y) - magnitude of x with the sign
         * of y (IEEE 754-2008).  Bit surgery: clear x's sign bit and
         * set it from y's. */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_copysign", 16) == 0) {
            ASTRef ca1 = node->right;
            ZeroCCASTNode *ca1n = zero_cc_ast_get(arena, ca1);
            ASTRef ca2 = (ca1n && ca1n->next != AST_NULL) ? ca1n->next : AST_NULL;
            if (zc_arg_is_f128(c, arena, ca1) || zc_arg_is_f128(c, arena, ca2)) {
                /* Quad: copy x's object, replace its sign bit (bit 63
                 * of the hi half) with y's. */
                int xa = zc_f128_lower_value(c, arena, ca1);
                int ya = zc_f128_lower_value(c, arena, ca2);
                int obj = zc_emit_f128_copy(c, xa);
                int xh = zc_f128_high_word(c, obj);
                int yh = zc_f128_high_word(c, ya);
                bool ilp32 = zc_rv32_scalar_quad(c);
                int m_mag = zc_alloc_temp(c); ir_emit_mov_imm(c, m_mag, ilp32 ? INT32_MAX : INT64_MAX);
                int mag = zc_alloc_temp(c); ir_emit_and(c, mag, xh, m_mag);
                int m_sgn = zc_alloc_temp(c); ir_emit_mov_imm(c, m_sgn, ilp32 ? INT32_MIN : INT64_MIN);
                int sgn = zc_alloc_temp(c); ir_emit_and(c, sgn, yh, m_sgn);
                int nh = zc_alloc_temp(c); ir_emit_or(c, nh, mag, sgn);
                zc_f128_store_high_word(c, obj, nh);
                c->expr.is_float = 0;
                *out_temp = obj;
                return true;
            }
            int t_x = lower_expr(c, arena, ca1);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int t_y = lower_expr(c, arena, ca2);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_y);
                t_y = conv;
            }
            if (zc_target_is_32bit(c)) {
                *out_temp = zc_f64_copysign_ilp32(c, t_x, t_y);
                c->expr.is_float = 1;
                return true;
            }
            int32_t slot = zc_f64_spill(c, t_y);
            int y_int = zc_alloc_temp(c);
            ir_emit_load(c, y_int, BE(c)->fp_reg, -slot);
            int sh63 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sh63, 63);
            int y_sign = zc_alloc_temp(c);
            ir_emit_shr(c, y_sign, y_int, sh63);
            int sign_mask = zc_alloc_temp(c);
            ir_emit_shl(c, sign_mask, y_sign, sh63);
            ir_emit_fstore(c, (uint32_t)t_x, TEMP_NONE, -slot);
            int x_int = zc_alloc_temp(c);
            ir_emit_load(c, x_int, BE(c)->fp_reg, -slot);
            int nosig_mask = zc_alloc_temp(c);
            ir_emit_mov_imm(c, nosig_mask, 0x7FFFFFFFFFFFFFFFLL);
            int res_int = zc_alloc_temp(c);
            ir_emit_and(c, res_int, x_int, nosig_mask);
            ir_emit_or(c, res_int, res_int, sign_mask);
            ir_emit_store(c, res_int, BE(c)->fp_reg, -slot);
            int res_temp = zc_alloc_temp(c);
            ir_emit_fload(c, (uint32_t)res_temp, TEMP_NONE, -slot);
            c->expr.is_float = 1;
            *out_temp = res_temp;
            return true;
        }
    return false;
}
