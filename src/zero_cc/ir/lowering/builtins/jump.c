/* AST Lowering - jump builtins (Sprint 378, from lowering/builtins/g1.c) */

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
#include "zero_cc/ir/lowering/x87_ext80_complex.h"

static size_t zc_cx_elem_size(const TypeInfo *cx) {
    return cx && cx->kind == TYPE_KIND_COMPLEX && cx->details.array.base
        ? type_size(cx->details.array.base) : 8;
}

/* Builtin lowering (apply, setjmp and longjmp, alloca, __real and __imag): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_jump(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;
        /* Sprint 1430: conj/creal/cimag on _Complex _Float128 stay in
         * binary128 (the generic complex builtin path loads parts into
         * the double model). */
        if (callee_is_ident && callee->s.str) {
            const char *bn = callee->s.str;
            if (strncmp(bn, "__builtin_", 10) == 0) bn += 10;
            int cxk = !strcmp(bn, "conj") || !strcmp(bn, "conjl") ? 1 :
                      !strcmp(bn, "creal") || !strcmp(bn, "creall") ? 2 :
                      !strcmp(bn, "cimag") || !strcmp(bn, "cimagl") ? 3 : 0;
            ZeroCCASTNode *cx_node = zero_cc_ast_get(arena, node->right);
            TypeInfo *cx_ti = cx_node ? ast_node_get_typeinfo(c, cx_node) : NULL;
            const ZeroCCType *el_zt = NULL;
            if (cxk && cx_node && cx_node->tag == NODE_IDENT) {
                ZeroCCSym *sym = zero_cc_find_local(c, cx_node->s.str);
                if (sym && zero_cc_type_is_complex(&sym->type)) el_zt = sym->type.base;
                else {
                    ZeroCCGlobalVar *gv = find_global_var(c, cx_node->s.str);
                    if (gv && zero_cc_type_is_complex(&gv->type)) el_zt = gv->type.base;
                }
            }
            if (cxk && ((cx_ti && cx_ti->kind == TYPE_KIND_COMPLEX &&
                         zc_cx_f128_el_ti(c, cx_ti->details.array.base)) ||
                        zc_cx_f128_el_zt(c, el_zt))) {
                int addr = lower_expr(c, arena, node->right);
                if (cxk == 1) {
                    *out_temp = zc_cx_f128_conj(c, addr);
                    c->expr.is_float = 0;
                } else {
                    *out_temp = zc_emit_f128_copy(c,
                        zc_cx_f128_part_addr(c, addr, cxk == 3));
                    c->expr.is_float = 0;
                }
                return true;
            }
        }
        /* Sprint 1430: __builtin_complex(re, im) with a _Float128
         * part builds the 32-byte binary128 complex object; other
         * element types keep the generic path below. */
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_complex") == 0) {
            ZeroCCASTNode *re_n = zero_cc_ast_get(arena, node->right);
            ZeroCCASTNode *im_n = re_n ? zero_cc_ast_get(arena, re_n->next) : NULL;
            TypeInfo *re_ti = re_n ? ast_node_get_typeinfo(c, re_n) : NULL;
            TypeInfo *im_ti = im_n ? ast_node_get_typeinfo(c, im_n) : NULL;
            if (re_n && im_n &&
                (zc_cx_f128_el_ti(c, re_ti) || zc_cx_f128_el_ti(c, im_ti) ||
                 zc_rv_cx_quad_storage(c, zc_cx_elem_size(ast_node_get_typeinfo(c, node))))) {
                int re_v = lower_expr(c, arena, node->right);
                int re_q = zc_f128_convert_temp(c, re_v, re_ti);
                int im_v = lower_expr(c, arena, re_n->next);
                int im_q = zc_f128_convert_temp(c, im_v, im_ti);
                int obj = zc_cx_f128_new_obj(c);
                zc_cx_f128_store_parts(c, obj, re_q, im_q);
                c->expr.is_float = 0;
                *out_temp = obj;
                return true;
            }
            TypeInfo *cx_ti = ast_node_get_typeinfo(c, node);
            if (re_n && im_n && zc_ti_is_ext80_complex(c, cx_ti)) {
                int re_x = zc_ext80_exp_operand(c, arena, node->right);
                *out_temp = zc_ext80_make_complex(c, re_x,
                    zc_ext80_exp_operand(c, arena, re_n->next));
                return true;
            }
            if (re_n && im_n && cx_ti && cx_ti->kind == TYPE_KIND_COMPLEX) {
                const TypeInfo *el = cx_ti->details.array.base;
                size_t esz = el ? type_size(el) : 8;
                ASTRef part[2] = { node->right, re_n->next };
                TypeInfo *part_ti[2] = { re_ti, im_ti };
                int val[2];
                for (int i = 0; i < 2; i++) {
                    val[i] = lower_expr(c, arena, part[i]);
                    if (!c->expr.is_float && part_ti[i] && zc_ti_is_quad(c, part_ti[i]))
                        val[i] = c->tgt.isa == ISA_AARCH64 ? zc_cx_quad_to_double(c, val[i])
                                                           : zc_emit_f128_to_double(c, val[i]);
                    else if (!c->expr.is_float)
                        val[i] = zc_emit_int_to_fp(c, val[i], part_ti[i], false);
                }
                c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                c->loc.stack_frame = (c->loc.stack_frame + (int32_t)(esz * 2) + 7) & ~7;
                int obj = zc_alloc_temp(c);
                ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
                int off = zc_alloc_temp(c); ir_emit_mov_imm(c, off, (int)esz);
                int hi = zc_alloc_temp(c); ir_emit_add(c, hi, obj, off);
                zc_cx_store_fp_part(c, obj, val[0], esz, zc_cx_elem_half_ti(el));
                zc_cx_store_fp_part(c, hi, val[1], esz, zc_cx_elem_half_ti(el));
                c->expr.is_float = 0;
                *out_temp = obj;
                return true;
            }
        }
        if (callee_is_ident && callee->s.str &&
            strcmp(callee->s.str, "__builtin_apply") == 0) {
            ASTRef arg0 = node->right;
            ZeroCCASTNode *a0n = zero_cc_ast_get(arena, arg0);
            ASTRef arg1 = (a0n && a0n->next != AST_NULL) ? a0n->next : AST_NULL;
            int fn_temp = lower_expr(c, arena, arg0);
            c->expr.is_float = 0;
            int p_temp = (arg1 != AST_NULL) ? lower_expr(c, arena, arg1) : -1;
            c->expr.is_float = 0;
            /* Third arg (nbytes) - lowered for side effects, value unused. */
            ZeroCCASTNode *a1n = (arg1 != AST_NULL) ? zero_cc_ast_get(arena, arg1) : NULL;
            ASTRef arg2 = (a1n && a1n->next != AST_NULL) ? a1n->next : AST_NULL;
            if (arg2 != AST_NULL) { lower_expr(c, arena, arg2); c->expr.is_float = 0; }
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
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    fp_spill_offsets[fp_arg_idx] = c->loc.stack_frame;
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
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t callee_spill_off = c->loc.stack_frame;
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
                last_instr->call_fp_regs = (uint8_t)(fp_arg_idx < fp_regs_avail ? fp_arg_idx : fp_regs_avail);
                for (int a = 2; a < all_arg_count; a++) {
                    ir_emit_call_arg(c, (uint32_t)all_arg_temps[a], all_arg_is_fp[a], all_arg_stack_pos[a]);
                }
            }
            for (int f = 0; f < fp_arg_idx && f < 16; f++) {
                ir_emit_call_fpslot(c, (uint8_t)((fp_spill_offsets[f] >> 24) & 0xFF),
                                    fp_spill_offsets[f] & ZC_FPSLOT_OFF_MASK);
            }
            /* Result: mirror the direct-call path's materialization. */
            ZeroCCType call_ret = apply_ret;
            if (call_ret.tag == TYPE_FLOAT || call_ret.tag == TYPE_DOUBLE) {
                c->expr.is_float = 1;
                int fp_res = zc_alloc_temp(c);
                ir_emit_fmov(c, (uint32_t)fp_res, (uint32_t)VREG_F0);
                *out_temp = fp_res;
                return true;
            }
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;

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
                uint16_t loop_lbl = (uint32_t)c->ir.next_label++;
                ir_emit_label(c, loop_lbl);
                ir_emit_jmp(c, loop_lbl);
                *out_temp = VREG_0;
                return true;
            }

            /* setjmp: emit inline OP_SETJMP (sets VREG_0 = 0 on first pass,
             * or lands at resume label with VREG_0 = val from OP_LONGJMP),
             * then capture VREG_0 into a fresh allocatable temp. */
            uint16_t resume_lbl = (uint32_t)c->ir.next_label++;
            ir_emit_setjmp(c, (uint32_t)buf_temp, resume_lbl);
            int res = zc_alloc_temp(c);
            ir_emit_mov_reg(c, res, VREG_0);
            *out_temp = res;
            return true;
        }

        /* A libc setjmp also returns twice. Mark the caller the same way and
         * let the ordinary call lowering emit the call. */
        if (callee_is_ident && callee->s.str &&
            (strcmp(callee->s.str, "__sigsetjmp") == 0 ||
             strcmp(callee->s.str, "sigsetjmp") == 0 ||
             strcmp(callee->s.str, "setjmp") == 0 ||
             strcmp(callee->s.str, "_setjmp") == 0)) {
            c->lowering.has_frame_address = true;
            c->lowering.has_setjmp = true;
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
            c->expr.is_float = 0;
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
            int elem_half = el_ti ? zc_cx_elem_half_ti(el_ti) : zc_cx_elem_half_zt(el_zt);
            bool is_elem_fp = el_ti ? zc_cx_elem_fp_ti(el_ti) :
                              (el_zt ? zc_cx_elem_fp_zt(el_zt) : true);
            if (is_elem_fp && elem_half == 0 && esz != 4 && esz != 8 && esz != 16) esz = 8; /* LD stride 16 */
            int addr = lower_expr(c, arena, node->right);
            int res = zc_alloc_temp(c);
            int la = addr;
            if (is_imag) {
                int off = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off, (int)esz);
                la = zc_alloc_temp(c);
                ir_emit_add(c, la, addr, off);
            }
            c->expr.is_64 = 0;
            if (is_elem_fp && (zc_rv_cx_quad_storage(c, esz) ||
                               zc_cx_f128_el_ti(c, el_ti) ||
                               zc_cx_f128_el_zt(c, el_zt))) {
                res = zc_emit_f128_copy(c, la);
                c->expr.is_float = 0;
            } else if (is_elem_fp) {
                res = zc_cx_load_fp_part(c, la, esz, elem_half);
                if (zc_long_double_is_binary128(c) && esz == 16) {
                    res = zc_emit_f128_from_double(c, res);
                    c->expr.is_float = 0;
                } else {
                    c->expr.is_float = 1;
                }
            } else {
                bool is_u = el_ti ? type_is_unsigned(el_ti) :
                            (el_zt ? zero_cc_type_is_unsigned(el_zt) : false);
                if (esz == 1) {
                    ir_emit_load_byte(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 1);
                } else if (esz == 2) {
                    ir_emit_load_16(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 2);
                } else if (esz == 4) {
                    ir_emit_load_32(c, res, la);
                    if (!is_u) ir_emit_sext(c, res, 4);
                } else if (zc_target_is_32bit(c)) {
                    /* A native dereference reads only the low word on ILP32. */
                    ir_emit_load64(c, res, la, 0);
                    c->expr.is_64 = 1;
                } else {
                    ir_emit_deref(c, res, la);
                }
                c->expr.is_float = 0;
            }
            *out_temp = res;
            return true;
        }
    return false;
}
