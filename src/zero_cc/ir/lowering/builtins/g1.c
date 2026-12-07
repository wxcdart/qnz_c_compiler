/* AST Lowering - builtin lowering groups, part 1 (split from lowering/builtins/builtins.c) */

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


/* Builtin lowering group 1: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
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

/* Builtin lowering group 2: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_apply") == 0) {
            ASTRef arg0 = node->right;
            ZeroCCASTNode *a0n = zero_cc_ast_get(arena, arg0);
            ASTRef arg1 = (a0n && a0n->next != AST_NULL) ? a0n->next : AST_NULL;
            int fn_temp = lower_expr(c, arena, arg0);
            c->last_expr_is_float = 0;
            int p_temp = (arg1 != AST_NULL) ? lower_expr(c, arena, arg1) : -1;
            c->last_expr_is_float = 0;
            /* Third arg (nbytes) - lowered for side effects, value unused. */
            ZeroCCASTNode *a1n = (arg1 != AST_NULL) ? zero_cc_ast_get(arena, arg1) : NULL;
            ASTRef arg2 = (a1n && a1n->next != AST_NULL) ? a1n->next : AST_NULL;
            if (arg2 != AST_NULL) { lower_expr(c, arena, arg2); c->last_expr_is_float = 0; }
            if (p_temp < 0) {
                diag_report_error_at_token(c, "__builtin_apply requires (fn, args, nbytes)");
                *out_temp = VREG_0;
                return true;
            }
            /* The pointee's declared signature drives the argument layout.
             * For an identifier callee the ZeroCCFunction table is the
             * authoritative parameter list (the semantic TypeInfo often
             * carries no prototype), mirroring the direct-call path. */
            int npp = 0;
            ZeroCCType apply_pparams[IR_CALL_MAX_ARGS];
            ZeroCCType apply_ret = zero_cc_type_int();
            ZeroCCFunction *apply_callee_fn = NULL;
            if (a0n && a0n->tag == NODE_IDENT && a0n->s.str) {
                apply_callee_fn = zero_cc_find_function(c, a0n->s.str);
            }
            if (apply_callee_fn) {
                /* Single source of truth (Sprint 121): the function table is
                 * authoritative for a known function. NULL callee_node disables
                 * the TypeInfo fallback - a `()` callee marshals with 0 params.
                 * (The semantic TypeInfo often carries no prototype - reading it
                 * would silently yield param_cnt == 0 and stale-register garbage.) */
                npp = zero_cc_effective_call_params(c, apply_callee_fn, NULL,
                                                    apply_pparams, IR_CALL_MAX_ARGS - 2);
                apply_ret = apply_callee_fn->return_type;
            } else {
                npp = zero_cc_effective_call_params(c, NULL, a0n,
                                                    apply_pparams, IR_CALL_MAX_ARGS - 2);
                /* Return type from the pointee when recoverable. */
                const TypeInfo *pointee = zc_call_pointee_typeinfo(c, a0n);
                if (pointee && pointee->details.function.ret)
                    apply_ret = typeinfo_to_zero_cc_type(pointee->details.function.ret);
                /* else: no recoverable pointee signature (e.g. the function
                 * pointer was cast through void *).  Fall back to a
                 * K&R-style indirect call with no argument metadata -
                 * the same shape the compiler already emits for calls
                 * through unprototyped pointers. */
            }
            /* Reject the shapes the 8-byte slot model cannot represent. */
            for (int j = 0; j < npp; j++) {
                const ZeroCCType *pt = &apply_pparams[j];
                if (pt->tag == TYPE_STRUCT || pt->tag == TYPE_UNION ||
                    pt->tag == TYPE_ARRAY || pt->is_complex) {
                    diag_report_error_at_token(c, "__builtin_apply with struct/complex parameters unsupported");
                    *out_temp = VREG_0;
                    return true;
                }
            }
            if ((apply_ret.tag == TYPE_STRUCT || apply_ret.tag == TYPE_UNION) && apply_ret.size > 16) {
                diag_report_error_at_token(c, "__builtin_apply of an sret-returning function unsupported");
                *out_temp = VREG_0;
                return true;
            }
            int gp_regs_avail = BE(c)->conv ? BE(c)->conv->int_arg_reg_count : 8;
            int fp_regs_avail = BE(c)->conv ? BE(c)->conv->fp_arg_reg_count : 8;
            int gp_stream = 0, fp_stream = 0, stack_arg_count = 0;
            int int_arg_idx = 0, fp_arg_idx = 0;
            int32_t fp_spill_offsets[IR_CALL_MAX_ARGS];
            int all_arg_temps[IR_CALL_MAX_ARGS];
            int all_arg_is_fp[IR_CALL_MAX_ARGS];   /* int[] - is_fp class per arg */
            int all_arg_stack_pos[IR_CALL_MAX_ARGS];
            int all_arg_count = 0;
            for (int j = 0; j < npp; j++) {
                ZeroCCType pt = apply_pparams[j];
                int slot_addr = zc_alloc_temp(c);
                if (j == 0) slot_addr = p_temp;
                else {
                    int off_t = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off_t, 8 * j);
                    int add_t = zc_alloc_temp(c);
                    ir_emit_add(c, add_t, p_temp, off_t);
                    slot_addr = add_t;
                }
                bool param_is_fp = (pt.tag == TYPE_FLOAT || pt.tag == TYPE_DOUBLE);
                int val = zc_alloc_temp(c);
                if (param_is_fp) {
                    /* FP argument: load the bit pattern, spill it to a frame
                     * slot the MC emitter reads into the FP arg register
                     * (same mechanism as the direct-call path). */
                    if (pt.tag == TYPE_FLOAT) ir_emit_load_32(c, (uint32_t)val, (uint32_t)slot_addr);
                    else ir_emit_deref(c, val, slot_addr);
                    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
                    c->current_stack_frame += 8;
                    fp_spill_offsets[fp_arg_idx] = c->current_stack_frame;
                    ir_emit_store(c, val, BE(c)->fp_reg, -fp_spill_offsets[fp_arg_idx]);
                    uint8_t sp = (fp_stream < fp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                    all_arg_temps[all_arg_count] = val;
                    all_arg_is_fp[all_arg_count] = 1;
                    all_arg_stack_pos[all_arg_count] = sp;
                    all_arg_count++;
                    fp_stream++;
                    fp_arg_idx++;
                } else {
                    size_t w = pt.size;
                    if (w <= 4) ir_emit_load_32(c, (uint32_t)val, (uint32_t)slot_addr);
                    else ir_emit_deref(c, val, slot_addr);
                    uint8_t sp = (gp_stream < gp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                    all_arg_temps[all_arg_count] = val;
                    all_arg_is_fp[all_arg_count] = 0;
                    all_arg_stack_pos[all_arg_count] = sp;
                    all_arg_count++;
                    gp_stream++;
                    int_arg_idx++;
                }
            }
            /* Spill the callee pointer (indirect-call convention). */
            c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
            c->current_stack_frame += 8;
            int32_t callee_spill_off = c->current_stack_frame;
            ir_emit_store(c, fn_temp, BE(c)->fp_reg, -callee_spill_off);
            int callee_reload = zc_alloc_temp(c);
            ir_emit_load(c, callee_reload, BE(c)->fp_reg, -callee_spill_off);
            all_arg_temps[all_arg_count] = callee_reload;
            all_arg_is_fp[all_arg_count] = 2;
            all_arg_stack_pos[all_arg_count] = 255;
            all_arg_count++;
            ir_emit_call(c, NULL);
            if (ir_get_count(c) > 0) {
                Instr *last_instr = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
                last_instr->temp_dest = (uint32_t)all_arg_count;
                if (all_arg_count > 0) last_instr->temp_src1 = (uint32_t)all_arg_temps[0];
                if (all_arg_count > 1) last_instr->temp_src2 = (uint32_t)all_arg_temps[1];
                last_instr->imm = (int32_t)(all_arg_count > 0 ? all_arg_stack_pos[0] : 0)
                                 | (int32_t)(all_arg_count > 1 ? all_arg_stack_pos[1] << 8 : 0);
                last_instr->cond = (uint8_t)(all_arg_count > 0 ? all_arg_is_fp[0] : 0);
                last_instr->width = (uint8_t)(all_arg_count > 1 ? all_arg_is_fp[1] : 0);
                last_instr->label_idx = (uint16_t)(fp_arg_idx < fp_regs_avail ? fp_arg_idx : fp_regs_avail);
                for (int a = 2; a < all_arg_count; a++) {
                    ir_emit_call_arg(c, (uint32_t)all_arg_temps[a], all_arg_is_fp[a], all_arg_stack_pos[a]);
                }
            }
            if (c->lowering.ir_ctx.call_count < ZC_MAX_TRACKED_CALLS) {
                int cidx = c->lowering.ir_ctx.call_count++;
                c->lowering.ir_ctx.call_fp_spill_counts[cidx] = fp_arg_idx;
                for (int f = 0; f < fp_arg_idx && f < 16; f++) {
                    c->lowering.ir_ctx.call_fp_spills[cidx][f] = fp_spill_offsets[f];
                }
            }
            /* Result: mirror the direct-call path's materialization. */
            ZeroCCType call_ret = apply_ret;
            if (call_ret.tag == TYPE_FLOAT || call_ret.tag == TYPE_DOUBLE) {
                c->last_expr_is_float = 1;
                int fp_res = zc_alloc_temp(c);
                ir_emit_fmov(c, (uint32_t)fp_res, (uint32_t)VREG_F0);
                *out_temp = fp_res;
                return true;
            }
            c->last_expr_is_float = 0;
            *out_temp = VREG_0;
            return true;
        }

        /* __builtin_setjmp(buf) / __builtin_longjmp(buf, val) - non-local
         * jumps lowered inline via OP_SETJMP / OP_LONGJMP across all target
         * ISAs (x86-64, AArch64, RISC-V64, RISC-V32) in both JIT and AOT.
         * Buffer layout (3 pointer-sized words, fitting GCC's 5-word buf):
         *   buf[0] = caller FP (%rbp / x29 / s0)
         *   buf[1] = resume PC (.Lsetjmp_resume)
         *   buf[2] = caller SP (%rsp / sp / x2)
         * Functions calling setjmp keep a real frame pointer (has_frame_address),
         * keep automatics and call-spanning temps on the stack (has_setjmp), and
         * save/restore the full ISA callee-saved GPR set in prologue/epilogue. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_setjmp") == 0 ||
             strcmp(callee->s.str, "__builtin_longjmp") == 0)) {
            bool is_longjmp = (strcmp(callee->s.str, "__builtin_longjmp") == 0);
            c->lowering.has_frame_address = true;
            if (!is_longjmp) {
                c->lowering.has_setjmp = true;
            }

            ASTRef buf_arg = node->right;                 /* first arg: the buf */
            int buf_temp = lower_expr(c, arena, buf_arg);
            c->last_expr_is_float = 0;

            if (is_longjmp) {
                ZeroCCASTNode *bn = zero_cc_ast_get(arena, buf_arg);
                ASTRef val_arg = (bn && bn->next != AST_NULL) ? bn->next : AST_NULL;
                int val_raw = lower_expr(c, arena, val_arg);
                /* C99 7.13.2.1: if val == 0, setjmp returns 1.
                 * Branchless normalization: val = val_raw | (val_raw == 0). */
                int is_zero = zc_alloc_temp(c);
                ir_emit_cmp_zero(c, val_raw);
                ir_emit_cond_set(c, is_zero, CC_EQ);
                int val_norm = zc_alloc_temp(c);
                ir_emit_or(c, val_norm, val_raw, is_zero);

                ir_emit_longjmp(c, (uint32_t)buf_temp, (uint32_t)val_norm);
                /* longjmp never returns: block fall-through with an infinite
                 * loop (the setjmp site in the target function resumes). */
                uint16_t loop_lbl = (uint32_t)c->ir_next_label++;
                ir_emit_label(c, loop_lbl);
                ir_emit_jmp(c, loop_lbl);
                *out_temp = VREG_0;
                return true;
            }

            /* setjmp: emit inline OP_SETJMP (sets VREG_0 = 0 on first pass,
             * or lands at resume label with VREG_0 = val from OP_LONGJMP),
             * then capture VREG_0 into a fresh allocatable temp. */
            uint16_t resume_lbl = (uint32_t)c->ir_next_label++;
            ir_emit_setjmp(c, (uint32_t)buf_temp, resume_lbl);
            int res = zc_alloc_temp(c);
            ir_emit_mov_reg(c, res, VREG_0);
            *out_temp = res;
            return true;
        }

        /* __builtin_alloca(size) / alloca(size) - dynamic stack allocation */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_alloca") == 0 ||
             strcmp(callee->s.str, "alloca") == 0)) {
            c->lowering.vla.has_runtime_vla = true; /* no sibling tail call (20010122-1) */
            int size_temp = lower_expr(c, arena, node->right);
            int add15 = zc_alloc_temp(c); ir_emit_mov_imm(c, add15, 15);
            int size_p15 = zc_alloc_temp(c);
            ir_emit_add(c, size_p15, size_temp, add15);
            int mask16 = zc_alloc_temp(c); ir_emit_mov_imm(c, mask16, -16);
            int aligned_size = zc_alloc_temp(c);
            ir_emit_and(c, aligned_size, size_p15, mask16);
            int ptr_temp = zc_alloc_temp(c);
            ir_emit_vla_alloc(c, ptr_temp, aligned_size);
            c->last_expr_is_float = 0;
            *out_temp = ptr_temp;
            return true;
        }

        /* GNU complex part extractors: __real(E) / __real__(E) load
         * the first half of the address-form complex value, __imag / __imag__
         * the second. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__real") == 0 ||
             strcmp(callee->s.str, "__real__") == 0 ||
             strcmp(callee->s.str, "__imag") == 0 ||
             strcmp(callee->s.str, "__imag__") == 0)) {
            bool is_imag = (callee->s.str[2] == 'i');
            ZeroCCASTNode *cx_node = zero_cc_ast_get(arena, node->right);
            TypeInfo *cx_ti = ast_node_get_typeinfo(c, cx_node);
            const TypeInfo *el_ti = (cx_ti && cx_ti->kind == TYPE_KIND_COMPLEX) ? cx_ti->details.array.base : NULL;
            const ZeroCCType *el_zt = NULL;
            if (!el_ti && cx_node && cx_node->tag == NODE_IDENT) {
                ZeroCCSym *sym = zero_cc_find_local(c, cx_node->s.str);
                if (sym && zero_cc_type_is_complex(&sym->type)) el_zt = sym->type.base;
                else {
                    ZeroCCGlobalVar *gv = find_global_var(c, cx_node->s.str);
                    if (gv && zero_cc_type_is_complex(&gv->type)) el_zt = gv->type.base;
                }
            }
            size_t esz = el_ti ? type_size(el_ti) : (el_zt ? el_zt->size : 8);
            if (esz == 0) esz = 8;
            bool is_elem_fp = el_ti ? type_is_floating(el_ti) :
                              (el_zt ? (el_zt->tag == TYPE_FLOAT || el_zt->tag == TYPE_DOUBLE) : true);
            if (is_elem_fp && esz != 4 && esz != 8) esz = 8; /* long double: double model */
            int addr = lower_expr(c, arena, node->right);
            int res = zc_alloc_temp(c);
            int la = addr;
            if (is_imag) {
                int off = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off, (int)esz);
                la = zc_alloc_temp(c);
                ir_emit_add(c, la, addr, off);
            }
            if (is_elem_fp) {
                if (esz == 4) ir_emit_vloadss(c, res, (uint32_t)la);
                else ir_emit_vloadsd(c, res, (uint32_t)la);
                c->last_expr_is_float = 1;
            } else {
                bool is_u = el_ti ? type_is_unsigned(el_ti) :
                            (el_zt ? zero_cc_type_is_unsigned(el_zt) : false);
                if (esz == 1) {
                    ir_emit_load_byte(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 8);
                } else if (esz == 2) {
                    ir_emit_load_16(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 16);
                } else if (esz == 4) {
                    ir_emit_load_32(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 32);
                } else {
                    ir_emit_deref(c, res, la);
                }
                c->last_expr_is_float = 0;
            }
            *out_temp = res;
            return true;
        }
    return false;
}

