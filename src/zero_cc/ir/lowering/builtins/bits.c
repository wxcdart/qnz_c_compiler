/* AST Lowering - bits builtins (Sprint 378, from lowering/builtins/g2.c) */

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

/* The word helpers count within a single GPR. Select the first nonzero
 * half, then account for the skipped word and the all-zero case. */
static int zc_pair_count_zeros(ZeroCCCompiler *c, int first, int second, bool trailing) {
    int skip = zc_ovf_cmp_set_imm(c, first, 0, CC_EQ);
    int one_word = zc_alloc_temp(c), mask = zc_alloc_temp(c), zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    ir_emit_sub(c, mask, zero, skip);
    ir_emit_and(c, one_word, second, mask);
    ir_emit_or(c, one_word, one_word, first);
    int count = trailing ? zc_emit_ctz_nbits(c, one_word, 32) : zc_emit_clz_nbits(c, one_word, 32);
    int five = zc_alloc_temp(c), offset = zc_alloc_temp(c);
    ir_emit_mov_imm(c, five, 5);
    ir_emit_shl(c, offset, skip, five);
    ir_emit_add(c, count, count, offset);
    /* Word helpers return 31 for zero; define the pair's count as 64. */
    int all_zero = zc_ovf_cmp_set_imm(c, one_word, 0, CC_EQ);
    ir_emit_add(c, count, count, all_zero);
    return count;
}

static int zc_emit_bitop_pair(ZeroCCCompiler *c, const char *name, int pair) {
    int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
    ir_emit_trunc64_32(c, lo, pair);
    ir_emit_hi64(c, hi, pair);
    if (strncmp(name, "__builtin_ctz", 13) == 0) return zc_pair_count_zeros(c, lo, hi, true);
    if (strncmp(name, "__builtin_clz", 13) == 0) return zc_pair_count_zeros(c, hi, lo, false);
    int one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, one, 1);
    if (strncmp(name, "__builtin_clrsb", 15) == 0) {
        int shift = zc_alloc_temp(c), mask = zc_alloc_temp(c);
        int sign = zc_alloc_temp(c), zero = zc_alloc_temp(c);
        ir_emit_mov_imm(c, shift, 31);
        ir_emit_mov_imm(c, zero, 0);
        ir_emit_shr(c, sign, hi, shift);
        ir_emit_sub(c, mask, zero, sign);
        ir_emit_xor(c, hi, hi, mask);
        ir_emit_xor(c, lo, lo, mask);
        int count = zc_pair_count_zeros(c, hi, lo, false);
        ir_emit_sub(c, count, count, one);
        return count;
    }
    if (strncmp(name, "__builtin_ffs", 13) == 0) {
        int bits = zc_alloc_temp(c);
        ir_emit_or(c, bits, lo, hi);
        int nonzero = zc_ovf_cmp_set_imm(c, bits, 0, CC_NE);
        int count = zc_pair_count_zeros(c, lo, hi, true);
        ir_emit_add(c, count, count, one);
        ir_emit_mul(c, count, count, nonzero);
        return count;
    }
    int lo_count = zc_emit_popcount_nbits(c, lo, 32);
    int hi_count = zc_emit_popcount_nbits(c, hi, 32);
    int count = zc_alloc_temp(c);
    ir_emit_add(c, count, lo_count, hi_count);
    if (strncmp(name, "__builtin_parity", 16) == 0) ir_emit_and(c, count, count, one);
    return count;
}

/* Builtin lowering (bit counting and swapping, va_arg_pack, constant_p, alignof, choose_expr, classify_type): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_bits(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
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
                c->expr.is_float = 0;
                *out_temp = t_res;
                return true;
            }
            if (nbits == 64 && zc_target_is_32bit(c)) {
                int pair = zc_operand_to64(c, arena, b_arg);
                *out_temp = zc_emit_bitop_pair(c, bname, pair);
                c->expr.is_64 = 0;
                c->expr.is_float = 0;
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
            c->expr.is_float = 0;
            *out_temp = t_result;
            return true;
        }

        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_va_arg_pack") == 0 ||
             strcmp(callee->s.str, "__builtin_va_arg_pack_len") == 0)) {
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, 0);
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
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
            uint16_t done_lbl = (uint32_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)nz, done_lbl);
            ir_emit_mov_reg(c, sel, bv);
            ir_emit_label(c, done_lbl);
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
            *out_temp = t_result;
            return true;
        }
    return false;
}
