/* AST Lowering - fpconst builtins (Sprint 378, from lowering/builtins/g2.c) */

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

/* Byte reversal within one ILP32 GPR. */
static int zc_bswap64_word(ZeroCCCompiler *c, int word) {
    int out = zc_alloc_temp(c), mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, out, 0);
    ir_emit_mov_imm(c, mask, 0xFF);
    for (int i = 0; i < 4; i++) {
        int byte = zc_alloc_temp(c);
        int src_shift = zc_alloc_temp(c), dst_shift = zc_alloc_temp(c);
        ir_emit_mov_imm(c, src_shift, i * 8);
        ir_emit_mov_imm(c, dst_shift, (3 - i) * 8);
        ir_emit_shr(c, byte, word, src_shift);
        ir_emit_and(c, byte, byte, mask);
        ir_emit_shl(c, byte, byte, dst_shift);
        ir_emit_or(c, out, out, byte);
    }
    return out;
}

/* Recognize only literal binary zero with unary signs. Do not drop
 * evaluation of variables or expressions with side effects. */
static bool zc_fmin_literal_zero(ZeroCCASTArena *arena, ASTRef ref, bool *negative) {
    const ZeroCCASTNode *arg = zero_cc_ast_get(arena, ref);
    bool negate = false;
    while (arg && arg->tag == NODE_UNOP && (arg->aux.op == TK_PLUS || arg->aux.op == TK_MINUS)) {
        if (arg->aux.op == TK_MINUS) negate = !negate;
        arg = zero_cc_ast_get(arena, arg->left);
    }
    if (!arg) return false;
    if (arg->tag == NODE_INT && arg->int_val == 0 && !(arg->flags & 8u)) {
        *negative = false; /* integer -0 converts to positive double zero */
        return true;
    }
    if (arg->tag != NODE_FLOAT || (arg->flags & ~1u) != 0 || arg->float_val != 0.0) return false;
    uint64_t bits = 0;
    memcpy(&bits, &arg->float_val, sizeof(bits));
    *negative = (bits >> 63) != (uint64_t)negate;
    return true;
}

