/* AST Lowering - builtin lowering groups, part 2 (split from lowering/builtins/builtins.c) */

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


/* Builtin lowering group 4: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp4(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        /* __builtin_{ffs,ctz,clz,clrsb,popcount,parity}{,l,ll}(x) -
         * 32-bit and 64-bit integer bit manipulation builtins.
         * Constant arguments fold at compile time; runtime arguments
         * use branchless binary-search / SWAR sequences (~20-40 IR ops). */
        if (callee_is_ident && callee->s.str &&
            zc_is_bitop_builtin_name(callee->s.str)) {
            ASTRef b_arg = node->right;
            const char *bname = callee->s.str;
            int nbits = zc_bitop_width(c, bname);
            int64_t cval = 0;
            if (zc_ast_const_eval(c, arena, b_arg, &cval)) {
                int folded = zc_eval_bitop_const(bname, (uint64_t)cval, nbits);
                int t_res = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_res, folded);
                c->last_expr_is_float = 0;
                *out_temp = t_res;
                return true;
            }
            int t_x = lower_expr(c, arena, b_arg);
            int t_result = 0;
            if (strncmp(bname, "__builtin_ctz", 13) == 0) {
                t_result = zc_emit_ctz_nbits(c, t_x, nbits);
            } else if (strncmp(bname, "__builtin_clz", 13) == 0) {
                t_result = zc_emit_clz_nbits(c, t_x, nbits);
            } else if (strncmp(bname, "__builtin_clrsb", 15) == 0) {
                t_result = zc_emit_clrsb_nbits(c, t_x, nbits);
            } else if (strncmp(bname, "__builtin_popcount", 18) == 0) {
                t_result = zc_emit_popcount_nbits(c, t_x, nbits);
            } else if (strncmp(bname, "__builtin_parity", 16) == 0) {
                int t_pc = zc_emit_popcount_nbits(c, t_x, nbits);
                int t_one = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_one, 1);
                t_result = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op = OP_AND, .temp_dest = t_result,
                                   .temp_src1 = t_pc, .temp_src2 = t_one});
            } else {
                /* __builtin_ffs / ffsl / ffsll */
                int t_in = zc_alloc_temp(c);
                ir_emit_mov_reg(c, t_in, t_x);
                if (nbits == 32) ir_emit_zext(c, t_in, 4);
                int t_ctz = zc_emit_ctz_nbits(c, t_in, nbits);
                int t_one = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_one, 1);
                int t_zero = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_zero, 0);
                int t_plus1 = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = t_plus1,
                                   .temp_src1 = t_ctz, .temp_src2 = t_one});
                int t_nz = zc_alloc_temp(c);
                ir_emit_cmp(c, t_in, t_zero);
                ir_emit(c, (Instr){.op = OP_COND_SET, .temp_dest = t_nz,
                                   .temp_src1 = t_in, .temp_src2 = t_zero,
                                   .cond = CC_NE});
                t_result = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = t_result,
                                   .temp_src1 = t_plus1, .temp_src2 = t_nz});
            }
            c->last_expr_is_float = 0;
            *out_temp = t_result;
            return true;
        }

        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_va_arg_pack") == 0 ||
             strcmp(callee->s.str, "__builtin_va_arg_pack_len") == 0)) {
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, 0);
            c->last_expr_is_float = 0;
            *out_temp = temp;
            return true;
        }

        /* __builtin_constant_p(expr) returns 1 if expr is a compile-time
         * constant, 0 otherwise (execute/bcp-1). */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_constant_p") == 0) {
            ASTRef cp_arg = node->right;
            int res = zc_node_is_const_expr(c, arena, cp_arg) ? 1 : 0;
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, res);
            c->last_expr_is_float = 0;
            *out_temp = temp;
            return true;
        }

        /* __alignof__(E) / _Alignof(E) (C99 6.5.3.4): the alignment of
         * E's type.  A function name operand uses the function's
         * __attribute__((aligned(N))) when present (execute/align-3). */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__alignof__") == 0 ||
             strcmp(callee->s.str, "_Alignof") == 0 ||
             strcmp(callee->s.str, "__builtin_alignof") == 0)) {
            size_t al = 0;
            ZeroCCFunction *aln_fn = NULL;
            if (callee_is_ident && node->right != AST_NULL) {
                ZeroCCASTNode *an = zero_cc_ast_get(arena, node->right);
                if (an && an->tag == NODE_IDENT && an->s.str) {
                    aln_fn = zero_cc_find_function(c, an->s.str);
                }
                if (!aln_fn) {
                    TypeInfo *at = ast_node_get_typeinfo(c, an);
                    if (at) {
                        ZeroCCType aty = typeinfo_to_zero_cc_type(at);
                        if (aty.align > 0) al = aty.align;
                    }
                }
            }
            if (aln_fn) al = aln_fn->align > 0 ? aln_fn->align : 1;
            if (al == 0) al = 8;
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, (int32_t)al);
            c->last_expr_is_float = 0;
            *out_temp = temp;
            return true;
        }

        /* __builtin_choose_expr(cond, a, b) - the condition is a
         * constant expression (it may itself contain
         * __builtin_constant_p).  When it folds at compile time, lower
         * ONLY the selected operand (execute/pr19449: the unselected
         * `y++` must not be evaluated).  A genuinely dynamic condition
         * evaluates both operands and selects at runtime. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_choose_expr") == 0) {
            ASTRef r1 = node->right;
            ZeroCCASTNode *an1 = (r1 != AST_NULL) ? zero_cc_ast_get(arena, r1) : NULL;
            ASTRef r2 = an1 ? an1->next : AST_NULL;
            ZeroCCASTNode *an2 = (r2 != AST_NULL) ? zero_cc_ast_get(arena, r2) : NULL;
            ASTRef r3 = an2 ? an2->next : AST_NULL;
            int64_t cval = 0;
            if (zc_ast_const_eval(c, arena, r1, &cval) &&
                r2 != AST_NULL && r3 != AST_NULL) {
                int sel = lower_expr(c, arena, cval ? r2 : r3);
                *out_temp = sel;
                return true;
            }
            /* Dynamic: evaluate both, select with a conditional
             * move (cv != 0 ? bv : av). */
            int cv = lower_expr(c, arena, r1);
            int av = (r2 != AST_NULL) ? lower_expr(c, arena, r2) : 0;
            int bv = (r3 != AST_NULL) ? lower_expr(c, arena, r3) : 0;
            int sel = zc_alloc_temp(c);
            ir_emit_mov_reg(c, sel, av);
            int zt = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zt, 0);
            ir_emit_cmp(c, cv, zt);
            int nz = zc_alloc_temp(c);
            ir_emit_cond_set(c, (uint32_t)nz, CC_NE);
            uint16_t done_lbl = (uint32_t)c->ir_next_label++;
            ir_emit_je(c, (uint32_t)nz, done_lbl);
            ir_emit_mov_reg(c, sel, bv);
            ir_emit_label(c, done_lbl);
            c->last_expr_is_float = 0;
            *out_temp = sel;
            return true;
        }

        /* __builtin_classify_type(expr) returns the GCC type_class enum code:
         * no_type_class = -1, void = 0, integer = 1, char = 2, enum = 3,
         * boolean = 4, pointer = 5, real = 8, complex = 9, function = 10,
         * record (struct) = 12, union = 13, array = 14. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_classify_type") == 0) {
            ASTRef ct_arg = node->right;
            ZeroCCASTNode *an = zero_cc_ast_get(arena, ct_arg);
            TypeInfo *ti = an ? ast_node_get_typeinfo(c, an) : NULL;
            int class_id = 1; /* default integer */
            if (ti) {
                if (type_is_floating(ti)) class_id = 8;
                else if (type_is_pointer(ti)) class_id = 5;
                else if (ti->kind == TYPE_KIND_ARRAY) class_id = 14;
                else if (ti->kind == TYPE_KIND_STRUCT) class_id = 12;
                else if (ti->kind == TYPE_KIND_UNION) class_id = 13;
                else if (ti->kind == TYPE_KIND_VOID) class_id = 0;
                else if (ti->kind == TYPE_KIND_BOOL) class_id = 4;
                else if (ti->kind == TYPE_KIND_CHAR) class_id = 2;
                else if (ti->kind == TYPE_KIND_ENUM) class_id = 3;
                else if (ti->kind == TYPE_KIND_FUNCTION) class_id = 10;
                else class_id = 1;
            } else if (an) {
                if (an->tag == NODE_FLOAT) class_id = 8;
                else if (an->tag == NODE_STRING) class_id = 5;
            }
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, class_id);
            c->last_expr_is_float = 0;
            *out_temp = temp;
            return true;
        }

        /* __builtin_bswap16(x) - byte-swap the low 16 bits:
         * result = ((x & 0xFF) << 8) | ((x >> 8) & 0xFF).
         * (c-torture execute/pr97386-1) */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_bswap16") == 0) {
            ASTRef b16_arg = node->right;
            int u_a = lower_expr(c, arena, b16_arg);
            int u_ff = zc_alloc_temp(c); ir_emit_mov_imm(c, u_ff, 0xFF);
            int u_8  = zc_alloc_temp(c); ir_emit_mov_imm(c, u_8,  8);
            int u_b0 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)u_b0,
                .temp_src1=(uint32_t)u_a,.temp_src2=(uint32_t)u_ff});
            int u_a8 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHR,.temp_dest=(uint32_t)u_a8,
                .temp_src1=(uint32_t)u_a,.temp_src2=(uint32_t)u_8});
            int u_b1 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)u_b1,
                .temp_src1=(uint32_t)u_a8,.temp_src2=(uint32_t)u_ff});
            int u_b0s = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHL,.temp_dest=(uint32_t)u_b0s,
                .temp_src1=(uint32_t)u_b0,.temp_src2=(uint32_t)u_8});
            int u_result = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_OR,.temp_dest=(uint32_t)u_result,
                .temp_src1=(uint32_t)u_b0s,.temp_src2=(uint32_t)u_b1});
            c->last_expr_is_float = 0;
            *out_temp = u_result;
            return true;
        }

        /* __builtin_bswap32(x) - byte-swap a 32-bit value.
         * result = ((x & 0xFF) << 24) | ((x >> 8) & 0xFF) << 16 |
         *          ((x >> 16) & 0xFF) << 8  | (x >> 24) */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_bswap32") == 0) {
            ASTRef b_arg = node->right;
            int t_a = lower_expr(c, arena, b_arg);
            int t_ff = zc_alloc_temp(c); ir_emit_mov_imm(c, t_ff, 0xFF);
            int t_8  = zc_alloc_temp(c); ir_emit_mov_imm(c, t_8,  8);
            int t_16 = zc_alloc_temp(c); ir_emit_mov_imm(c, t_16, 16);
            int t_24 = zc_alloc_temp(c); ir_emit_mov_imm(c, t_24, 24);
            int t_b0 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)t_b0,
                .temp_src1=(uint32_t)t_a,.temp_src2=(uint32_t)t_ff});
            int t_a8 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHR,.temp_dest=(uint32_t)t_a8,
                .temp_src1=(uint32_t)t_a,.temp_src2=(uint32_t)t_8});
            int t_b1 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)t_b1,
                .temp_src1=(uint32_t)t_a8,.temp_src2=(uint32_t)t_ff});
            int t_a16 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHR,.temp_dest=(uint32_t)t_a16,
                .temp_src1=(uint32_t)t_a,.temp_src2=(uint32_t)t_16});
            int t_b2 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)t_b2,
                .temp_src1=(uint32_t)t_a16,.temp_src2=(uint32_t)t_ff});
            int t_a24 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHR,.temp_dest=(uint32_t)t_a24,
                .temp_src1=(uint32_t)t_a,.temp_src2=(uint32_t)t_24});
            int t_b3 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_AND,.temp_dest=(uint32_t)t_b3,
                .temp_src1=(uint32_t)t_a24,.temp_src2=(uint32_t)t_ff});
            int t_b0s = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHL,.temp_dest=(uint32_t)t_b0s,
                .temp_src1=(uint32_t)t_b0,.temp_src2=(uint32_t)t_24});
            int t_b1s = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHL,.temp_dest=(uint32_t)t_b1s,
                .temp_src1=(uint32_t)t_b1,.temp_src2=(uint32_t)t_16});
            int t_b2s = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_SHL,.temp_dest=(uint32_t)t_b2s,
                .temp_src1=(uint32_t)t_b2,.temp_src2=(uint32_t)t_8});
            int t_r1 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_OR,.temp_dest=(uint32_t)t_r1,
                .temp_src1=(uint32_t)t_b0s,.temp_src2=(uint32_t)t_b1s});
            int t_r2 = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_OR,.temp_dest=(uint32_t)t_r2,
                .temp_src1=(uint32_t)t_r1,.temp_src2=(uint32_t)t_b2s});
            int t_result = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op=OP_OR,.temp_dest=(uint32_t)t_result,
                .temp_src1=(uint32_t)t_r2,.temp_src2=(uint32_t)t_b3});
            c->last_expr_is_float = 0;
            *out_temp = t_result;
            return true;
        }
    return false;
}

