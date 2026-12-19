/* AST Lowering - hint builtins (Sprint 378, from lowering/builtins/g1.c) */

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

/* GNU x86 PAUSE is a hint with a compiler memory barrier, not a hardware
 * fence. Reuse the operand-free asm anchor for both x86 emitters. */
static void lower_x86_pause(ZeroCCCompiler *c, const ZeroCCASTNode *call) {
    if (c->tgt.isa != ISA_X86_64 || call->right != AST_NULL) {
        diag_report_error_at_token(c, "__builtin_ia32_pause requires x86-64 and no arguments");
        c->diag.had_error = 1;
        return;
    }
    static const char instruction[] = "pause";
    ir_emit(c, (Instr){.op = OP_ASM, .temp_dest = 0,
                       .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                       .cond = 1, /* memory clobber */
                       .flags_out = 0xFF, .flags_in = 0xFF,
                       .imm64 = (int64_t)(intptr_t)instruction});
}

/* Builtin lowering (expect, prefetch, shuffle, unreachable, trap): returns true when a builtin in this group was lowered. */
bool zc_lower_builtin_hint(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

    if (callee_is_ident && callee->s.str && strcmp(callee->s.str, "__builtin_ia32_pause") == 0) {
        lower_x86_pause(c, node);
        c->expr.is_float = 0;
        *out_temp = VREG_0;
        return true;
    }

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
            c->expr.is_float = 0;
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
            c->expr.is_float = 0;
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
                        c->loc.stack_frame = (c->loc.stack_frame + (int32_t)a_sz + 7) & ~7;
                        int32_t res_off = c->loc.stack_frame;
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
                        c->expr.is_float = 0;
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
                        if (res_size > 16) c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                        c->loc.stack_frame = (c->loc.stack_frame + (int32_t)res_size + 7) & ~7;
                        int32_t res_off = c->loc.stack_frame;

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
                        c->expr.is_float = 0;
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
            c->expr.is_float = 0;
            *out_temp = VREG_0;
            return true;
        }
    return false;
}