/* Builtin lowering (nan, inf, huge_val, bswap64, abs): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_fpconst(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    /* GCC folds the two zero literals to negative zero if either is
     * negative. libm providers differ on ties; keep the builtin fold
     * independent of the linker and leave normal fmin calls alone. */
    if (callee_is_ident && name && strcmp(name, "__builtin_fmin") == 0) {
        const ZeroCCASTNode *left = zero_cc_ast_get(arena, node->right);
        const ZeroCCASTNode *right = left ? zero_cc_ast_get(arena, left->next) : NULL;
        bool a_neg, b_neg;
        if (right && right->next == AST_NULL &&
            zc_fmin_literal_zero(arena, node->right, &a_neg) &&
            zc_fmin_literal_zero(arena, left->next, &b_neg)) {
            double value = a_neg || b_neg ? -0.0 : 0.0;
            *out_temp = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, *out_temp, zc_rodata_double_offset(c, value));
            c->expr.is_float = 1;
            return true;
        }
    }

        /* __builtin_inf{,f,l,f16,f32,f64,f128,f32x,f64x,f128x,f16b}()
         * / __builtin_nan.../ __builtin_nans...(payload string): FP
         * special constants (c-torture ieee/copysign1/2 + the
         * *_builtin-issignaling-1 family). The string argument (when
         * present) is ignored. ZeroCC models every FP width (float,
         * double, long double, _FloatN, __bf16) as 8-byte double, so
         * every spelling emits the same double-width bit pattern -
         * the caller's conversion does any narrowing. Previously the
         * suffixed variants were emitted as undefined external calls
         * (link failure). */
        if (callee_is_ident && callee->s.str) {
            const char *fn159 = callee->s.str;
            if ((strncmp(fn159, "__builtin_nans", 14) == 0 &&
                 zc_fp_special_suffix(fn159 + 14)) ||
                (strncmp(fn159, "__builtin_nan", 13) == 0 &&
                 zc_fp_special_suffix(fn159 + 13)) ||
                (strncmp(fn159, "__builtin_inf", 13) == 0 &&
                 zc_fp_special_suffix(fn159 + 13))) {
                bool is_nan = (fn159[10] == 'n');
                bool is_signaling = (strncmp(fn159, "__builtin_nans", 14) == 0);
                /* Quad model: the f128 spellings (or any use typed
                 * __float128) produce the 16-byte pattern directly -
                 * the double pattern below, widened through
                 * __extenddftf2, would quiet an sNaN and misplace the
                 * payload. Payload strings stay ignored (the double
                 * path's convention); the sNaN pattern carries one
                 * payload bit just below the quiet bit. */
                {
                    const char *sfx = fn159 + (is_signaling ? 14 : 13);
                    TypeInfo *rti = ast_node_get_typeinfo(c, node);
                    if (c->opts.ext80_long_double && (zc_ext80_exp_type(c, rti) || strcmp(sfx, "l") == 0)) {
                        uint64_t sig = !is_nan ? UINT64_C(0x8000000000000000) :
                            is_signaling ? UINT64_C(0x8000000000000001) : UINT64_C(0xc000000000000000);
                        *out_temp = zc_emit_f128_const(c, sig, 0x7fff);
                        c->expr.is_float = 0;
                        return true;
                    }
                    if (zc_f128_active(c) &&
                        (zc_ti_is_quad(c, rti) || strcmp(sfx, "f128") == 0)) {
                        uint64_t hi = !is_nan ? 0x7FFF000000000000ULL
                                    : is_signaling ? 0x7FFF400000000000ULL
                                                   : 0x7FFF800000000000ULL;
                        int qa = zc_emit_f128_const(c, 0, hi);
                        c->expr.is_float = 0;
                        *out_temp = qa;
                        return true;
                    }
                }
            /* qNaN: exp all-ones, quiet bit set, payload 1;
             * sNaN: exp all-ones, quiet bit CLEAR, payload 1;
             * inf: exp all-ones, mantissa 0. */
            uint64_t fpbits = !is_nan ? 0x7FF0000000000000ULL
                          : is_signaling ? 0x7FF0000000000001ULL
                                         : 0x7FF8000000000000ULL;
            double fpc; memcpy(&fpc, &fpbits, sizeof(fpc));
            size_t fpad = (8 - (c->out.rodata_section.length % 8)) % 8;
            if (fpad) {
                uint8_t z8[8] = {0};
                zero_cc_buf_put_bytes(&c->out.rodata_section, z8, fpad);
            }
            size_t fro_off = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section, &fpc, sizeof(double));
            int ft = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)ft, (int64_t)fro_off);
            c->expr.is_float = 1;
            *out_temp = ft;
            return true;
            }
        }

        /* __builtin_issignaling(x) - 1 iff x is a SIGNALING NaN
         * (exponent all-ones, mantissa non-zero, quiet bit clear).
         * C23 7.12.1.4; all width spellings share the name (GCC
         * overloads by the argument type; ZeroCC holds every FP value
         * as 64-bit double, so the double bit test is the test).
         * (c-torture execute/ieee/ builtin-issignaling-1.) */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_issignaling") == 0) {
            if (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->right))) {
                int obj = lower_expr(c, arena, node->right);
                *out_temp = zc_ext80_classify(c, obj, ZC_XC_ISSIGNALING);
                c->expr.is_float = 0;
                return true;
            }
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->expr.is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISSIGNALING);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t slot = c->loc.stack_frame;
            ir_emit_fstore(c, (uint32_t)arg_temp, TEMP_NONE, -slot);
            int bits = zc_alloc_temp(c);
            ir_emit_load(c, bits, BE(c)->fp_reg, -slot);   /* bit pattern */
            int t_exp = zc_alloc_temp(c);
            int sh1 = zc_alloc_temp(c); ir_emit_mov_imm(c, sh1, 52);
            ir_emit_shr(c, t_exp, bits, sh1);
            int m1 = zc_alloc_temp(c); ir_emit_mov_imm(c, m1, 0x7FF);
            ir_emit_and(c, t_exp, t_exp, m1);
            int eq_exp = zc_ovf_cmp_set_imm(c, t_exp, 0x7FF, CC_EQ);
            int t_man = zc_alloc_temp(c);
            int m2 = zc_alloc_temp(c); ir_emit_mov_imm(c, m2, (int64_t)0x000FFFFFFFFFFFFFULL);
            ir_emit_and(c, t_man, bits, m2);
            int ne_man = zc_ovf_cmp_set_imm(c, t_man, 0, CC_NE);
            int t_q = zc_alloc_temp(c);
            int sh2 = zc_alloc_temp(c); ir_emit_mov_imm(c, sh2, 51);
            ir_emit_shr(c, t_q, bits, sh2);
            int m3 = zc_alloc_temp(c); ir_emit_mov_imm(c, m3, 1);
            ir_emit_and(c, t_q, t_q, m3);
            int quiet = zc_ovf_cmp_set_imm(c, t_q, 0, CC_EQ);
            int res = zc_ovf_and(c, zc_ovf_and(c, eq_exp, ne_man), quiet);
            c->expr.is_float = 0;
            *out_temp = res;
            return true;
        }

        /* __builtin_bswap64(x) - byte-swap a 64-bit value:
         * byte i of the result is byte (7-i) of x.
         * (c-torture execute/bswap-1.c - previously emitted as an
         * undefined external call and segfaulted at runtime). */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_bswap64") == 0) {
            ASTRef b64_arg = node->right;
            if (zc_target_is_32bit(c)) {
                int pair = zc_operand_to64(c, arena, b64_arg);
                int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c), result = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, lo, pair);
                ir_emit_hi64(c, hi, pair);
                int rev_lo = zc_bswap64_word(c, lo), rev_hi = zc_bswap64_word(c, hi);
                ir_emit_mk64(c, result, rev_hi, rev_lo);
                c->expr.is_float = 0;
                c->expr.is_64 = 1;
                *out_temp = result;
                return true;
            }
            int s_a = lower_expr(c, arena, b64_arg);
            int s_ff = zc_alloc_temp(c); ir_emit_mov_imm(c, s_ff, 0xFF);
            int s_b[8];
            int sh[8] = {0, 8, 16, 24, 32, 40, 48, 56};
            int shd[8] = {56, 48, 40, 32, 24, 16, 8, 0};
            for (int i = 0; i < 8; i++) {
                int s_s = zc_alloc_temp(c); ir_emit_mov_imm(c, s_s, sh[i]);
                int s_t = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op=OP_SHR,.temp_dest=(uint32_t)s_t,
                    .temp_src1=(uint32_t)s_a,.temp_src2=(uint32_t)s_s});
                s_b[i] = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)s_b[i],
                    .temp_src1=(uint32_t)s_t,.temp_src2=(uint32_t)s_ff});
            }
            int s_r = zc_alloc_temp(c);
            for (int i = 0; i < 8; i++) {
                int s_s = zc_alloc_temp(c); ir_emit_mov_imm(c, s_s, shd[i]);
                int s_t = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op=OP_SHL,.temp_dest=(uint32_t)s_t,
                    .temp_src1=(uint32_t)s_b[i],.temp_src2=(uint32_t)s_s});
                if (i == 0) {
                    ir_emit_mov_reg(c, s_r, s_t);
                    continue;
                }
                ir_emit(c, (Instr){.op=OP_OR,.temp_dest=(uint32_t)s_r,
                    .temp_src1=(uint32_t)s_r,.temp_src2=(uint32_t)s_t});
            }
            c->expr.is_float = 0;
            *out_temp = s_r;
            return true;
        }

        /* __builtin_huge_val{,f,l}() - infinity (C11 <math.h> macros;
         * the __builtin_inf* spellings are handled by the FP
         * special-constant matcher above). */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_huge_val") == 0 ||
             strcmp(callee->s.str, "__builtin_huge_valf") == 0 ||
             strcmp(callee->s.str, "__builtin_huge_valf128") == 0 ||
             strcmp(callee->s.str, "__builtin_huge_vall") == 0)) {
            TypeInfo *rti = ast_node_get_typeinfo(c, node);
            if (c->opts.ext80_long_double && (zc_ext80_exp_type(c, rti) || strcmp(callee->s.str, "__builtin_huge_vall") == 0)) {
                *out_temp = zc_emit_f128_const(c, UINT64_C(0x8000000000000000), 0x7fff);
                c->expr.is_float = 0;
                return true;
            }
            if (zc_ti_is_quad(c, rti)) {
                int qa = zc_emit_f128_const(c, 0, 0x7FFF000000000000ULL);
                c->expr.is_float = 0;
                *out_temp = qa;
                return true;
            }
            /* Infinity bit pattern: sign=0, exp=all-ones, mantissa=0 */
            union { double d; int64_t i; } u;
            u.i = 0x7FF0000000000000LL;
            double inf = u.d;
            size_t pad = (8 - (c->out.rodata_section.length % 8)) % 8;
            if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z8, pad); }
            size_t rodata_offset = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section, &inf, sizeof(double));
            int temp = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)temp, (int64_t)rodata_offset);
            c->expr.is_float = 1;
            *out_temp = temp;
            return true;
        }

        /* llabs() / labs() / imaxabs() / abs() / uabs() / ulabs() /
         * ullabs() / umaxabs() - integer absolute value.
         *
         * uabs/ulabs (c-torture execute/builtins/uabs-1..3): GCC treats
         * them as builtins too - the same inline abs sequence, the result
         * just has the unsigned type (the |INT_MIN| bit pattern is the
         * correct unsigned value, so the shared lowering is exact).
         *
         * GCC semantics (calibrated against gcc-14 at -O0/-O1/-O2, 2026):
         * the builtin is used at every builtin-recognized call site -
         * even when the program declares/defines the function itself and
         * even for non-constant (volatile, global) arguments - as long as
         * it is not disabled with -fno-builtin / -fno-builtin-<name>.
         * GCC emits the inline abs sequence (neg/cmovs) at every -O level
         * and never calls the user's definition from those sites (the user
         * function still exists in the binary; -fno-builtin[-name] forces
         * the real call in every case, even for constant arguments). The
         * explicit __builtin_<name> form always uses the builtin, even
         * under -fno-builtin. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_llabs") == 0 ||
             strcmp(callee->s.str, "llabs") == 0 ||
             strcmp(callee->s.str, "__builtin_labs") == 0 ||
             strcmp(callee->s.str, "labs") == 0 ||
             strcmp(callee->s.str, "__builtin_ulabs") == 0 ||
             strcmp(callee->s.str, "ulabs") == 0 ||
             strcmp(callee->s.str, "__builtin_ullabs") == 0 ||
             strcmp(callee->s.str, "ullabs") == 0 ||
             strcmp(callee->s.str, "__builtin_umaxabs") == 0 ||
             strcmp(callee->s.str, "umaxabs") == 0 ||
             strcmp(callee->s.str, "__builtin_imaxabs") == 0 ||
             strcmp(callee->s.str, "imaxabs") == 0 ||
             strcmp(callee->s.str, "__builtin_abs") == 0 ||
             strcmp(callee->s.str, "abs") == 0 ||
             strcmp(callee->s.str, "__builtin_uabs") == 0 ||
             strcmp(callee->s.str, "uabs") == 0)) {
            const char *bname = callee->s.str;
            const char *bplain =
                (strncmp(bname, "__builtin_", 10) == 0) ? bname + 10 : bname;
            bool b_builtin_form = (bname != bplain);
            bool b_builtin = b_builtin_form || !zero_cc_no_builtin(c, bplain);
            if (b_builtin) {
            bool is_32bit = (strcmp(callee->s.str, "__builtin_abs") == 0 ||
                             strcmp(callee->s.str, "abs") == 0 ||
                             strcmp(callee->s.str, "__builtin_uabs") == 0 ||
                             strcmp(callee->s.str, "uabs") == 0);
            /* uabs/ulabs return the UNSIGNED type: the 32-bit result must
             * be zero-extended, not sign-extended, or a consumer in an
             * unsigned context (cmp against 1U+INT_MAX etc.) sees
             * 0xFFFFFFFF80000000 where 0x0000000080000000 belongs
             * (c-torture uabs-2 `uabs(imin-1) != 1U+INT_MAX`).  The 64-bit
             * paths need no tail extend (the 64-bit abs bits are correct
             * for both readings, incl. LONG_MIN). */
            bool is_uabs32 = (strcmp(callee->s.str, "__builtin_uabs") == 0 ||
                              strcmp(callee->s.str, "uabs") == 0);
            /* ILP32: long is 32-bit, and a long long lives in a register
             * pair that the one-register sequence below cannot negate. */
            bool ilp32 = zc_target_is_32bit(c);
            if (ilp32 && (strcmp(bplain, "labs") == 0 || strcmp(bplain, "ulabs") == 0)) {
                is_32bit = true;
                is_uabs32 = bplain[0] == 'u';
            }
            if (ilp32 && !is_32bit) {
                /* (x ^ sign) - sign */
                int x = zc_operand_to64(c, arena, node->right);
                int count = zc_alloc_temp(c);
                ir_emit_mov_imm(c, count, 63);
                int sign = zc_alloc_temp(c);
                ir_emit_sar64(c, sign, x, count);
                int flipped = zc_alloc_temp(c);
                ir_emit_xor64(c, flipped, x, sign);
                int wide = zc_alloc_temp(c);
                ir_emit_sub64(c, wide, flipped, sign);
                c->expr.is_float = 0;
                c->expr.is_64 = 1;
                *out_temp = wide;
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (ilp32 && c->expr.is_64) {
                int narrow = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, narrow, arg_temp);
                arg_temp = narrow;
                c->expr.is_64 = 0;
            }
            if (is_32bit) {
                ir_emit_sext(c, arg_temp, 4);
            }
            int zero_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_temp, 0);
            int cond_temp = zc_alloc_temp(c);
            ir_emit_cmp(c, arg_temp, zero_temp);
            ir_emit_cond_set(c, cond_temp, CC_LT);
            uint16_t pos_label = c->ir.next_label++;
            uint16_t end_label = c->ir.next_label++;
            ir_emit_je(c, (uint32_t)cond_temp, pos_label);
            int neg_temp = zc_alloc_temp(c);
            ir_emit_sub(c, neg_temp, zero_temp, arg_temp);
            int res_temp = zc_alloc_temp(c);
            ir_emit_mov_reg(c, res_temp, neg_temp);
            ir_emit_jmp(c, end_label);
            ir_emit_label(c, pos_label);
            ir_emit_mov_reg(c, res_temp, arg_temp);
            ir_emit_label(c, end_label);
            if (is_32bit) {
                if (is_uabs32) ir_emit_zext(c, res_temp, 4);
                else ir_emit_sext(c, res_temp, 4);
            }
            c->expr.is_float = 0;
            *out_temp = res_temp;
            return true;
            } /* b_builtin */
        }

        /* __builtin_fabs() / __builtin_fabsf() - absolute value.
         * Clears the sign bit (bit 63) in IEEE 754 representation. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_fabs") == 0 ||
             strcmp(callee->s.str, "__builtin_fabsf") == 0 ||
             strcmp(callee->s.str, "__builtin_fabsf128") == 0 ||
             strcmp(callee->s.str, "__builtin_fabsl") == 0)) {
            if (c->opts.ext80_long_double && strcmp(callee->s.str, "__builtin_fabsl") == 0) {
                int obj = zc_ext80_exp_operand(c, arena, node->right);
                *out_temp = zc_ext80_copy_sign(c, obj, TEMP_NONE);
                return true;
            }
            if (zc_arg_is_f128(c, arena, node->right)) {
                /* Quad: clear the sign bit (bit 63 of the hi half) in
                 * a copy of the object. */
                int addr = lower_expr(c, arena, node->right);
                int obj = zc_emit_f128_copy(c, addr);
                int hi = zc_f128_high_word(c, obj);
                int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, zc_rv32_scalar_quad(c) ? INT32_MAX : INT64_MAX);
                int nh = zc_alloc_temp(c); ir_emit_and(c, nh, hi, m);
                zc_f128_store_high_word(c, obj, nh);
                c->expr.is_float = 0;
                *out_temp = obj;
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->expr.is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            if (zc_target_is_32bit(c)) {
                /* The 64-bit mask below only reaches the low word on a
                 * 32-bit target: take the sign from +0.0 instead. */
                int zi = zc_alloc_temp(c); ir_emit_mov_imm(c, zi, 0);
                int zf = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)zf, (uint32_t)zi);
                *out_temp = zc_f64_copysign_ilp32(c, arg_temp, zf);
                c->expr.is_float = 1;
                return true;
            }
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t slot = c->loc.stack_frame;
            ir_emit_fstore(c, (uint32_t)arg_temp, TEMP_NONE, -slot);
            int int_temp = zc_alloc_temp(c);
            ir_emit_load(c, int_temp, BE(c)->fp_reg, -slot);
            int mask_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, mask_temp, 0x7FFFFFFFFFFFFFFFLL);
            int abs_int = zc_alloc_temp(c);
            ir_emit_and(c, abs_int, int_temp, mask_temp);
            ir_emit_store(c, abs_int, BE(c)->fp_reg, -slot);
            int res_temp = zc_alloc_temp(c);
            ir_emit_fload(c, (uint32_t)res_temp, TEMP_NONE, -slot);
            c->expr.is_float = 1;
            *out_temp = res_temp;
            return true;
        }
    return false;
}