/* Builtin lowering group 5: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp5(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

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
                    if (zc_f128_active(c) &&
                        ((rti && rti->is_float128) || strcmp(sfx, "f128") == 0)) {
                        uint64_t hi = !is_nan ? 0x7FFF000000000000ULL
                                    : is_signaling ? 0x7FFF400000000000ULL
                                                   : 0x7FFF800000000000ULL;
                        int qa = zc_emit_f128_const(c, 0, hi);
                        c->last_expr_is_float = 0;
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
            size_t fpad = (8 - (c->rodata_section.length % 8)) % 8;
            if (fpad) {
                uint8_t z8[8] = {0};
                zero_cc_buf_put_bytes(&c->rodata_section, z8, fpad);
            }
            size_t fro_off = c->rodata_section.length;
            zero_cc_buf_put_bytes(&c->rodata_section, &fpc, sizeof(double));
            int ft = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)ft, (int64_t)fro_off);
            c->last_expr_is_float = 1;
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
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISSIGNALING);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += 8;
            int32_t slot = c->current_stack_frame;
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
            c->last_expr_is_float = 0;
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
            c->last_expr_is_float = 0;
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
            if (rti && rti->is_float128 && zc_f128_active(c)) {
                int qa = zc_emit_f128_const(c, 0, 0x7FFF000000000000ULL);
                c->last_expr_is_float = 0;
                *out_temp = qa;
                return true;
            }
            /* Infinity bit pattern: sign=0, exp=all-ones, mantissa=0 */
            union { double d; int64_t i; } u;
            u.i = 0x7FF0000000000000LL;
            double inf = u.d;
            size_t pad = (8 - (c->rodata_section.length % 8)) % 8;
            if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->rodata_section, z8, pad); }
            size_t rodata_offset = c->rodata_section.length;
            zero_cc_buf_put_bytes(&c->rodata_section, &inf, sizeof(double));
            int temp = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)temp, (int64_t)rodata_offset);
            c->last_expr_is_float = 1;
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
            int arg_temp = lower_expr(c, arena, node->right);
            if (is_32bit) {
                ir_emit_sext(c, arg_temp, 4);
            }
            int zero_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_temp, 0);
            int cond_temp = zc_alloc_temp(c);
            ir_emit_cmp(c, arg_temp, zero_temp);
            ir_emit_cond_set(c, cond_temp, CC_LT);
            uint16_t pos_label = c->ir_next_label++;
            uint16_t end_label = c->ir_next_label++;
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
            c->last_expr_is_float = 0;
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
            if (zc_arg_is_f128(c, arena, node->right)) {
                /* Quad: clear the sign bit (bit 63 of the hi half) in
                 * a copy of the object. */
                int addr = lower_expr(c, arena, node->right);
                int obj = zc_emit_f128_copy(c, addr);
                int hi = zc_f128_half(c, obj, 1);
                int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, (int64_t)0x7FFFFFFFFFFFFFFFULL);
                int nh = zc_alloc_temp(c); ir_emit_and(c, (uint32_t)nh, (uint32_t)hi, (uint32_t)m);
                int o8 = zc_alloc_temp(c); ir_emit_mov_imm(c, o8, 8);
                int a8 = zc_alloc_temp(c); ir_emit_add(c, (uint32_t)a8, (uint32_t)obj, (uint32_t)o8);
                ir_emit_store_64(c, (uint32_t)nh, (uint32_t)a8);
                c->last_expr_is_float = 0;
                *out_temp = obj;
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += 8;
            int32_t slot = c->current_stack_frame;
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
            c->last_expr_is_float = 1;
            *out_temp = res_temp;
            return true;
        }
    return false;
}

