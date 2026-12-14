/* AST Lowering - syscall builtins (Sprint 378, from lowering/builtins/g3.c) */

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


/* Sprint 539: float/double atomic builtins. The value operand of
 * __atomic_exchange_n/__atomic_store_n and the desired operand of
 * the CAS builtins arrive in an FP register, and load/exchange
 * results must return in one; the atomic ops themselves work on
 * the integer bit pattern. Bitcast through a fixed frame slot
 * (same shape as atomic compound assignment in assign.c). */
static int zc_atomic_fp_scratch(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int scratch = zc_alloc_temp(c);
    ir_emit_lea(c, scratch, BE(c)->fp_reg, -c->loc.stack_frame);
    return scratch;
}
static int zc_atomic_fp_to_bits(ZeroCCCompiler *c, int fp_temp, int width) {
    int scratch = zc_atomic_fp_scratch(c);
    if (width == 4) ir_emit_vstoress(c, (uint32_t)scratch, (uint32_t)fp_temp);
    else ir_emit_vstoresd(c, (uint32_t)scratch, (uint32_t)fp_temp);
    int bits = zc_alloc_temp(c);
    if (width == 4) ir_emit_load_32(c, (uint32_t)bits, (uint32_t)scratch);
    else ir_emit_deref(c, bits, scratch);
    return bits;
}
static int zc_atomic_bits_to_fp(ZeroCCCompiler *c, int bits, int width) {
    int scratch = zc_atomic_fp_scratch(c);
    if (width == 4) ir_emit_store_32(c, (uint32_t)bits, (uint32_t)scratch);
    else ir_emit_store_64(c, (uint32_t)bits, (uint32_t)scratch);
    int fp = zc_alloc_temp(c);
    if (width == 4) ir_emit_vloadss(c, (uint32_t)fp, (uint32_t)scratch);
    else ir_emit_vloadsd(c, (uint32_t)fp, (uint32_t)scratch);
    /* The builtin call node's semantic type is not the FP pointee
     * type, so stamp the result temp's tag explicitly. */
    zc_temp_tag_set(c, (uint32_t)fp,
                    ZC_TAG_FLOAT(width == 4 ? ZC_TAGW_4 : ZC_TAGW_8));
    return fp;
}

/* Builtin lowering (syscall and clone): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_syscall(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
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
                c->expr.is_float = 0;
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
                c->expr.is_float = 0;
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
                /* Sprint 539: float/double pointee (width 4/8). */
                TypeInfo *zc_pti = ast_node_get_typeinfo(c, a0_node);
                TypeInfo *zc_base = (zc_pti && zc_pti->kind == TYPE_KIND_POINTER)
                                    ? zc_pti->details.pointer.base : NULL;
                bool zc_fp = zc_base && type_is_floating(zc_base) &&
                             !zc_base->is_float128 &&
                             ((width == 4 && type_size(zc_base) == 4) ||
                              (width == 8 && type_size(zc_base) == 8));
                bool zc_fp_result = false;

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
                        if (zc_fp) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        } else {
                            TypeInfo *pti = ast_node_get_typeinfo(c, a0_node);
                            if (pti && pti->kind == TYPE_KIND_POINTER && pti->details.pointer.base) {
                                lower_extend_narrow(c, res_temp, pti->details.pointer.base);
                            }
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
                        if (zc_fp) val_temp = zc_atomic_fp_to_bits(c, val_temp, width);
                        else zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, res_temp, ptr_temp, val_temp, width);
                        if (zc_fp && kind == ZC_AT_EXCHANGE) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        }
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
                        int des_temp = lower_expr(c, arena, a2);
                        if (zc_fp) {
                            exp_temp = zc_atomic_fp_to_bits(c, exp_temp, width);
                            des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        } else {
                            zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                            zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        }
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg(c, res_temp, ptr_temp, exp_temp, des_temp, width);
                        if (zc_fp) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        }
                        break;
                    }
                    case ZC_AT_CAS_BOOL_SYNC: {
                        /* __sync_bool_compare_and_swap(ptr, expected, desired) */
                        int exp_temp = lower_expr(c, arena, a1);
                        int des_temp = lower_expr(c, arena, a2);
                        if (zc_fp) {
                            exp_temp = zc_atomic_fp_to_bits(c, exp_temp, width);
                            des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        } else {
                            zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                            zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        }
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
                        if (zc_fp) des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        else zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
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
                c->expr.is_float = zc_fp_result ? 1 : 0;
                *out_temp = res_temp;
                return true;
            }
        }
    return false;
}
