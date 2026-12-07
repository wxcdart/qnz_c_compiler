/* AST Lowering - frame builtins (Sprint 378, from lowering/builtins/g1.c) */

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

/* Builtin lowering (object size, strncmp, semihosting, return and frame address, apply_args): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_frame(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        /* __builtin_object_size(ptr, mode) - folded to a compile-time
         * constant (see the walker above). Without this the builtin stayed
         * an external call: the JIT failed symbol resolution ("undefined
         * reference to __builtin_object_size") and the AOT link left dead
         * `call 0 <link_error>` stubs (c-torture execute/builtins *chk.c).
         * Non-constant arguments are still lowered for side effects. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_object_size") == 0) {
            int64_t sz = -1;
            ASTRef ptr_ref = node->right;
            ZeroCCASTNode *p0 = (ptr_ref != AST_NULL) ? zero_cc_ast_get(arena, ptr_ref) : NULL;
            bool folded = false;
            if (p0) {
                ZcObjInfo o;
                if (zc_objsize_walk(c, arena, p0, &o)) {
                    sz = zc_objsize_value(&o);
                    folded = true;
                }
            }
            if (!folded) {
                /* side effects in an unknown-shape pointer argument */
                if (ptr_ref != AST_NULL) (void)lower_expr(c, arena, ptr_ref);
            }
            ASTRef mode_ref = p0 ? p0->next : AST_NULL;
            int64_t mode_dummy;
            if (mode_ref != AST_NULL &&
                !zc_ast_const_eval(c, arena, mode_ref, &mode_dummy)) {
                (void)lower_expr(c, arena, mode_ref); /* side effects */
            }
            int res = zc_alloc_temp(c);
            ir_emit_mov_imm(c, res, (uint64_t)sz);
            c->last_expr_is_float = 0;
            *out_temp = res;
            return true;
        }

        /* strncmp() / __builtin_strncmp() with n == 0: GCC folds the result
         * to 0 at every -O level without emitting a call (calibrated against
         * gcc-14 at -O0: `movl $0,%eax`, no strncmp call). The c-torture
         * user strncmp (lib/strncmp.c) returns the *uninitialized* c1 - c2
         * when n == 0, so a real call is UB-dependent - execute/builtins/
         * strncmp.c aborted on its first `strncmp (++s2, ++s3, 0)`. The
         * string arguments are still lowered for their side effects
         * (`++s2`); the result is the int constant 0. -fno-builtin-strncmp
         * (or -fno-builtin) keeps the real call, like the abs family. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "strncmp") == 0 ||
             strcmp(callee->s.str, "__builtin_strncmp") == 0) &&
            !zero_cc_no_builtin(c, "strncmp")) {
            ZeroCCASTNode *sa0 = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
            ZeroCCASTNode *sa1 = (sa0 && sa0->next != AST_NULL) ? zero_cc_ast_get(arena, sa0->next) : NULL;
            if (sa0 && sa1 && sa1->next != AST_NULL) {
                int64_t snval = 0;
                if (zc_ast_const_eval(c, arena, sa1->next, &snval) && snval == 0) {
                    (void)lower_expr(c, arena, node->right); /* side effects */
                    (void)lower_expr(c, arena, sa0->next);
                    int res = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, res, 0);
                    c->last_expr_is_float = 0;
                    *out_temp = res;
                    return true;
                }
            }
        }

        /* __builtin_zerocc_semihosting(op, arg) / __builtin_arm_semihosting(op, arg) */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_zerocc_semihosting") == 0 ||
             strcmp(callee->s.str, "__builtin_arm_semihosting") == 0)) {
            ASTRef arg_ref = node->right;
            int t_op = 0, t_arg = 0;
            if (arg_ref != AST_NULL) {
                t_op = lower_expr(c, arena, arg_ref);
                ZeroCCASTNode *arg_node = zero_cc_ast_get(arena, arg_ref);
                if (arg_node && arg_node->next != AST_NULL) {
                    t_arg = lower_expr(c, arena, arg_node->next);
                }
            }
            int res = zc_alloc_temp(c);
            ir_emit_semihosting(c, res, t_op, t_arg);
            *out_temp = res;
            return true;
        }

        /* __builtin_return_address(level) / __builtin_frame_address(level) */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_return_address") == 0 ||
             strcmp(callee->s.str, "__builtin_frame_address") == 0)) {
            bool is_ret_addr = (strcmp(callee->s.str, "__builtin_return_address") == 0);
            c->lowering.has_frame_address = true;

            int cur_fp = zc_alloc_temp(c);
            ir_emit_lea(c, cur_fp, BE(c)->fp_reg, 0);

            int fp = cur_fp;
            int64_t const_lvl = 0;
            if (node->right != AST_NULL && zc_ast_const_eval(c, arena, node->right, &const_lvl)) {
                if (const_lvl < 0) const_lvl = 0;
                if (const_lvl > 100) const_lvl = 100;
                for (int64_t i = 0; i < const_lvl; i++) {
                    int next_fp = zc_alloc_temp(c);
                    ir_emit_deref(c, next_fp, fp);
                    fp = next_fp;
                }
            } else if (node->right != AST_NULL) {
                int lvl_temp = lower_expr(c, arena, node->right);
                int cnt_temp = zc_alloc_temp(c);
                ir_emit_mov_reg(c, cnt_temp, lvl_temp);
                uint16_t loop_lbl = (uint32_t)c->ir_next_label++;
                uint16_t end_lbl = (uint32_t)c->ir_next_label++;

                ir_emit_label(c, loop_lbl);
                int zero_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero_t, 0);
                ir_emit_cmp(c, cnt_temp, zero_t);
                int is_le = zc_alloc_temp(c);
                ir_emit_cond_set(c, is_le, CC_LE);
                ir_emit_jne(c, (uint32_t)is_le, end_lbl);

                int next_fp = zc_alloc_temp(c);
                ir_emit_deref(c, next_fp, fp);
                fp = next_fp;

                int one = zc_alloc_temp(c);
                ir_emit_mov_imm(c, one, 1);
                ir_emit_sub(c, cnt_temp, cnt_temp, one);
                ir_emit_jmp(c, loop_lbl);

                ir_emit_label(c, end_lbl);
            }

            int res = fp;
            if (is_ret_addr) {
                int ra_off = zc_target_slot_size(c);
                int off_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_temp, ra_off);
                int ra_ptr = zc_alloc_temp(c);
                ir_emit_add(c, ra_ptr, fp, off_temp);
                res = zc_alloc_temp(c);
                ir_emit_deref(c, res, ra_ptr);
            }

            c->last_expr_is_float = 0;
            *out_temp = res;
            return true;
        }

        /* __builtin_apply_args() / __builtin_apply(fn, args, nbytes) - GNU
         * function application with an explicit argument block
         * (c-torture execute/pr47237).
         *
         * `__builtin_apply_args()` returns a pointer to a fresh frame block
         * with the CURRENT function's arguments copied in, one 8-byte slot
         * per parameter (the ABI register width; only the parameter's type
         * width is written, so narrow args are not padded with garbage).
         *
         * `__builtin_apply(fn, p, n)` calls the function pointer `fn`,
         * taking its arguments from successive 8-byte slots of `p` using
         * the pointee's declared parameter types (the `n` byte hint is the
         * caller's block size and is ignored - the signature is the truth).
         * Struct/union/complex/array parameters cannot be represented in
         * the 8-byte slot model and are a clean REJECT (no sret handling
         * either). */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_apply_args") == 0) {
            ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
            int nparams = (cur_fn && cur_fn->param_types && cur_fn->param_count > 0)
                           ? (int)cur_fn->param_count : 0;
            if (nparams > 16) nparams = 16;
            int block_sz = (nparams * 8) < 16 ? 16 : (nparams * 8);
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += block_sz;
            int32_t block_off = c->current_stack_frame;
            int base = zc_alloc_temp(c);
            ir_emit_lea(c, base, BE(c)->fp_reg, -block_off);
            for (int p = 0; p < nparams && p < (int)c->local_count; p++) {
                ZeroCCSym *psym = &c->locals[p];
                if (!psym->is_param) continue;
                const ZeroCCType *pt = (cur_fn && cur_fn->param_types) ? &cur_fn->param_types[p] : NULL;
                int w = (pt && pt->size >= 5) ? 8 : 4; /* int/float -> 4, long/ptr/double -> 8 */
                int slot_addr = zc_alloc_temp(c);
                ir_emit_lea(c, slot_addr, BE(c)->fp_reg, -(block_off - 8 * p));
                int val = zc_alloc_temp(c);
                zc_sym_load(c, psym, 0, val);
                if (w == 8) ir_emit_store_64(c, (uint32_t)val, (uint32_t)slot_addr);
                else ir_emit_store_32(c, (uint32_t)val, (uint32_t)slot_addr);
            }
            c->last_expr_is_float = 0;
            *out_temp = base;
            return true;
        }
    return false;
}