/* Builtin lowering group 6: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp6(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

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
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISINF);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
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
            c->last_expr_is_float = 0;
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
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_SIGNBIT);
                return true;
            }
            int arg_temp = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)arg_temp);
                arg_temp = conv;
            }
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += 8;
            int32_t slot = c->current_stack_frame;
            ir_emit_fstore(c, (uint32_t)arg_temp, TEMP_NONE, -slot);
            int int_temp = zc_alloc_temp(c);
            ir_emit_load(c, int_temp, BE(c)->fp_reg, -slot);
            int shift_imm = zc_alloc_temp(c);
            ir_emit_mov_imm(c, shift_imm, 63);
            int res_temp = zc_alloc_temp(c);
            ir_emit_shr(c, res_temp, int_temp, shift_imm);
            c->last_expr_is_float = 0;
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
                    c->last_expr_is_float = 0;
                    *out_temp = res_temp;
                    return true;
                }
                int t_x = lower_expr(c, arena, ia1);
                if (!c->last_expr_is_float) {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                    t_x = conv;
                }
                int t_y = lower_expr(c, arena, ia2);
                if (!c->last_expr_is_float) {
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
                c->last_expr_is_float = 0;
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
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISNAN);
                return true;
            }
            int t_x = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int res_temp = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x, t_x);
            ir_emit_cond_set(c, res_temp, 12); /* CC_FP_UNORD (setp) */
            c->last_expr_is_float = 0;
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
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISFINITE);
                return true;
            }
            int t_x = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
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
            c->last_expr_is_float = 0;
            *out_temp = res_temp;
            return true;
        }

        /* __builtin_isnormal(x) - neither zero, subnormal, inf, nor
         * NaN: x != 0 && x == x && x/2^30 != x (subnormals flush to 0
         * at /2^30; inf scales to itself). */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_isnormal", 18) == 0) {
            if (zc_arg_is_f128(c, arena, node->right)) {
                int addr = lower_expr(c, arena, node->right);
                c->last_expr_is_float = 0;
                *out_temp = zc_f128_classify(c, addr, ZC_F128_CLASS_ISNORMAL);
                return true;
            }
            int t_x = lower_expr(c, arena, node->right);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int zero_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_i, 0);
            int zero_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
            int p230_i = zc_alloc_temp(c);
            ir_emit_mov_imm(c, p230_i, 1073741824); /* 2^30 */
            int p230_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)p230_f, (uint32_t)p230_i);
            int t_xd = zc_alloc_temp(c);
            ir_emit_fdiv(c, (uint32_t)t_xd, (uint32_t)t_x, (uint32_t)p230_f);
            int t_nz = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x, zero_f);
            ir_emit_cond_set(c, t_nz, CC_NE);
            int t_ne = zc_alloc_temp(c);
            ir_emit_cmp(c, t_xd, t_x);
            ir_emit_cond_set(c, t_ne, CC_NE);
            int t_eq = zc_alloc_temp(c);
            ir_emit_cmp(c, t_x, t_x);
            ir_emit_cond_set(c, t_eq, CC_EQ);
            int t_a = zc_alloc_temp(c);
            ir_emit_and(c, t_a, t_nz, t_ne);
            int res_temp = zc_alloc_temp(c);
            ir_emit_and(c, res_temp, t_a, t_eq);
            c->last_expr_is_float = 0;
            *out_temp = res_temp;
            return true;
        }
    return false;
}