/* Builtin lowering group 3: returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_grp3(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        /* __builtin_expect(cond, val) is a branch-hint builtin: it
         * evaluates to `cond` (the hint is ignored by ZeroCC's codegen).
         * Lower to the condition expression and evaluate `val` for side effects. */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_expect", 16) == 0) {
            ASTRef expect_arg = node->right;
            int res = lower_expr(c, arena, expect_arg);
            ZeroCCASTNode *arg_node = zero_cc_ast_get(arena, expect_arg);
            if (arg_node && arg_node->next != AST_NULL) {
                (void)lower_expr(c, arena, arg_node->next);
            }
            c->last_expr_is_float = 0;
            *out_temp = res;
            return true;
        }

        /* __builtin_prefetch(addr, rw, locality) is a cache hint.
         * It is a no-op for ZeroCC: evaluate the arguments (so any
         * side effects occur) but emit no memory access. */
        if (callee_is_ident && callee->s.str &&
            strncmp(callee->s.str, "__builtin_prefetch", 18) == 0) {
            ASTRef pa = node->right;
            while (pa != AST_NULL) {
                lower_expr(c, arena, pa);
                ZeroCCASTNode *an = zero_cc_ast_get(arena, pa);
                pa = (an && an->next != AST_NULL) ? an->next : AST_NULL;
            }
            c->last_expr_is_float = 0;
            *out_temp = VREG_0;
            return true;
        }

        /* __builtin_shuffle(a, b) - lane selection: result[i] =
         * (b[i] < n) ? a[b[i]] : b[b[i]-n], n = lanes of a (power of
         * two). Both operands are n-lane vectors (address form); b is
         * the index vector (any integer element width). GCC tolerates
         * out-of-range index values (folded through the low log2(2n)
         * bits), so lower branchlessly per lane on the raw index bits:
         *   m = b[i] & (n-1)              shared element offset
         *   from_a = ((b[i] & n) == 0)
         *   res = (sel & a[m]) | (~sel & b[m])  bit-level select (valid
         *   for integer and float lanes alike). */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_shuffle") == 0) {
            ASTRef sh_a_ref = node->right;
            ZeroCCASTNode *sh_a = sh_a_ref ? zero_cc_ast_get(arena, sh_a_ref) : NULL;
            ZeroCCASTNode *sh_b = (sh_a && sh_a->next != AST_NULL) ?
                zero_cc_ast_get(arena, sh_a->next) : NULL;
            if (sh_a && sh_b) {
                ZeroCCType sh_a_t;
                memset(&sh_a_t, 0, sizeof(sh_a_t));
                bool have_a_t = false;
                TypeInfo *a_ti = ast_node_get_typeinfo(c, sh_a);
                ZeroCCType sh_el_t;
                if (a_ti && type_is_vector(a_ti)) {
                    sh_a_t.tag = TYPE_USER_0;
                    sh_a_t.size = (int32_t)type_size(a_ti);
                    if (a_ti->details.array.base) {
                        sh_el_t = typeinfo_to_zero_cc_type(a_ti->details.array.base);
                        sh_a_t.base = &sh_el_t;
                    }
                    have_a_t = true;
                } else if (sh_a->tag == NODE_IDENT) {
                    ZeroCCSym *as = zero_cc_find_local(c, sh_a->s.str);
                    ZeroCCGlobalVar *ag = as ? NULL : find_global_var(c, sh_a->s.str);
                    if (as && as->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&as->type)) {
                        sh_a_t = as->type; have_a_t = true;
                    } else if (ag && ag->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&ag->type)) {
                        sh_a_t = ag->type; have_a_t = true;
                    }
                }
                if (have_a_t && sh_a_t.size >= 1 && sh_a_t.size <= 128) {
                    size_t a_sz = (size_t)sh_a_t.size;
                    const ZeroCCType *ael = sh_a_t.base;
                    size_t elsz = (ael && ael->size > 0) ? ael->size : 4;
                    size_t n = a_sz / (elsz ? elsz : 1);
                    /* index element size from b */
                    size_t idsz = 4;
                    TypeInfo *b_ti = ast_node_get_typeinfo(c, sh_b);
                    if (b_ti && type_is_vector(b_ti) && b_ti->details.array.base) {
                        idsz = type_size(b_ti->details.array.base);
                    } else if (sh_b->tag == NODE_IDENT) {
                        ZeroCCSym *bs = zero_cc_find_local(c, sh_b->s.str);
                        if (bs && bs->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&bs->type) &&
                            bs->type.base && bs->type.base->size > 0) {
                            idsz = bs->type.base->size;
                        }
                    }
                    if (n >= 1 && (n & (n - 1)) == 0 && n <= 16) {
                        int a_addr = lower_expr(c, arena, sh_a_ref);
                        int b_addr = lower_expr(c, arena, sh_a->next);
                        c->current_stack_frame = (c->current_stack_frame + (int32_t)a_sz + 7) & ~7;
                        int32_t res_off = c->current_stack_frame;
                        int64_t bit_n = (int64_t)n;              /* k-th bit */
                        int64_t mask_nm1 = (int64_t)(n - 1);
                        for (size_t i = 0; i < n; i++) {
                            /* idx = b[i] (raw bits, width-correct load) */
                            int bi_off = zc_alloc_temp(c);
                            if (i == 0) { ir_emit_mov_reg(c, bi_off, b_addr); }
                            else {
                                int bo = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, bo, (int32_t)(i * idsz));
                                ir_emit_add(c, bi_off, b_addr, bo);
                            }
                            int idx = zc_alloc_temp(c);
                            if (idsz == 1) { ir_emit_load_byte(c, idx, bi_off); ir_emit_zext(c, idx, 1); }
                            else if (idsz == 2) { ir_emit_load_16(c, idx, bi_off); ir_emit_zext(c, idx, 2); }
                            else if (idsz == 4) { ir_emit_load_32(c, idx, bi_off); ir_emit_zext(c, idx, 4); }
                            else { ir_emit_deref(c, idx, bi_off); }
                            /* m = idx & (n-1) */
                            int m_mask = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, m_mask, mask_nm1);
                            int m = zc_alloc_temp(c);
                            ir_emit_and(c, m, idx, m_mask);
                            /* off = m * elsz */
                            int off = zc_alloc_temp(c);
                            if (elsz > 1) {
                                int es = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, es, (int32_t)elsz);
                                ir_emit_mul(c, off, m, es);
                            } else {
                                ir_emit_mov_reg(c, off, m);
                            }
                            int aa = zc_alloc_temp(c);
                            ir_emit_add(c, aa, a_addr, off);
                            int ba = zc_alloc_temp(c);
                            ir_emit_add(c, ba, b_addr, off);
                            int av = zc_alloc_temp(c);
                            if (elsz == 1) { ir_emit_load_byte(c, av, aa); ir_emit_zext(c, av, 1); }
                            else if (elsz == 2) { ir_emit_load_16(c, av, aa); ir_emit_zext(c, av, 2); }
                            else if (elsz == 4) { ir_emit_load_32(c, av, aa); ir_emit_zext(c, av, 4); }
                            else { ir_emit_deref(c, av, aa); }
                            int bv = zc_alloc_temp(c);
                            if (elsz == 1) { ir_emit_load_byte(c, bv, ba); ir_emit_zext(c, bv, 1); }
                            else if (elsz == 2) { ir_emit_load_16(c, bv, ba); ir_emit_zext(c, bv, 2); }
                            else if (elsz == 4) { ir_emit_load_32(c, bv, ba); ir_emit_zext(c, bv, 4); }
                            else { ir_emit_deref(c, bv, ba); }
                            /* sel = (idx & n) == 0  ->  0/1 */
                            int n_bit = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, n_bit, bit_n);
                            int ib = zc_alloc_temp(c);
                            ir_emit_and(c, ib, idx, n_bit);
                            int zero_t = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, zero_t, 0);
                            ir_emit_cmp(c, (uint32_t)ib, (uint32_t)zero_t);
                            int cmp_t = zc_alloc_temp(c);
                            ir_emit_cond_set(c, (uint32_t)cmp_t, CC_EQ);
                            int sel = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, sel, -1);
                            int selm = zc_alloc_temp(c);
                            ir_emit_mul(c, selm, cmp_t, sel);
                            int nv = zc_alloc_temp(c);
                            int all_ones = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, all_ones, -1);
                            ir_emit_xor(c, nv, selm, all_ones);
                            int s1 = zc_alloc_temp(c);
                            ir_emit_and(c, s1, selm, av);
                            int s2 = zc_alloc_temp(c);
                            ir_emit_and(c, s2, nv, bv);
                            int lv = zc_alloc_temp(c);
                            ir_emit_or(c, lv, s1, s2);
                            /* store lane i into the result temp */
                            int ra = zc_alloc_temp(c);
                            if (i == 0) {
                                ir_emit_lea(c, ra, BE(c)->fp_reg, -res_off);
                            } else {
                                ir_emit_lea(c, ra, BE(c)->fp_reg, -(int32_t)(res_off - (int32_t)(i * elsz)));
                            }
                            if (elsz == 1) ir_emit_store_byte(c, lv, ra);
                            else if (elsz == 2) ir_emit_store_16(c, lv, ra);
                            else if (elsz == 4) ir_emit_store_32(c, lv, ra);
                            else ir_emit_store_64(c, lv, ra);
                        }
                        int addr = zc_alloc_temp(c);
                        ir_emit_lea(c, addr, BE(c)->fp_reg, -res_off);
                        c->last_expr_is_float = 0;
                        *out_temp = addr;
                        return true;
                    }
                }
            }
        }

        /* __builtin_shufflevector(a, b, idx0, idx1, ...) - lane selection:
         * result[i] = (idx < n) ? a[idx] : (idx < 2n) ? b[idx - n] : 0.
         * The index arguments are compile-time integer constants. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_shufflevector") == 0) {
            ASTRef sh_a_ref = node->right;
            ZeroCCASTNode *sh_a = sh_a_ref ? zero_cc_ast_get(arena, sh_a_ref) : NULL;
            ZeroCCASTNode *sh_b = (sh_a && sh_a->next != AST_NULL) ?
                zero_cc_ast_get(arena, sh_a->next) : NULL;
            if (sh_a && sh_b) {
                ZeroCCType sh_a_t;
                memset(&sh_a_t, 0, sizeof(sh_a_t));
                bool have_a_t = false;
                TypeInfo *a_ti = ast_node_get_typeinfo(c, sh_a);
                ZeroCCType sh_el_t;
                if (a_ti && type_is_vector(a_ti)) {
                    sh_a_t.tag = TYPE_USER_0;
                    sh_a_t.size = (int32_t)type_size(a_ti);
                    if (a_ti->details.array.base) {
                        sh_el_t = typeinfo_to_zero_cc_type(a_ti->details.array.base);
                        sh_a_t.base = &sh_el_t;
                    }
                    have_a_t = true;
                } else if (sh_a->tag == NODE_IDENT) {
                    ZeroCCSym *as = zero_cc_find_local(c, sh_a->s.str);
                    ZeroCCGlobalVar *ag = as ? NULL : find_global_var(c, sh_a->s.str);
                    if (as && as->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&as->type)) {
                        sh_a_t = as->type; have_a_t = true;
                    } else if (ag && ag->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&ag->type)) {
                        sh_a_t = ag->type; have_a_t = true;
                    }
                }
                if (have_a_t && sh_a_t.size >= 1 && sh_a_t.size <= 128) {
                    size_t a_sz = (size_t)sh_a_t.size;
                    const ZeroCCType *ael = sh_a_t.base;
                    size_t elsz = (ael && ael->size > 0) ? ael->size : 4;
                    size_t n = a_sz / (elsz ? elsz : 1);

                    size_t num_indices = 0;
                    ASTRef cur_idx_ref = sh_b->next;
                    while (cur_idx_ref != AST_NULL) {
                        num_indices++;
                        ZeroCCASTNode *in = zero_cc_ast_get(arena, cur_idx_ref);
                        cur_idx_ref = in ? in->next : AST_NULL;
                    }

                    if (n >= 1 && num_indices >= 1 && num_indices <= 64) {
                        int a_addr = lower_expr(c, arena, sh_a_ref);
                        int b_addr = lower_expr(c, arena, sh_a->next);
                        size_t res_size = num_indices * elsz;
                        if (res_size > 16) c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
                        c->current_stack_frame = (c->current_stack_frame + (int32_t)res_size + 7) & ~7;
                        int32_t res_off = c->current_stack_frame;

                        cur_idx_ref = sh_b->next;
                        for (size_t k = 0; k < num_indices && cur_idx_ref != AST_NULL; k++) {
                            ZeroCCASTNode *in = zero_cc_ast_get(arena, cur_idx_ref);
                            int64_t idx_val = -1;
                            if (in && in->tag == NODE_INT) {
                                idx_val = in->int_val;
                            } else if (in) {
                                idx_val = (int64_t)lower_expr(c, arena, cur_idx_ref);
                            }

                            int val_lane = zc_alloc_temp(c);
                            if (idx_val >= 0 && (size_t)idx_val < n) {
                                int aa = zc_alloc_temp(c);
                                if (idx_val == 0) {
                                    ir_emit_mov_reg(c, aa, a_addr);
                                } else {
                                    int off = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, off, (int32_t)(idx_val * elsz));
                                    ir_emit_add(c, aa, a_addr, off);
                                }
                                if (elsz == 1) { ir_emit_load_byte(c, val_lane, aa); ir_emit_zext(c, val_lane, 1); }
                                else if (elsz == 2) { ir_emit_load_16(c, val_lane, aa); ir_emit_zext(c, val_lane, 2); }
                                else if (elsz == 4) { ir_emit_load_32(c, val_lane, aa); ir_emit_zext(c, val_lane, 4); }
                                else { ir_emit_deref(c, val_lane, aa); }
                            } else if (idx_val >= (int64_t)n && (size_t)idx_val < 2 * n) {
                                size_t b_idx = (size_t)idx_val - n;
                                int ba = zc_alloc_temp(c);
                                if (b_idx == 0) {
                                    ir_emit_mov_reg(c, ba, b_addr);
                                } else {
                                    int off = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, off, (int32_t)(b_idx * elsz));
                                    ir_emit_add(c, ba, b_addr, off);
                                }
                                if (elsz == 1) { ir_emit_load_byte(c, val_lane, ba); ir_emit_zext(c, val_lane, 1); }
                                else if (elsz == 2) { ir_emit_load_16(c, val_lane, ba); ir_emit_zext(c, val_lane, 2); }
                                else if (elsz == 4) { ir_emit_load_32(c, val_lane, ba); ir_emit_zext(c, val_lane, 4); }
                                else { ir_emit_deref(c, val_lane, ba); }
                            } else {
                                ir_emit_mov_imm(c, val_lane, 0);
                            }

                            int ra = zc_alloc_temp(c);
                            if (k == 0) {
                                ir_emit_lea(c, ra, BE(c)->fp_reg, -res_off);
                            } else {
                                ir_emit_lea(c, ra, BE(c)->fp_reg, -(int32_t)(res_off - (int32_t)(k * elsz)));
                            }
                            if (elsz == 1) ir_emit_store_byte(c, val_lane, ra);
                            else if (elsz == 2) ir_emit_store_16(c, val_lane, ra);
                            else if (elsz == 4) ir_emit_store_32(c, val_lane, ra);
                            else ir_emit_store_64(c, val_lane, ra);

                            cur_idx_ref = in ? in->next : AST_NULL;
                        }

                        int addr = zc_alloc_temp(c);
                        ir_emit_lea(c, addr, BE(c)->fp_reg, -res_off);
                        c->last_expr_is_float = 0;
                        *out_temp = addr;
                        return true;
                    }
                }
            }
        }

        /* __builtin_unreachable() / __builtin_trap() - no value, no libc
         * symbol: emit the target's trap instruction (x86-64 ud2,
         * AArch64 brk #0, RISC-V unimp). Reaching __builtin_unreachable
         * is UB; __builtin_trap guarantees a fault either way. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__builtin_unreachable") == 0 ||
             strcmp(callee->s.str, "__builtin_trap") == 0)) {
            ir_emit_trap(c);
            c->last_expr_is_float = 0;
            *out_temp = VREG_0;
            return true;
        }
    return false;
}