/* Builtin lowering group 7: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp7(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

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
                int xh = zc_f128_half(c, obj, 1);
                int yh = zc_f128_half(c, ya, 1);
                int m_mag = zc_alloc_temp(c); ir_emit_mov_imm(c, m_mag, (int64_t)0x7FFFFFFFFFFFFFFFULL);
                int mag = zc_alloc_temp(c); ir_emit_and(c, (uint32_t)mag, (uint32_t)xh, (uint32_t)m_mag);
                int m_sgn = zc_alloc_temp(c); ir_emit_mov_imm(c, m_sgn, (int64_t)0x8000000000000000ULL);
                int sgn = zc_alloc_temp(c); ir_emit_and(c, (uint32_t)sgn, (uint32_t)yh, (uint32_t)m_sgn);
                int nh = zc_alloc_temp(c); ir_emit_or(c, (uint32_t)nh, (uint32_t)mag, (uint32_t)sgn);
                int o8 = zc_alloc_temp(c); ir_emit_mov_imm(c, o8, 8);
                int a8 = zc_alloc_temp(c); ir_emit_add(c, (uint32_t)a8, (uint32_t)obj, (uint32_t)o8);
                ir_emit_store_64(c, (uint32_t)nh, (uint32_t)a8);
                c->last_expr_is_float = 0;
                *out_temp = obj;
                return true;
            }
            int t_x = lower_expr(c, arena, ca1);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_x);
                t_x = conv;
            }
            int t_y = lower_expr(c, arena, ca2);
            if (!c->last_expr_is_float) {
                int conv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)conv, (uint32_t)t_y);
                t_y = conv;
            }
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += 8;
            int32_t slot = c->current_stack_frame;
            ir_emit_fstore(c, (uint32_t)t_y, TEMP_NONE, -slot);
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
            c->last_expr_is_float = 1;
            *out_temp = res_temp;
            return true;
        }
    return false;
}
