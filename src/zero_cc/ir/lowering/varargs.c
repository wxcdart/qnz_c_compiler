/* AST Lowering - variadic argument lowering (va_start / va_arg)
 * (Sprint 114: extracted from lowering/builtins/builtins.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/a32_vfp_groups.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/ir/lowering/x87_ld_convert.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/ir/lowering/a64_var_hfa_lower.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"

int lower_expr_va_start(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        /* va_start(ap, last) - initialize the ABI-correct va_list.
         *
         * The callee prologue spilled ALL argument registers into a 16-slot save area above the locals
         * (see the variadic spill in zero_cc_lower_ast): slots 0..5 = integer arg regs in order, slots
         * 6..13 = FP arg regs in order. Named parameters consume the streams in order, so the streams
         * start just past the named count. Once a stream is exhausted (ptr == end) reads continue from ovf
         * - the shared stack-overflow area (the caller's stack args, in argument order).
         *
         * va_list layout (5 x 8-byte pointers): +0 gp, +8 gp_end, +16 fp, +24 fp_end, +32 ovf. */
        int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
        ZeroCCFunction *fn = zero_cc_get_current_fn(c);

        if (ap_addr != TEMP_NONE && fn) {

            /* Save area base: above all named locals (mirrors the
             * prologue's base_spill_offset = locals-top + 8). */
            int32_t top_local = (int32_t)BE(c)->callee_save_frame_reserve;
            for (size_t i = 0; i < c->loc.count; i++) {
                if (c->loc.syms[i].stack_offset > top_local) top_local = c->loc.syms[i].stack_offset;
            }
            int slot_sz = zc_target_traits(c)->is_32bit ? 4 : 8;
            int32_t save_base = c->tgt.isa == ISA_AARCH64 || fn->has_variadic_chain
                ? fn->variadic_gp_save_off : top_local + slot_sz;

            /* Named params consume the GP/FP streams in order (mirror the prologue's param-save loop,
             * incl. the hidden sret pointer and multi-chunk struct params). */
            int gp_regs = BE(c)->conv->int_arg_reg_count;
            int fp_regs = BE(c)->conv->fp_arg_reg_count;
            int gp_idx = (int)zc_group_current_result(c, &fn->return_type).reserved_gp;
            int fp_idx = 0;
            int stack_named = 0;  /* stack-passed named params (ovf base) */
            /* Sprint 585: mirror the caller's plain AAPCS-VFP placement so named arguments in s8..s15 do
             * not push the overflow base, and stacked plain arguments count their real word slots (float
             * 1, double an aligned pair). */
            uint32_t a32_used = 0;
            bool a32_plain = c->tgt.isa == ISA_AARCH32 && !fn->is_nested;
            for (size_t p = fn->has_variadic_chain ? fn->nested_captured_count : 0;
                 p < fn->param_count && p < c->loc.count; p++) {
                ZeroCCSym *ps = &c->loc.syms[p];
                if (!ps->is_param) continue;
                if (a32_plain && (zero_cc_type_is_complex(&ps->type) ||
                                  zero_cc_type_is_vector(&ps->type) ||
                                  ps->type.is_float128 || ps->type.is_decimal ||
                                  zc_half_fp_abi(c, &ps->type) ||
                                  zc_bf16_fp_abi(c, &ps->type)))
                    a32_plain = false;
                bool pfp = (ps->type.tag == TYPE_FLOAT || ps->type.tag == TYPE_DOUBLE) ||
                           (!fn->is_ms_abi && !c->is_win64_abi && zc_half_fp_abi(c, &ps->type));
                /* (the zc_half_fp_abi term: a named _Float16 parameter consumes an SSE register slot under
                 * the x86-64 gcc ABI, so the FP stream starts past it - matching the prologue's param-save
                 * loop.) */
                if (c->tgt.isa == ISA_AARCH32 && fn->is_variadic && (!fn->is_nested || fn->has_variadic_chain) &&
                    zc_a32_base_fp_scalar(&ps->type)) pfp = false; /* use core-word accounting */
                /* Aggregates above the reference threshold take ONE hidden-pointer slot (psABI; 9-16B on
                 * the 32-bit targets, >16B elsewhere), not one slot per chunk. */
                bool phidden = (ps->type.tag == TYPE_STRUCT || ps->type.tag == TYPE_UNION) &&
                               ps->type.size > zero_cc_abi_agg_ref_threshold(c, false);
                bool pmulti = (ps->type.tag == TYPE_STRUCT || ps->type.tag == TYPE_UNION) && ps->type.size > 8 && !phidden;
                /* Ordinary 5-8B records use two word slots. The aligned
                 * AArch32 base-PCS case below needs the same hole as the
                 * caller and prologue before initializing the tail cursor. */
                bool pword2 = zc_target_traits(c)->is_32bit &&
                              (ps->type.tag == TYPE_STRUCT || ps->type.tag == TYPE_UNION) &&
                              ps->type.size > 4 && ps->type.size <= 8;
                bool cap_byref = fn->is_nested && p < fn->nested_captured_count &&
                                 fn->nested_capture_byref && fn->nested_capture_byref[p];
                bool goto_pair = fn->is_nested && p >= fn->nested_captured_count &&
                                 p < fn->nested_captured_count + 2 * (size_t)fn->goto_pair_count;
                if (c->tgt.isa == ISA_AARCH64 &&
                    zc_a64_hfa_named_cursor(c, zc_hfa_named_layout(c, fn, ps), &fp_idx, &stack_named)) continue;
                if (c->tgt.isa == ISA_RISCV32 && !cap_byref && !goto_pair) {
                    ZcHfaLayout hfa = zc_hfa_named_layout(c, fn, ps);
                    /* A successful named FP placement uses no GP slots. */
                    if (zc_rv32_fp_record_fits(hfa, fp_idx, fp_regs)) {
                        fp_idx += (int)hfa.lanes;
                        continue;
                    }
                }
                if (cap_byref || goto_pair) {
                    /* Sprint 813: hidden nested params ride one GP word each,
                     * whatever the captured object's type. */
                    if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                } else if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                    ps->type.is_long_double &&
                    !zero_cc_type_is_complex(&ps->type)) {
                    /* Sprint 524: named LD variadic param is a 16B SysV stack slot; overflow base skips it
                     * (with its alignment pad). */
                    if (stack_named & 1) stack_named++;
                    stack_named += 2;
                } else if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                           zero_cc_type_is_complex(&ps->type) &&
                           ps->type.base && ps->type.base->is_long_double) {
                    if (stack_named & 1) stack_named++;
                    stack_named += 4;
                } else if (zc_target_traits(c)->is_32bit &&
                           zero_cc_type_is_complex(&ps->type) && ps->type.base &&
                           (ps->type.base->tag == TYPE_FLOAT ||
                            ps->type.base->tag == TYPE_DOUBLE ||
                            ps->type.base->is_long_double)) {
                    /* Sprint 732: 32-bit named FP-complex accounting. AArch32 _Complex float rides two
                     * core words in a variadic signature; _Complex double takes two aligned pairs.
                     * The separate long-double shape stays on the existing path. RV32 halves ride fa
                     * registers first, then the GP/stack word stream like scalar float/double overflow, so
                     * a named _Complex double past fa7 pushes the overflow base. */
                    if (c->tgt.isa == ISA_AARCH32) {
                        if (ps->type.base->size == 4) {
                            for (int w = 0; w < 2; w++) {
                                if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                            }
                        } else if (fn->is_variadic && (!fn->is_nested || fn->has_variadic_chain) && zc_a32_base_complex_double(&ps->type)) {
                            for (int half = 0; half < 2; half++)
                                (void)abi32_a32_take_i64_pair(&gp_idx, &stack_named);
                        } else {
                            for (int half = 0; half < 2; half++) {
                                if (fp_idx < fp_regs) { fp_idx++; continue; }
                                if (stack_named & 1) stack_named++;
                                stack_named += 2;
                            }
                        }
                    } else {
                        /* RV32 complex halves past the fa window ride the caller stack directly (an
                         * aligned word pair per double/long double half in lower_call_arg_complex), unlike
                         * scalar float/double overflow which takes GP words. */
                        for (int half = 0; half < 2; half++) {
                            if (fp_idx < fp_regs) { fp_idx++; continue; }
                            if (ps->type.base->size == 4) {
                                if (gp_idx < gp_regs) gp_idx++;
                                else stack_named++;
                            } else {
                                if (stack_named & 1) stack_named++;
                                stack_named += 2;
                            }
                        }
                    }
                } else if (!zc_target_traits(c)->is_32bit &&
                           zero_cc_type_is_complex(&ps->type) && ps->type.base) {
                    /* Sprint 729: a named _Complex parameter consumes its real stream slots, mirroring the
                     * caller marshal (lower_call_arg_complex): floating complex rides one FP slot per half
                     * (one total for _Complex float in a single FP register), integer complex rides one GP
                     * slot per 8 bytes. Counting one GP slot left va_start one slot early for _Complex
                     * double/long double and _Complex long long, so the first variadic read returned the
                     * named value's second half. x86-64 _Complex long double is the stack case above. */
                    const ZeroCCType *el = ps->type.base;
                    ZcComplexLayout layout = zc_complex_layout(c, el->size, ps->type.size,
                                                                 zero_cc_type_is_floating(el) || el->is_long_double);
                    ZcComplexArgRoute route = zc_complex_arg_route(c, layout, fn->is_nested, false, fp_regs - fp_idx);
                    if (route == ZC_CX_ARG_RV64_FP || route == ZC_CX_ARG_RV64_GP ||
                        route == ZC_CX_ARG_RV64_QUAD_REF) {
                        zc_cx_rv_va_start_count(layout.part_bytes, fp_regs, gp_regs,
                                                &fp_idx, &gp_idx, &stack_named);
                    } else if (layout.floating) {
                        for (unsigned sl = 0; sl < layout.fp_units; sl++) {
                            if (fp_idx < fp_regs) fp_idx++; else stack_named++;
                        }
                    } else {
                        int slots = ps->type.size > 8 ? 2 : 1;
                        for (int sl = 0; sl < slots; sl++) {
                            if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                        }
                    }
                } else if (phidden) {
                    if (zc_target_traits(c)->pass_large_struct_by_value_on_stack) {
                        /* Sprint 158 (System V): a >16B named struct param is a MEMORY argument - it
                         * consumes NO register and occupies ceil(size/8) caller-stack slots, so the
                         * overflow base must skip all of them (c-torture execute/va-arg-4: f(big, s, ...)
                         * - counting the old hidden-pointer slot made va_start skip the first variadic
                         * register). */
                        stack_named += (int)zc_group_layout(ps->type.size, ps->type.align, 8).units;
                    } else {
                        if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                    }
                } else if (pmulti) {
                    int chunks = (int)((ps->type.size + 7) / 8);
                    for (int ch = 0; ch < chunks; ch++) {
                        /* Sprint 158 (x86-64): per-unit class merge - a 9-16B unit holding an FP member
                         * rides the SSE stream, the rest ride the GPR stream (mirrors the prologue param-
                         * save loop). */
                        bool unit_fp = zc_abi_struct_unit_is_fp(c, &ps->type, ch);
                        if (unit_fp) { if (fp_idx < fp_regs) fp_idx++; else stack_named++; }
                        else { if (gp_idx < gp_regs) gp_idx++; else stack_named++; }
                    }
                } else if (pword2 && c->tgt.isa == ISA_AARCH32 && fn->is_variadic &&
                           !fn->is_nested && ps->type.size == 8 && ps->type.align == 8 &&
                           !ps->type.is_vla_struct && zc_a32_vfp_shape(&ps->type).kind == A32_VFP_NONE) {
                    (void)abi32_a32_take_base_pair(abi32_a32_base_unit8_rule(), &gp_idx, &stack_named, NULL);
                } else if (pword2) {
                    for (int w = 0; w < 2; w++) {
                        if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                    }
                } else if (!fn->is_nested && zero_cc_type_is_vector(&ps->type) &&
                           ps->type.size == 16) {
                    /* Sprint 717: a named 16-byte vector parameter is not one GP slot. On x86-64 SysV it
                     * rides one XMM register (or a 16-byte-aligned two-slot stack object past the register
                     * window); on AArch64 / RISC-V64 it rides the same two GP chunks as a 16-byte struct
                     * (mirrors the caller and the prologue param-save loop). The 32-bit targets pass it by
                     * hidden pointer: one GP slot. Counting one GP slot everywhere left va_start pointing
                     * at the named vector's second chunk / first XMM slot. */
                    if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !fn->is_ms_abi) {
                        if (fp_idx < fp_regs) {
                            fp_idx++;
                        } else {
                            if (stack_named & 1) stack_named++;
                            stack_named += 2;
                        }
                    } else if (c->tgt.isa == ISA_AARCH64 || c->tgt.isa == ISA_RISCV64) {
                        for (int ch = 0; ch < 2; ch++) {
                            if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                        }
                    } else {
                        if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                    }
                } else if (c->tgt.isa == ISA_AARCH32 &&
                           (zc_half_fp_abi(c, &ps->type) || zc_bf16_fp_abi(c, &ps->type))) {
                    /* AAPCS base PCS: a named _Float16/__bf16 parameter of
                     * a variadic AArch32 function consumes one core word
                     * (register, then caller-stack), never an S lane. */
                    if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                } else if (pfp && a32_plain &&
                           (ps->type.tag == TYPE_FLOAT || ps->type.tag == TYPE_DOUBLE)) {
                    unsigned lanes = zc_scalar_layout_zt(c, &ps->type).words;
                    if (abi32_a32_take_vfp(&a32_used, lanes, lanes) < 0) {
                        if (ps->type.tag == TYPE_FLOAT) {
                            stack_named++;
                        } else {
                            if (stack_named & 1) stack_named++;
                            stack_named += 2;
                        }
                    } else if (fp_idx < fp_regs) {
                        fp_idx++;
                    }
                } else if (pfp) {
                    if (fp_idx < fp_regs) {
                        fp_idx++;
                    } else if (c->tgt.isa == ISA_RISCV64 && !fn->is_nested && zc_rv64_named_fp(&ps->type)) {
                        if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                    } else if (c->tgt.isa == ISA_RISCV32 && ps->type.tag == TYPE_FLOAT) {
                        (void)abi32_rv32_take_named_word(&gp_idx, &stack_named, gp_regs);
                    } else if (c->tgt.isa == ISA_RISCV32 && ps->type.tag == TYPE_DOUBLE) {
                        /* Sprint 584: same mirroring for a named double past
                         * the window: two GP words (splitting onto the stack
                         * with no even rule), or an aligned stack pair once
                         * the GP stream is full - the Sprint 575 word stream,
                         * now reachable in variadic functions too. */
                        (void)zc_scalar_arg32_pair(c, true, gp_regs, &gp_idx, &stack_named);
                    } else {
                        stack_named++;
                    }
                } else {
                    if (zc_scalar_layout(c, ps->type.size == 8 ? 8 : 4, false).words == 2) {
                        const Abi32A32PairRule *rule = NULL;
                        if (c->tgt.isa == ISA_AARCH32 && fn->is_variadic && (!fn->is_nested || fn->has_variadic_chain)) {
                            if (zc_scalar_i64_pair(c, &ps->type)) rule = abi32_a32_base_pair_rule(ABI32_INT64);
                            else if (zc_a32_base_fp_scalar(&ps->type)) rule = abi32_a32_base_pair_rule(ABI32_FP64);
                        }
                        if (rule) (void)abi32_a32_take_base_pair(rule, &gp_idx, &stack_named, NULL);
                        else (void)zc_scalar_arg32_pair(c, c->tgt.isa == ISA_RISCV32, gp_regs,
                                                       &gp_idx, &stack_named);
                    } else {
                        if (gp_idx < gp_regs) gp_idx++; else stack_named++;
                    }
                }
            }

            if (BE(c)->core.emit_variadic_setup) {
                BE(c)->core.emit_variadic_setup(c, ap_addr, save_base, gp_idx, fp_idx, stack_named);
            }
        }

        c->expr.is_float = 0;
        return VREG_0;
}

/* Sprint 451: read one 4-byte word slot from a 32-bit va_list stream
 * (register save area first, then the shared overflow area),
 * advancing the stream past it. */
static void zc_va32_read_word(ZeroCCCompiler *c, int addr_gp, int addr_gp_end,
                              int addr_ovf, int dst) {
    uint16_t ovf_label = c->ir.next_label++;
    uint16_t end_label = c->ir.next_label++;
    int gp_val = zc_alloc_temp(c);
    ir_emit_deref(c, gp_val, addr_gp);
    int gp_end_val = zc_alloc_temp(c);
    ir_emit_deref(c, gp_end_val, addr_gp_end);
    int step4 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, step4, 4);
    int gp_next = zc_alloc_temp(c);
    ir_emit_add(c, gp_next, gp_val, step4);
    int cond = zc_alloc_temp(c);
    ir_emit_cmp(c, gp_next, gp_end_val);
    ir_emit_cond_set(c, cond, CC_LE);
    ir_emit_je(c, cond, ovf_label);
    ir_emit_deref(c, dst, gp_val);
    ir_emit_store_32(c, gp_next, addr_gp);
    ir_emit_jmp(c, end_label);
    ir_emit_label(c, ovf_label);
    ir_emit_store_32(c, gp_end_val, addr_gp);
    int ovf_val = zc_alloc_temp(c);
    ir_emit_deref(c, ovf_val, addr_ovf);
    ir_emit_deref(c, dst, ovf_val);
    int ovf_next = zc_alloc_temp(c);
    ir_emit_add(c, ovf_next, ovf_val, step4);
    ir_emit_store_32(c, ovf_next, addr_ovf);
    ir_emit_label(c, end_label);
}

/* Sprint 472: resolve the address of the next 8-byte unit in a 32-bit
 * va_list GP stream (register save area first, then the shared
 * overflow area) with the AAPCS32/ILP32 even-register-pair alignment
 * rule, advancing the stream past it. Mirrors the scalar 8-byte path
 * below (Sprint 451). Delivers the unit's ADDRESS in `addr_out` so the
 * caller can pick its own loads (32-bit pair temps do not survive an
 * ir_emit_store_64 round-trip). */
static void zc_va32_unit8_addr(ZeroCCCompiler *c, int addr_gp, int addr_gp_end,
                               int addr_ovf, int gp_save_bytes, int addr_out,
                               const Abi32A32PairRule *rule) {
    int step = rule ? rule->words * 4 : 8;
    int core_pad_mask = rule ? (rule->core_align_words - 1) * 4 : 4;
    int stack_align = rule ? rule->stack_align_words * 4 : 8;
    uint16_t ovf_label = c->ir.next_label++;
    uint16_t end_label = c->ir.next_label++;
    int gp_val = zc_alloc_temp(c);
    ir_emit_deref(c, gp_val, addr_gp);
    int gp_end_val = zc_alloc_temp(c);
    ir_emit_deref(c, gp_end_val, addr_gp_end);
    int t_sz = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_sz, gp_save_bytes);
    int gp_start = zc_alloc_temp(c);
    ir_emit_sub(c, gp_start, gp_end_val, t_sz);
    int reg_off = zc_alloc_temp(c);
    ir_emit_sub(c, reg_off, gp_val, gp_start);
    int t4_val = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t4_val, core_pad_mask);
    int is_odd = zc_alloc_temp(c);
    ir_emit_and(c, is_odd, reg_off, t4_val);
    int gp_aligned = zc_alloc_temp(c);
    ir_emit_add(c, gp_aligned, gp_val, is_odd);
    int step8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, step8, step);
    int gp_next = zc_alloc_temp(c);
    ir_emit_add(c, gp_next, gp_aligned, step8);
    int cond = zc_alloc_temp(c);
    ir_emit_cmp(c, gp_next, gp_end_val);
    ir_emit_cond_set(c, cond, CC_LE);
    ir_emit_je(c, cond, ovf_label);
    int z0a = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z0a, 0);
    ir_emit_add(c, addr_out, gp_aligned, z0a);
    ir_emit_store_32(c, gp_next, addr_gp);
    ir_emit_jmp(c, end_label);
    ir_emit_label(c, ovf_label);
    ir_emit_store_32(c, gp_end_val, addr_gp);
    int ovf_val = zc_alloc_temp(c);
    ir_emit_deref(c, ovf_val, addr_ovf);
    int ot7 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ot7, stack_align - 1);
    int ot_add = zc_alloc_temp(c);
    ir_emit_add(c, ot_add, ovf_val, ot7);
    int ot_mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ot_mask, -stack_align);
    int ovf_aligned = zc_alloc_temp(c);
    ir_emit_and(c, ovf_aligned, ot_add, ot_mask);
    int z0b = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z0b, 0);
    ir_emit_add(c, addr_out, ovf_aligned, z0b);
    int ostep8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ostep8, step);
    int new_ovf = zc_alloc_temp(c);
    ir_emit_add(c, new_ovf, ovf_aligned, ostep8);
    ir_emit_store_32(c, new_ovf, addr_ovf);
    ir_emit_label(c, end_label);
}

int lower_expr_va_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        /* va_arg(ap, type) - extract the next variadic argument.
         * Integer/pointer targets read the GP stream (va_list +0/+8),
         * float/double targets the FP stream (+16/+24); when a stream
         * is exhausted (ptr == end) both continue from the shared
         * overflow pointer (+32). Values are read through the stream
         * pointer (frame-independent dereference). */
        TypeInfo *t_t = ast_node_get_typeinfo(c, node);
        int hfa_addr;
        ZcHfaLayout hfa = zc_hfa_layout_ti(c, t_t, ZC_HFA_VA_ARG);
        if (zc_a64_try_va_hfa(c, arena, node, t_t, hfa, &hfa_addr)) return hfa_addr;
        if (c->tgt.isa == ISA_AARCH64) return zc_lower_a64_va_arg(c, arena, node, t_t);

        /* GNU variably-modified struct: passed as two consecutive GP
         * units - the object pointer, then the total runtime size.
         * Read both (with the stream-exhaustion overflow path) and
         * return the pointer; the enclosing assignment copies the
         * runtime number of bytes (zero_cc_emit_vla_struct_copy). */
        if (t_t && (t_t->kind == TYPE_KIND_STRUCT || t_t->kind == TYPE_KIND_UNION) &&
            t_t->details.record.is_vla_struct && t_t->details.record.tag) {
            ZeroCCType *reg_v = zero_cc_find_struct(c, t_t->details.record.tag);
            if (reg_v && zc_find_vla_struct(reg_v)) {
                int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                int result_v = zc_alloc_temp(c);
                if (ap_addr != TEMP_NONE) {
                    for (int unit = 0; unit < 2; unit++) {
                        int off_pf = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_pf, 0);
                        int addr_ptr_field = zc_alloc_temp(c);
                        ir_emit_add(c, addr_ptr_field, ap_addr, off_pf);
                        int off_ef = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_ef, 8);
                        int addr_end_field = zc_alloc_temp(c);
                        ir_emit_add(c, addr_end_field, ap_addr, off_ef);
                        int off_ovf = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_ovf, 32);
                        int addr_ovf_field = zc_alloc_temp(c);
                        ir_emit_add(c, addr_ovf_field, ap_addr, off_ovf);
                        int hp = zc_alloc_temp(c);
                        ir_emit_deref(c, hp, addr_ptr_field);
                        int he = zc_alloc_temp(c);
                        ir_emit_deref(c, he, addr_end_field);
                        int hd = zc_alloc_temp(c);
                        ir_emit_sub(c, hd, hp, he);
                        uint16_t ov_lbl = c->ir.next_label++;
                        uint16_t ok_lbl = c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)hd, ov_lbl);
                        int val = (unit == 0) ? result_v : zc_alloc_temp(c);
                        ir_emit_deref(c, val, hp);
                        int hn8 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, hn8, -8);
                        int hp2 = zc_alloc_temp(c);
                        ir_emit_add(c, hp2, hp, hn8);
                        ir_emit_store_64(c, hp2, addr_ptr_field);
                        ir_emit_jmp(c, ok_lbl);
                        ir_emit_label(c, ov_lbl);
                        int ho = zc_alloc_temp(c);
                        ir_emit_deref(c, ho, addr_ovf_field);
                        if (unit == 0) {
                            ir_emit_deref(c, result_v, ho);
                        } else {
                            int sv = zc_alloc_temp(c);
                            ir_emit_deref(c, sv, ho);
                            (void)sv;
                        }
                        int ho8 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, ho8, 8);
                        int ho2 = zc_alloc_temp(c);
                        ir_emit_add(c, ho2, ho, ho8);
                        ir_emit_store_64(c, ho2, addr_ovf_field);
                        ir_emit_label(c, ok_lbl);
                    }
                }
                c->expr.is_float = 0;
                return result_v;
            }
        }

        /* Sprint 472: va_arg(ap, _Complex T). The caller marshals the
         * halves into the argument streams (call.c, Sprint 401): a
         * floating complex goes to the FP stream (double complex: two
         * 8-byte slots, one per half; float complex on a single-FP-reg
         * target: one slot holding the {real, imag} pattern), an integer
         * complex to the GP stream (one slot up to 8 bytes total, two
         * past that). A complex rvalue is address-form, so materialize
         * the halves into a 16-byte stack object and return its
         * address. */
        if (t_t && t_t->kind == TYPE_KIND_COMPLEX) {
            TypeInfo *el = t_t->details.array.base;
            ZcComplexLayout layout = zc_complex_layout(c, el ? type_size(el) : 8, 0,
                                                         el ? type_is_floating(el) : true);
            size_t el_sz = layout.part_bytes;
            bool el_fp = layout.floating;
            ZeroCCFunction *va_fn = zero_cc_get_current_fn(c);
            ZcComplexArgRoute route = zc_complex_arg_route(c, layout, va_fn && va_fn->is_nested, true, 0);
            if (zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_ARM32 ||
                zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_RV32) {
                /* Sprint 472: 32-bit va_list - 4-byte fields (+0 gp,
                 * +4 gp_end, +16 ovf), no FP stream: variadic values
                 * travel in the GP stream (AAPCS32/ILP32). Floating
                 * halves are marshalled as 8-byte model doubles in
                 * even-aligned register pairs (the scalar double var-arg
                 * convention, matching the caller); integer complex is
                 * csz/4 plain words. Materialize the halves into a
                 * 16-byte stack object and return its address. */
                size_t csz32 = layout.object_bytes;
                bool ok32 = el_fp ? (el_sz == 4 || el_sz == 8 || el_sz == 16)
                                  : (csz32 == 2 || csz32 == 4 || csz32 == 8 || csz32 == 16);
                if (ok32) {
                    int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                    if (ap_addr != TEMP_NONE) {
                        int addr_gp_end = zc_alloc_temp(c);
                        int t4 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, t4, 4);
                        ir_emit_add(c, addr_gp_end, ap_addr, t4);
                        int addr_ovf = zc_alloc_temp(c);
                        int t16 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, t16, 16);
                        ir_emit_add(c, addr_ovf, ap_addr, t16);
                        int gp_save_bytes =
                            (zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_RV32) ? 32 : 16;
                        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                        c->loc.stack_frame += (int32_t)(csz32 > 16 ? csz32 : 16);
                        int obj = zc_alloc_temp(c);
                        ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
                        if (route == ZC_CX_ARG_RV32_REF && zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_RV32) {
                            /* Sprint 813: anonymous _Complex double arrives by
                             * reference: one GP word pointing at the caller copy. */
                            int ptr = zc_alloc_temp(c);
                            zc_va32_read_word(c, ap_addr, addr_gp_end, addr_ovf, ptr);
                            for (size_t w = 0; w < csz32 / 4; w++) {
                                int src = ptr, dst = obj;
                                if (w > 0) {
                                    int wo = zc_alloc_temp(c); ir_emit_mov_imm(c, wo, (int)(4 * w));
                                    src = zc_alloc_temp(c); ir_emit_add(c, src, ptr, wo);
                                    dst = zc_alloc_temp(c); ir_emit_add(c, dst, obj, wo);
                                }
                                int wv = zc_alloc_temp(c);
                                ir_emit_load_32(c, (uint32_t)wv, (uint32_t)src); ir_emit_store_32(c, wv, dst);
                            }
                        } else if (el_fp) {
                            for (int half = 0; half < 2; half++) {
                                if (el_sz == 4) {
                                    /* _Complex float: one 4-byte word
                                     * per half (float bits) in the GP
                                     * stream - plain words, no pair
                                     * alignment. The 8-byte unit the
                                     * stream advanced past above is
                                     * unused in this shape. */
                                    int word = zc_alloc_temp(c);
                                    zc_va32_read_word(c, ap_addr, addr_gp_end, addr_ovf, word);
                                    int o4 = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, o4, half * 4);
                                    int dst4 = zc_alloc_temp(c);
                                    ir_emit_add(c, dst4, obj, o4);
                                    ir_emit_store_32(c, word, dst4);
                                } else {
                                    int uaddr = zc_alloc_temp(c);
                                    zc_va32_unit8_addr(c, ap_addr, addr_gp_end, addr_ovf,
                                                       gp_save_bytes, uaddr, NULL);
                                    for (int w = 0; w < 2; w++) {
                                        int o4 = zc_alloc_temp(c);
                                        ir_emit_mov_imm(c, o4, w * 4);
                                        int wa = zc_alloc_temp(c);
                                        ir_emit_add(c, wa, uaddr, o4);
                                        int wv = zc_alloc_temp(c);
                                        ir_emit_load_32(c, (uint32_t)wv, (uint32_t)wa);
                                        int od = zc_alloc_temp(c);
                                        /* Sprint 732: RV32 _Complex long
                                         * double halves are model doubles
                                         * in even pairs, stored at the
                                         * 16-byte element stride. */
                                        ir_emit_mov_imm(c, od, half * (int)el_sz + w * 4);
                                        int dstw = zc_alloc_temp(c);
                                        ir_emit_add(c, dstw, obj, od);
                                        ir_emit_store_32(c, wv, dstw);
                                    }
                                }
                            }
                        } else {
                            size_t nwords = (csz32 + 3) / 4;
                            for (size_t w = 0; w < 4; w++) {
                                int word = zc_alloc_temp(c);
                                if (w < nwords)
                                    zc_va32_read_word(c, ap_addr, addr_gp_end, addr_ovf, word);
                                else
                                    ir_emit_mov_imm(c, word, 0);
                                int o4 = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, o4, (int)(4 * w));
                                int dstw = zc_alloc_temp(c);
                                ir_emit_add(c, dstw, obj, o4);
                                ir_emit_store_32(c, word, dstw);
                            }
                        }
                        c->expr.is_float = 0;
                        return obj;
                    }
                }
            }
            if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && el &&
                el->is_long_double) {
                /* Sprint 524: va_arg(ap, _Complex long double) reads
                 * the 32B SysV stack object from the overflow area
                 * (16B aligned), converting each 80-bit half to the
                 * model double at +0/+16 of the result object. */
                int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                if (ap_addr != TEMP_NONE) {
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += 32;
                    int32_t obj_off = c->loc.stack_frame;
                    int obj = zc_alloc_temp(c);
                    ir_emit_lea(c, obj, BE(c)->fp_reg, -obj_off);
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += 32;
                    int32_t scr_off = c->loc.stack_frame;
                    int o32 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, o32, 32);
                    int addr_ovf = zc_alloc_temp(c);
                    ir_emit_add(c, addr_ovf, ap_addr, o32);
                    int ovf = zc_alloc_temp(c);
                    ir_emit_deref(c, ovf, addr_ovf);
                    int t15 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t15, 15);
                    int al = zc_alloc_temp(c);
                    ir_emit_add(c, al, ovf, t15);
                    int mk = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, mk, -16);
                    int aligned = zc_alloc_temp(c);
                    ir_emit_and(c, aligned, al, mk);
                    for (int ch = 0; ch < 4; ch++) {
                        int src = aligned;
                        if (ch > 0) {
                            int oc = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, oc, ch * 8);
                            src = zc_alloc_temp(c);
                            ir_emit_add(c, src, aligned, oc);
                        }
                        int w = zc_alloc_temp(c);
                        ir_emit_deref(c, w, src);
                        ir_emit_store(c, w, BE(c)->fp_reg, -(scr_off - ch * 8));
                    }
                    zc_x87_ld_param_in(c, -scr_off, -obj_off, false);
                    zc_x87_ld_param_in(c, -scr_off + 16, -obj_off + 16, false);
                    int t32 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t32, 32);
                    int new_ovf = zc_alloc_temp(c);
                    ir_emit_add(c, new_ovf, aligned, t32);
                    ir_emit_store_64(c, new_ovf, addr_ovf);
                    c->expr.is_float = 0;
                    return obj;
                }
            }
            /* Sprint 985: nested callees keep the internal FP-stream
             * convention on the caller side, so va_arg must not read
             * the psABI GP stream there. */
            if (route == ZC_CX_ARG_RV64_GP || route == ZC_CX_ARG_RV64_QUAD_REF) {
                int rv_obj = zc_cx_rv_va_arg(c, arena, node, el_sz);
                if (rv_obj != TEMP_NONE) return rv_obj;
            }
            bool one_slot = layout.fp_units == 1;
            size_t csz = layout.object_bytes;
            if (!c->is_win64_abi && (el_fp || el_sz == 1 || el_sz == 2 || el_sz == 4 || el_sz == 8) &&
                (one_slot || csz == 2 || csz == 4 || csz == 8 || csz == 16 || csz == 32)) {
                int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
                if (ap_addr != TEMP_NONE) {
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += (int32_t)(csz > 16 ? csz : 16);
                    int obj = zc_alloc_temp(c);
                    ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
                    int rv = zc_alloc_temp(c);
                    if (one_slot) {
                        /* One FP slot already holds {real, imag} as an
                         * 8-byte pattern in object layout. */
                        zc_va_read_unit(c, ap_addr, true, rv);
                        ir_emit_store_64(c, rv, obj);
                    } else if (!el_fp && csz <= 8 && !zc_target_is_32bit(c)) {
                        /* The caller packs both halves into one GP slot.
                         * A separate store at +el_sz would overwrite imag. */
                        zc_va_read_unit(c, ap_addr, false, rv);
                        ir_emit_store_64(c, rv, obj);
                    } else {
                        int iv = zc_alloc_temp(c);
                        zc_va_read_unit(c, ap_addr, el_fp, rv);
                        if (csz > 8) {
                            zc_va_read_unit(c, ap_addr, el_fp, iv);
                        } else {
                            ir_emit_mov_imm(c, iv, 0);
                        }
                        ir_emit_store_64(c, rv, obj);
                        int o8 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, o8, (int)el_sz); /* LD imag at +16 */
                        int obj2 = zc_alloc_temp(c);
                        ir_emit_add(c, obj2, obj, o8);
                        ir_emit_store_64(c, iv, obj2);
                    }
                    c->expr.is_float = 0;
                    return obj;
                }
            }
        }

        if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && t_t &&
            t_t->is_long_double && t_t->kind == TYPE_KIND_DOUBLE) {
            /* Sprint 524: va_arg(ap, long double) reads the 16B SysV
             * x87 stack slot from the overflow area (16B aligned),
             * converting 80-bit -> model double. The FP register
             * save area never holds a long double. */
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            int result_temp = zc_alloc_temp(c);
            if (ap_addr != TEMP_NONE) {
                int o32 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o32, 32);
                int addr_ovf = zc_alloc_temp(c);
                ir_emit_add(c, addr_ovf, ap_addr, o32);
                int ovf = zc_alloc_temp(c);
                ir_emit_deref(c, ovf, addr_ovf);
                int t15 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t15, 15);
                int al = zc_alloc_temp(c);
                ir_emit_add(c, al, ovf, t15);
                int mk = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mk, -16);
                int aligned = zc_alloc_temp(c);
                ir_emit_and(c, aligned, al, mk);
                int new_ovf = zc_alloc_temp(c);
                ir_emit_add(c, new_ovf, aligned, zc_x87_imm(c, 16));
                ir_emit_store_64(c, new_ovf, addr_ovf);
                if (c->opts.ext80_long_double) {
                    c->expr.is_float = 0;
                    return zc_emit_f128_copy(c, aligned);
                }
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 24;
                int32_t dbl_off = c->loc.stack_frame, scr_off = dbl_off - 8;
                for (int ch = 0; ch < 2; ch++) {
                    int src = aligned;
                    if (ch > 0) {
                        int oc = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, oc, ch * 8);
                        src = zc_alloc_temp(c);
                        ir_emit_add(c, src, aligned, oc);
                    }
                    int w = zc_alloc_temp(c);
                    ir_emit_deref(c, w, src);
                    ir_emit_store(c, w, BE(c)->fp_reg, -(scr_off - ch * 8));
                }
                zc_x87_ld_in(c, -scr_off, -dbl_off);
                ir_emit_fload(c, (uint32_t)result_temp, TEMP_NONE, -dbl_off);
            }
            c->expr.is_float = 1;
            return result_temp;
        }

        bool is_fp = t_t && (t_t->kind == TYPE_KIND_FLOAT || t_t->kind == TYPE_KIND_DOUBLE);
        bool is_vec8 = t_t && type_is_vector(t_t) && type_size(t_t) == 8;

        /* x86-64 System V: va_arg(ap, __m128 / 16-byte vector). The xmm
         * argument register i was spilled whole into the 16B slot at
         * 3*fp_end - 2*fp_ptr (see the variadic spill); the FP stream
         * advances one 8B slot per register as for float/double. Once
         * the registers are exhausted the value comes from the overflow
         * area, 16-byte aligned. The result is the ADDRESS of the vector
         * (vector expressions are address-form). */
        /* x86-64 System V: unnamed __m256 / __m512 arguments are always passed in
         * memory (the register save area only holds xmm), aligned to their size.
         * va_arg reads them from the overflow area: align up, bump past the value.
         * The result is the ADDRESS of the vector (address-form). */
        if (t_t && type_is_vector(t_t) && (type_size(t_t) == 32 || type_size(t_t) == 64) &&
            c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
            !(c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
              c->syms.functions[c->lowering.current_func_idx].is_ms_abi)) {
            int64_t vsz = (int64_t)type_size(t_t);
            int result_w = zc_alloc_temp(c);
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            if (ap_addr != TEMP_NONE) {
                int o32 = zc_alloc_temp(c); ir_emit_mov_imm(c, o32, 32);
                int a_ov = zc_alloc_temp(c); ir_emit_add(c, a_ov, ap_addr, o32);
                int ho = zc_alloc_temp(c); ir_emit_deref(c, ho, a_ov);
                int mA = zc_alloc_temp(c); ir_emit_mov_imm(c, mA, vsz - 1);
                int ho1 = zc_alloc_temp(c); ir_emit_add(c, ho1, ho, mA);
                int mk = zc_alloc_temp(c); ir_emit_mov_imm(c, mk, -vsz);
                ir_emit_and(c, result_w, ho1, mk);
                int psz = zc_alloc_temp(c); ir_emit_mov_imm(c, psz, vsz);
                int ho2 = zc_alloc_temp(c); ir_emit_add(c, ho2, result_w, psz);
                ir_emit_store_64(c, ho2, a_ov);
            }
            c->expr.is_float = 0;
            return result_w;
        }
        /* x86-64 System V: va_arg(ap, __float128) (quad model). The
         * value rides one XMM register, spilled whole into the 16B
         * save-area slot - the layout is identical to the __m128 case
         * below (one FP stream slot per register; the overflow area is
         * 16-byte aligned). The result is the ADDRESS of the value,
         * which is exactly the address form quad consumers expect. */
        if (t_t && (zc_ti_is_quad(c, t_t) || (t_t->is_decimal && t_t->dec_width == 128)) &&
            zc_f128_active(c) &&
            !c->is_win64_abi && BE(c)->conv->fp_arg_reg_count == 8 &&
            !(c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
              c->syms.functions[c->lowering.current_func_idx].is_ms_abi)) {
            int result_v = zc_alloc_temp(c);
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            if (ap_addr != TEMP_NONE) {
                int o16 = zc_alloc_temp(c); ir_emit_mov_imm(c, o16, 16);
                int a_pf = zc_alloc_temp(c); ir_emit_add(c, a_pf, ap_addr, o16);
                int o24 = zc_alloc_temp(c); ir_emit_mov_imm(c, o24, 24);
                int a_ef = zc_alloc_temp(c); ir_emit_add(c, a_ef, ap_addr, o24);
                int o32 = zc_alloc_temp(c); ir_emit_mov_imm(c, o32, 32);
                int a_ov = zc_alloc_temp(c); ir_emit_add(c, a_ov, ap_addr, o32);
                int vp = zc_alloc_temp(c); ir_emit_deref(c, vp, a_pf);
                int ve = zc_alloc_temp(c); ir_emit_deref(c, ve, a_ef);
                int vd = zc_alloc_temp(c); ir_emit_sub(c, vd, vp, ve);
                uint16_t ov_l = c->ir.next_label++;
                uint16_t en_l = c->ir.next_label++;
                ir_emit_je(c, (uint32_t)vd, ov_l);
                int e2 = zc_alloc_temp(c); ir_emit_add(c, e2, ve, ve);
                int e3 = zc_alloc_temp(c); ir_emit_add(c, e3, e2, ve);
                int p2 = zc_alloc_temp(c); ir_emit_add(c, p2, vp, vp);
                ir_emit_sub(c, result_v, e3, p2);
                int n8 = zc_alloc_temp(c); ir_emit_mov_imm(c, n8, -8);
                int vp2 = zc_alloc_temp(c); ir_emit_add(c, vp2, vp, n8);
                ir_emit_store_64(c, vp2, a_pf);
                ir_emit_jmp(c, en_l);
                ir_emit_label(c, ov_l);
                int ho = zc_alloc_temp(c); ir_emit_deref(c, ho, a_ov);
                int m15 = zc_alloc_temp(c); ir_emit_mov_imm(c, m15, 15);
                int ho15 = zc_alloc_temp(c); ir_emit_add(c, ho15, ho, m15);
                int mk = zc_alloc_temp(c); ir_emit_mov_imm(c, mk, -16);
                ir_emit_and(c, result_v, ho15, mk);
                int p16 = zc_alloc_temp(c); ir_emit_mov_imm(c, p16, 16);
                int ho2 = zc_alloc_temp(c); ir_emit_add(c, ho2, result_v, p16);
                ir_emit_store_64(c, ho2, a_ov);
                ir_emit_label(c, en_l);
            }
            c->expr.is_float = 0;
            return result_v;
        }
        if (t_t && type_is_vector(t_t) && type_size(t_t) == 16 && c->tgt.isa == ISA_X86_64 &&
            !c->is_win64_abi && BE(c)->conv->fp_arg_reg_count == 8 &&
            !(c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count &&
              c->syms.functions[c->lowering.current_func_idx].is_ms_abi)) {
            int result_v = zc_alloc_temp(c);
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            if (ap_addr != TEMP_NONE) {
                int o16 = zc_alloc_temp(c); ir_emit_mov_imm(c, o16, 16);
                int a_pf = zc_alloc_temp(c); ir_emit_add(c, a_pf, ap_addr, o16);
                int o24 = zc_alloc_temp(c); ir_emit_mov_imm(c, o24, 24);
                int a_ef = zc_alloc_temp(c); ir_emit_add(c, a_ef, ap_addr, o24);
                int o32 = zc_alloc_temp(c); ir_emit_mov_imm(c, o32, 32);
                int a_ov = zc_alloc_temp(c); ir_emit_add(c, a_ov, ap_addr, o32);
                int vp = zc_alloc_temp(c); ir_emit_deref(c, vp, a_pf);
                int ve = zc_alloc_temp(c); ir_emit_deref(c, ve, a_ef);
                int vd = zc_alloc_temp(c); ir_emit_sub(c, vd, vp, ve);
                uint16_t ov_l = c->ir.next_label++;
                uint16_t en_l = c->ir.next_label++;
                ir_emit_je(c, (uint32_t)vd, ov_l);
                int e2 = zc_alloc_temp(c); ir_emit_add(c, e2, ve, ve);
                int e3 = zc_alloc_temp(c); ir_emit_add(c, e3, e2, ve);
                int p2 = zc_alloc_temp(c); ir_emit_add(c, p2, vp, vp);
                ir_emit_sub(c, result_v, e3, p2);
                int n8 = zc_alloc_temp(c); ir_emit_mov_imm(c, n8, -8);
                int vp2 = zc_alloc_temp(c); ir_emit_add(c, vp2, vp, n8);
                ir_emit_store_64(c, vp2, a_pf);
                ir_emit_jmp(c, en_l);
                ir_emit_label(c, ov_l);
                int ho = zc_alloc_temp(c); ir_emit_deref(c, ho, a_ov);
                int m15 = zc_alloc_temp(c); ir_emit_mov_imm(c, m15, 15);
                int ho15 = zc_alloc_temp(c); ir_emit_add(c, ho15, ho, m15);
                int mk = zc_alloc_temp(c); ir_emit_mov_imm(c, mk, -16);
                ir_emit_and(c, result_v, ho15, mk);
                int p16 = zc_alloc_temp(c); ir_emit_mov_imm(c, p16, 16);
                int ho2 = zc_alloc_temp(c); ir_emit_add(c, ho2, result_v, p16);
                ir_emit_store_64(c, ho2, a_ov);
                ir_emit_label(c, en_l);
            }
            c->expr.is_float = 0;
            return result_v;
        }
        if (t_t && type_is_vector(t_t) && type_size(t_t) == 16 &&
            c->tgt.isa == ISA_RISCV64) {
            /* Sprint 717: va_arg(ap, 16-byte vector) on RISC-V64. The caller marshals the value as the same two
             * consecutive GP chunks as a named 16-byte vector (or a
             * 16-byte struct), each chunk independently spilling to
             * the overflow area once the GP register window is
             * exhausted. Materialize both chunks into a stack object
             * and return its ADDRESS (vector expressions are
             * address-form). The generic scalar path below read only
             * chunk 0 as a value, so the consumer dereferenced the
             * vector's first eight bytes as a pointer and segfaulted;
             * it also left chunk 1 in the stream for the next va_arg. */
            int result_v = zc_alloc_temp(c);
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            if (ap_addr != TEMP_NONE) {
                c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                c->loc.stack_frame += 16;
                ir_emit_lea(c, result_v, BE(c)->fp_reg, -c->loc.stack_frame);
                for (int ch = 0; ch < 2; ch++) {
                    int chunk = zc_alloc_temp(c);
                    zc_va_read_unit(c, ap_addr, false, chunk);
                    int dst = result_v;
                    if (ch > 0) {
                        int o8 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, o8, 8);
                        dst = zc_alloc_temp(c);
                        ir_emit_add(c, dst, result_v, o8);
                    }
                    ir_emit_store_64(c, chunk, dst);
                }
            }
            c->expr.is_float = 0;
            return result_v;
        }
        if (zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_ARM32 ||
            zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_RV32) {
            int result_temp = zc_alloc_temp(c);
            int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
            /* Aggregates are handled separately from scalar pairs below. */
            ZcScalarLayout scalar = zc_scalar_va_layout(c, t_t, is_fp);
            /* AAPCS32 base PCS: an anonymous _Float16/__bf16 argument
             * occupies one 4-byte word (register save slot or overflow
             * word) with the bits in its low half; the upper half is
             * unspecified, so read 2 bytes, not the whole word. */
            bool is_half32 = t_t && (t_t->is_half || t_t->is_bf16) &&
                             type_size(t_t) == 2 &&
                             zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_ARM32;
            if (ap_addr != TEMP_NONE) {
                int off_gp_end = 4;
                int off_ovf = 16;

                int addr_gp = ap_addr;
                int addr_gp_end = zc_alloc_temp(c);
                int t4 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t4, off_gp_end);
                ir_emit_add(c, addr_gp_end, ap_addr, t4);

                int addr_ovf = zc_alloc_temp(c);
                int t16 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t16, off_ovf);
                ir_emit_add(c, addr_ovf, ap_addr, t16);

                uint16_t ovf_label = c->ir.next_label++;
                uint16_t end_label = c->ir.next_label++;

                int gp_save_bytes = (zc_target_traits(c)->va_layout == VA_LIST_LAYOUT_RV32) ? 32 : 16;

                /* Deliver aggregate va_arg in address form (Sprint 451).
                 * Over 8B passes by reference. AAPCS32 composites with
                 * 8-byte alignment occupy an even register pair or an
                 * aligned overflow slot (Sprint 1022 caller padding).
                 * Other 5-8B aggregates copy two words that can straddle
                 * the register/stack boundary. */
                size_t struct_sz = (t_t && (t_t->kind == TYPE_KIND_STRUCT ||
                                            t_t->kind == TYPE_KIND_UNION))
                                       ? type_size(t_t) : 0;
                /* Sprint 765: __int128 rides the same hidden-pointer
                 * word as a >8B aggregate; the result is the object
                 * address (address-form). */
                bool is_i128_va = t_t && t_t->kind == TYPE_KIND_INT128;
                if (struct_sz > 8 || is_i128_va) {
                    zc_va32_read_word(c, addr_gp, addr_gp_end, addr_ovf, result_temp);
                } else if (struct_sz > 4 && c->tgt.isa == ISA_AARCH32 && type_align(t_t) >= 8) {
                    zc_va32_unit8_addr(c, addr_gp, addr_gp_end, addr_ovf, gp_save_bytes,
                                       result_temp, zc_a32_unnamed_unit8_rule(c, t_t));
                } else if (struct_sz > 4) {
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t obj_off = c->loc.stack_frame;
                    ir_emit_lea(c, result_temp, BE(c)->fp_reg, -obj_off);
                    for (int w = 0; w < 2; w++) {
                        int word = zc_alloc_temp(c);
                        zc_va32_read_word(c, addr_gp, addr_gp_end, addr_ovf, word);
                        int dst = result_temp;
                        if (w > 0) {
                            int o4 = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, o4, 4);
                            dst = zc_alloc_temp(c);
                            ir_emit_add(c, dst, result_temp, o4);
                        }
                        ir_emit_store_32(c, word, dst);
                    }
                } else if (is_vec8) {
                    zc_va32_unit8_addr(c, addr_gp, addr_gp_end, addr_ovf, gp_save_bytes,
                                       result_temp, zc_a32_unnamed_unit8_rule(c, t_t));
                } else if (scalar.words == 2) {
                    ZeroCCFunction *fn = zero_cc_get_current_fn(c);
                    bool ordinary_pair = t_t && (t_t->kind == TYPE_KIND_LONG ||
                        (t_t->kind == TYPE_KIND_DOUBLE && !t_t->is_long_double &&
                         !t_t->is_float128 && !t_t->is_decimal));
                    const Abi32A32PairRule *rule = c->tgt.isa == ISA_AARCH32 && ordinary_pair &&
                        fn && fn->is_variadic && (!fn->is_nested || fn->has_variadic_chain)
                        ? abi32_a32_base_pair_rule(scalar.floating ? ABI32_FP64 : ABI32_INT64) : NULL;
                    int step_bytes = rule ? rule->words * 4 : (int)scalar.value_bytes;
                    int core_pad_mask = rule ? (rule->core_align_words - 1) * 4 : 4;
                    int stack_align_bytes = rule ? rule->stack_align_words * 4 : (int)scalar.value_bytes;
                    if (c->tgt.isa == ISA_RISCV32 && ordinary_pair) {
                        Abi32Rv32UnnamedPairRule rv32 = abi32_rv32_unnamed_pair_rule();
                        step_bytes = rv32.words * 4;
                        core_pad_mask = (rv32.core_align_words - 1) * 4;
                        stack_align_bytes = rv32.stack_align_words * 4;
                    }
                    /* Double or 64-bit int: 8-byte aligned, 8 bytes size.
                     * In AAPCS32/ILP32, an 8-byte argument in registers must begin in an even-numbered
                     * register pair. The register save area runs from (gp_end_val - gp_save_bytes) to
                     * gp_end_val. If the current offset from start is odd ((offset & 4) != 0),
                     * skip to the next even register. */
                    int gp_val = zc_alloc_temp(c);
                    ir_emit_deref(c, gp_val, addr_gp);

                    int gp_end_val = zc_alloc_temp(c);
                    ir_emit_deref(c, gp_end_val, addr_gp_end);

                    int t_sz = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_sz, gp_save_bytes);
                    int gp_start = zc_alloc_temp(c);
                    ir_emit_sub(c, gp_start, gp_end_val, t_sz);

                    int reg_off = zc_alloc_temp(c);
                    ir_emit_sub(c, reg_off, gp_val, gp_start);

                    int t4_val = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t4_val, core_pad_mask);
                    int is_odd = zc_alloc_temp(c);
                    ir_emit_and(c, is_odd, reg_off, t4_val);

                    int gp_aligned = zc_alloc_temp(c);
                    ir_emit_add(c, gp_aligned, gp_val, is_odd);

                    /* Check if gp_aligned + 8 <= gp_end_val */
                    int step8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, step8, step_bytes);
                    int gp_next = zc_alloc_temp(c);
                    ir_emit_add(c, gp_next, gp_aligned, step8);

                    int cond = zc_alloc_temp(c);
                    ir_emit_cmp(c, gp_next, gp_end_val);
                    ir_emit_cond_set(c, cond, CC_LE);
                    ir_emit_je(c, cond, ovf_label);

                    /* In register save area */
                    if (scalar.floating) {
                        ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)gp_aligned);
                    } else {
                        ir_emit_load64(c, result_temp, gp_aligned, 0);
                    }
                    ir_emit_store_32(c, gp_next, addr_gp);
                    ir_emit_jmp(c, end_label);

                    /* In overflow (stack) area */
                    ir_emit_label(c, ovf_label);
                    ir_emit_store_32(c, gp_end_val, addr_gp);
                    int ovf_val = zc_alloc_temp(c);
                    ir_emit_deref(c, ovf_val, addr_ovf);

                    /* Align ovf up to 8 */
                    int ot7 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, ot7, stack_align_bytes - 1);
                    int ot_add = zc_alloc_temp(c);
                    ir_emit_add(c, ot_add, ovf_val, ot7);
                    int ot_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, ot_mask, -stack_align_bytes);
                    int ovf_aligned = zc_alloc_temp(c);
                    ir_emit_and(c, ovf_aligned, ot_add, ot_mask);

                    if (scalar.floating) {
                        ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)ovf_aligned);
                    } else {
                        ir_emit_load64(c, result_temp, ovf_aligned, 0);
                    }
                    int ostep8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, ostep8, step_bytes);
                    int new_ovf = zc_alloc_temp(c);
                    ir_emit_add(c, new_ovf, ovf_aligned, ostep8);
                    ir_emit_store_32(c, new_ovf, addr_ovf);

                    ir_emit_label(c, end_label);
                } else {
                    /* 4-byte scalar (int, pointer, float) */
                    int gp_val = zc_alloc_temp(c);
                    ir_emit_deref(c, gp_val, addr_gp);
                    int gp_end_val = zc_alloc_temp(c);
                    ir_emit_deref(c, gp_end_val, addr_gp_end);

                    int step4 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, step4, 4);
                    int gp_next = zc_alloc_temp(c);
                    ir_emit_add(c, gp_next, gp_val, step4);

                    int cond = zc_alloc_temp(c);
                    ir_emit_cmp(c, gp_next, gp_end_val);
                    ir_emit_cond_set(c, cond, CC_LE);
                    ir_emit_je(c, cond, ovf_label);

                    /* Load from gp */
                    if (is_fp) {
                        ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)gp_val);
                    } else if (is_half32) {
                        ir_emit_load_16(c, result_temp, gp_val);
                    } else {
                        ir_emit_deref(c, result_temp, gp_val);
                    }
                    ir_emit_store_32(c, gp_next, addr_gp);
                    ir_emit_jmp(c, end_label);

                    /* Load from ovf */
                    ir_emit_label(c, ovf_label);
                    ir_emit_store_32(c, gp_end_val, addr_gp);
                    int ovf_val = zc_alloc_temp(c);
                    ir_emit_deref(c, ovf_val, addr_ovf);
                    if (is_fp) {
                        ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)ovf_val);
                    } else if (is_half32) {
                        ir_emit_load_16(c, result_temp, ovf_val);
                    } else {
                        ir_emit_deref(c, result_temp, ovf_val);
                    }
                    int ostep4 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, ostep4, 4);
                    int new_ovf = zc_alloc_temp(c);
                    ir_emit_add(c, new_ovf, ovf_val, ostep4);
                    ir_emit_store_32(c, new_ovf, addr_ovf);

                    ir_emit_label(c, end_label);
                }
            }
            c->expr.is_float = is_fp ? 1 : 0;
            c->expr.is_64 = (scalar.words == 2 && !scalar.floating && !is_vec8) ? 1 : 0;
            c->expr.is_128 = (t_t && t_t->kind == TYPE_KIND_INT128) ? 1 : 0;
            return result_temp;
        }
        /* x86-64 System V / AAPCS64: va_arg(ap, _Float16) reads the FP
         * stream - the argument arrived in an FP register (gcc ABI) and was
         * spilled into the FP save area; the 2-byte load picks the
         * binary16 bits out of the slot the stream points at. In the
         * glibc-layout shadow this is one FP slot, i.e. fp_offset
         * advances by 16 there. */
        ZeroCCFunction *cur_fn_va = zero_cc_get_current_fn(c);
        bool is_half_va = t_t && t_t->is_half && type_size(t_t) == 2 &&
                          (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64) &&
                          !c->is_win64_abi &&
                          !(cur_fn_va && cur_fn_va->is_ms_abi);
        /* __bf16 travels in the FP stream exactly like _Float16. */
        bool is_bf16_va = t_t && t_t->is_bf16 && type_size(t_t) == 2 &&
                          (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64) &&
                          !c->is_win64_abi &&
                          !(cur_fn_va && cur_fn_va->is_ms_abi);
        /* _Decimal32 travels in the FP stream like float, but the
         * value is the raw BID pattern in the slot's low 32 bits —
         * a 4-byte integer load, not a widening float load. */
        bool is_dec32_va = t_t && t_t->is_decimal && t_t->dec_width == 32 &&
                           zc_dec_active(c) && !c->is_win64_abi &&
                           !(cur_fn_va && cur_fn_va->is_ms_abi);
        bool sysv_vec8 = is_vec8 && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                         !(cur_fn_va && cur_fn_va->is_ms_abi);
        bool vec8_stack = sysv_vec8 && zc_sysv_vec8_in_memory(t_t);
        bool use_fp_stream = (is_fp || is_half_va || is_bf16_va || is_dec32_va ||
                              (sysv_vec8 && !vec8_stack)) && !zc_target_traits(c)->vararg_floats_in_gpr;

        int result_temp = zc_alloc_temp(c);
        int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (ap_addr != TEMP_NONE) {
            int32_t ptr_field = use_fp_stream ? 16 : 0;    /* va_list member offset of the stream ptr */
            int32_t end_field = use_fp_stream ? 24 : 8;   /* ...and of its end sentinel */
            uint16_t ovf_label = c->ir.next_label++;
            uint16_t end_label = c->ir.next_label++;

            int addr_ptr_field = ap_addr;
            if (ptr_field != 0) {
                int off_pf = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_pf, ptr_field);
                addr_ptr_field = zc_alloc_temp(c);
                ir_emit_add(c, addr_ptr_field, ap_addr, off_pf);
            }
            int off_ef = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_ef, end_field);
            int addr_end_field = zc_alloc_temp(c);
            ir_emit_add(c, addr_end_field, ap_addr, off_ef);

            int off_ovf = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_ovf, 32);
            int addr_ovf_field = zc_alloc_temp(c);
            ir_emit_add(c, addr_ovf_field, ap_addr, off_ovf);

            size_t struct_sz = (t_t && (t_t->kind == TYPE_KIND_STRUCT || t_t->kind == TYPE_KIND_UNION)) ? type_size(t_t) : 0;
            /* Sprint 527: LD-member aggregate is MEMORY class at any
             * size (SysV x87 rule) - overflow area, not chunk pair. */
            bool struct_ld_mem = false;
            if (struct_sz > 0 && struct_sz <= 16 && c->tgt.isa == ISA_X86_64 &&
                t_t && t_t->details.record.tag) {
                const ZeroCCType *lst = zero_cc_find_struct(c, t_t->details.record.tag);
                struct_ld_mem = zc_abi_x87_record_arg(c, lst);
            }
            bool is_struct_hidden = (!is_fp && (struct_sz > 16 || struct_ld_mem));
            /* Sprint 765: va_arg(ap, __int128) on 64-bit targets is
             * two GP chunks like a 16-byte struct; the generic path
             * read only the low chunk. */
            bool is_i128_va64 = t_t && t_t->kind == TYPE_KIND_INT128;
            bool is_struct2 = (!is_fp && struct_sz > 8 && struct_sz <= 16 && !struct_ld_mem) ||
                              is_i128_va64;
            if (is_struct_hidden) {
                if (zc_target_traits(c)->pass_large_struct_by_value_on_stack) {
                    /* Sprint 158 (System V): a >16B variadic struct
                     * argument lives in the OVERFLOW (stack) area as its
                     * value - never in the register streams. va_arg
                     * returns the slot ADDRESS (address-form; the consumer
                     * copies the value from it, see
                     * ast_expr_is_struct_addr) and advances the overflow
                     * pointer by ceil(size/8). The pre-158 hidden-pointer
                     * convention was zerocc-internal (psABI ISAs still use
                     * it). c-torture stdarg-3 / pr92904. */
                    int ho = zc_alloc_temp(c);
                    ir_emit_deref(c, ho, addr_ovf_field);
                    /* Sprint 527: overflow object keeps type alignment. */
                    ZcGroupLayout group = zc_group_layout(struct_sz, t_t ? type_align(t_t) : 0, 8);
                    if (group.slot_align_bytes > group.unit_bytes) {
                        int am1 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, am1, (int32_t)group.slot_align_bytes - 1);
                        int ha = zc_alloc_temp(c);
                        ir_emit_add(c, ha, ho, am1);
                        int mk = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, mk, -(int32_t)group.slot_align_bytes);
                        int ho_a = zc_alloc_temp(c);
                        ir_emit_and(c, ho_a, ha, mk);
                        ho = ho_a;
                    }
                    ir_emit_mov_reg(c, (uint32_t)result_temp, (uint32_t)ho);
                    int inc = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, inc, (int32_t)(group.units * group.unit_bytes));
                    int ho2 = zc_alloc_temp(c);
                    ir_emit_add(c, ho2, ho, inc);
                    ir_emit_store_64(c, (uint32_t)ho2, (uint32_t)addr_ovf_field);
                    /* Sprint 527: LD members in the overflow object are
                     * true 80-bit slots; copy to a frame buffer and
                     * convert inbound (never in place: a va_copy could
                     * re-read the slot). */
                    {
                        const ZeroCCType *st = (t_t && t_t->details.record.tag)
                            ? zero_cc_find_struct(c, t_t->details.record.tag) : NULL;
                        if (st && !c->is_win64_abi && zc_type_has_ld_member(st)) {
                            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                            c->loc.stack_frame += (int32_t)((struct_sz + 15) & ~(size_t)15);
                            int buf_t = zc_alloc_temp(c);
                            ir_emit_lea(c, buf_t, BE(c)->fp_reg, -c->loc.stack_frame);
                            zc_emit_mem_copy(c, ho, buf_t, struct_sz);
                            zc_convert_ld_members(c, buf_t, st, false);
                            ir_emit_mov_reg(c, (uint32_t)result_temp, (uint32_t)buf_t);
                        }
                    }
                    c->expr.is_float = 0;
                    return result_temp;
                }
                /* psABI (>16B struct va_arg): the caller passed ONE hidden
                 * pointer slot - read it like a pointer; the result is
                 * the address of the caller's copy. */
                int hp = zc_alloc_temp(c);
                ir_emit_deref(c, hp, addr_ptr_field);    /* fresh stream ptr */
                int he = zc_alloc_temp(c);
                ir_emit_deref(c, he, addr_end_field);    /* fresh end sentinel */
                int hd = zc_alloc_temp(c);
                ir_emit_sub(c, hd, hp, he);
                uint16_t ho_lbl = c->ir.next_label++;
                uint16_t ha_lbl = c->ir.next_label++;
                ir_emit_je(c, (uint32_t)hd, ho_lbl);
                /* hp = ap[0] = the ADDRESS of the save slot; the slot
                 * holds the hidden POINTER to the caller's copy. The
                 * va_arg value for a >16B struct is that hidden pointer
                 * (an address the consumers copy from; see
                 * ast_expr_is_struct_addr) - one dereference of the slot. */
                ir_emit_deref(c, result_temp, hp);
                int hn8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, hn8, -8);
                int hp2 = zc_alloc_temp(c);
                ir_emit_add(c, hp2, hp, hn8);
                ir_emit_store_64(c, hp2, addr_ptr_field);
                ir_emit_jmp(c, ha_lbl);
                ir_emit_label(c, ho_lbl);
                int ho = zc_alloc_temp(c);
                ir_emit_deref(c, ho, addr_ovf_field);
                ir_emit_deref(c, result_temp, ho);
                int hp8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, hp8, 8);
                int ho2 = zc_alloc_temp(c);
                ir_emit_add(c, ho2, ho, hp8);
                ir_emit_store_64(c, ho2, addr_ovf_field);
                ir_emit_label(c, ha_lbl);
            } else if (is_struct2) {
                int i128_hi_temp = TEMP_NONE;
                /* 16B (or 9-16B) struct va_arg: two 8-byte chunks, but
                 * each chunk needs its OWN GP-exhaustion check - the
                 * chunks can straddle the register-stack boundary (the
                 * last register chunk and the first stack chunk, e.g.
                 * 4 x 16B structs passed variadically: chunks 0-4 in
                 * registers, chunks 5-7 on the caller's stack). */
                for (int ch = 0; ch < 2; ch++) {
                    /* Sprint 158 (x86-64): each 8-byte unit rides its OWN
                     * class stream - a unit holding an FP member is read
                     * from the SSE save slots (ap+16/ap+24), the rest from
                     * the GP slots (ap+0/ap+8) - mirroring the caller's
                     * per-unit chunk placement (c-torture stdarg-3 f6: S2
                     * = {double, long}). */
                    bool ch_fp = zc_abi_unit_is_fp(c, t_t, ch);
                    int c_pf = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, c_pf, ch_fp ? 16 : 0);
                    int c_ptr_field = zc_alloc_temp(c);
                    ir_emit_add(c, c_ptr_field, ap_addr, c_pf);
                    int c_ef = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, c_ef, ch_fp ? 24 : 8);
                    int c_end_field = zc_alloc_temp(c);
                    ir_emit_add(c, c_end_field, ap_addr, c_ef);
                    int cp = zc_alloc_temp(c);
                    ir_emit_deref(c, cp, c_ptr_field);       /* fresh stream ptr */
                    int ce = zc_alloc_temp(c);
                    ir_emit_deref(c, ce, c_end_field);       /* fresh end sentinel */
                    int cd = zc_alloc_temp(c);
                    ir_emit_sub(c, cd, cp, ce);
                    uint16_t o_lbl = c->ir.next_label++;
                    uint16_t a_lbl = c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)cd, o_lbl);
                    int dst = (ch == 0) ? result_temp
                                : (is_i128_va64 ? zc_alloc_temp(c) : VREG_2);
                    if (is_i128_va64 && ch == 1) i128_hi_temp = dst;
                    ir_emit_deref(c, dst, cp);
                    int n8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, n8, -8);
                    int cp2 = zc_alloc_temp(c);
                    ir_emit_add(c, cp2, cp, n8);
                    ir_emit_store_64(c, cp2, c_ptr_field);
                    ir_emit_jmp(c, a_lbl);
                    ir_emit_label(c, o_lbl);
                    int co = zc_alloc_temp(c);
                    ir_emit_deref(c, co, addr_ovf_field);
                    ir_emit_deref(c, dst, co);
                    int p8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, p8, 8);
                    int co2 = zc_alloc_temp(c);
                    ir_emit_add(c, co2, co, p8);
                    ir_emit_store_64(c, co2, addr_ovf_field);
                    ir_emit_label(c, a_lbl);
                }
                if (is_i128_va64 && i128_hi_temp != TEMP_NONE) {
                    /* Consumer expects a GPR128 pair temp, not the
                     * struct convention (chunk1 in VREG_2). */
                    int pair = zc_alloc_temp(c);
                    ir_emit_mk128(c, pair, result_temp, i128_hi_temp);
                    result_temp = pair;
                }
            } else {
            int t_ptr = zc_alloc_temp(c);
            ir_emit_deref(c, t_ptr, addr_ptr_field);
            int t_end = zc_alloc_temp(c);
            ir_emit_deref(c, t_end, addr_end_field);
            int t_diff = zc_alloc_temp(c);
            ir_emit_sub(c, t_diff, t_ptr, t_end);
            if (vec8_stack) ir_emit_jmp(c, ovf_label);
            else ir_emit_je(c, (uint32_t)t_diff, ovf_label);

            /* Save-area path. The save slots extend toward MORE
             * negative offsets (slot i at -(base + i*8)), so the
             * stream pointer DECREASES by 8 per argument; it is
             * exhausted when it reaches the end sentinel. */
            if (is_dec32_va) {
                ir_emit_load_32(c, (uint32_t)result_temp, (uint32_t)t_ptr);
                int t_neg8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_neg8, -8);
                int t_ptr2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ptr2, t_ptr, t_neg8);
                ir_emit_store_64(c, t_ptr2, addr_ptr_field);
            } else if (is_fp) {
                if (t_t->kind == TYPE_KIND_FLOAT) ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)t_ptr);
                else ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)t_ptr);
                int t_neg8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_neg8, -8);
                int t_ptr2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ptr2, t_ptr, t_neg8);
                ir_emit_store_64(c, t_ptr2, addr_ptr_field);
            } else if (is_half_va || is_bf16_va) {
                /* _Float16: 2-byte load of the binary16 bits from the
                 * FP save slot; the stream advances one slot, exactly
                 * as for double. */
                ir_emit_load_16(c, result_temp, t_ptr);
                int t_neg8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_neg8, -8);
                int t_ptr2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ptr2, t_ptr, t_neg8);
                ir_emit_store_64(c, t_ptr2, addr_ptr_field);
            } else {
                if (sysv_vec8) ir_emit_mov_reg(c, result_temp, t_ptr);
                else ir_emit_deref(c, result_temp, t_ptr);
                int t_neg8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_neg8, -8);
                int t_ptr2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ptr2, t_ptr, t_neg8);
                ir_emit_store_64(c, t_ptr2, addr_ptr_field);
            }
            ir_emit_jmp(c, end_label);

            /* Stack-overflow path: the caller's stack args sit at
             * fp+16, fp+24, ... - the pointer INCREASES by 8. */
            ir_emit_label(c, ovf_label);
            int t_ovf = zc_alloc_temp(c);
            ir_emit_deref(c, t_ovf, addr_ovf_field);
            if (is_dec32_va) {
                ir_emit_load_32(c, (uint32_t)result_temp, (uint32_t)t_ovf);
                int t_pos8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_pos8, 8);
                int t_ovf2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ovf2, t_ovf, t_pos8);
                ir_emit_store_64(c, t_ovf2, addr_ovf_field);
            } else if (is_fp) {
                if (t_t->kind == TYPE_KIND_FLOAT) ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)t_ovf);
                else ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)t_ovf);
                int t_pos8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_pos8, 8);
                int t_ovf2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ovf2, t_ovf, t_pos8);
                ir_emit_store_64(c, t_ovf2, addr_ovf_field);
            } else if (is_half_va || is_bf16_va) {
                /* _Float16 from the overflow area: the caller pushed an
                 * 8-byte stack slot whose low 2 bytes hold the bits. */
                ir_emit_load_16(c, result_temp, t_ovf);
                int t_pos8 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, t_pos8, 8);
                int t_ovf2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ovf2, t_ovf, t_pos8);
                ir_emit_store_64(c, t_ovf2, addr_ovf_field);
            } else {
                if (sysv_vec8) ir_emit_mov_reg(c, result_temp, t_ovf);
                else ir_emit_deref(c, result_temp, t_ovf);
                int t_pos8 = zc_alloc_temp(c);
                int ovf_step = zc_target_slot_size(c);
                ir_emit_mov_imm(c, t_pos8, ovf_step);
                int t_ovf2 = zc_alloc_temp(c);
                ir_emit_add(c, t_ovf2, t_ovf, t_pos8);
                ir_emit_store_64(c, t_ovf2, addr_ovf_field);
            }
            ir_emit_label(c, end_label);
            }

            /* Narrow/widen integer targets to their true C width
             * (values arrived int-promoted / zero-extended). _Float16
             * is exempt: the result is a binary16 bit pattern, not a
             * signed/unsigned integer (load_16 already zero-extends). */
            if (!is_fp && !is_half_va && !is_bf16_va && t_t) {
                size_t tsz = type_size(t_t);
                bool tu = (t_t->modifiers & TYPE_MOD_UNSIGNED) != 0;
                if (tsz == 4) { if (tu) ir_emit_zext(c, result_temp, 4); else ir_emit_sext(c, result_temp, 4); }
                else if (tsz == 2) { if (tu) ir_emit_zext(c, result_temp, 2); else ir_emit_sext(c, result_temp, 2); }
                else if (tsz == 1) { if (tu) ir_emit_zext(c, result_temp, 1); else ir_emit_sext(c, result_temp, 1); }
            }
            /* _Decimal32's result is a BID pattern in an integer temp,
             * not an FP value (its kind is FLOAT, so is_fp is set). */
            c->expr.is_float = is_fp && !is_dec32_va;
            c->expr.is_128 = (t_t && t_t->kind == TYPE_KIND_INT128) ? 1 : 0;
            c->expr.is_64 = 0;
        } else {
            /* No identifiable va_list - legacy single-pointer
             * behaviour (dereference and bump) as a fallback. */
            int ap_temp = lower_expr(c, arena, node->left);
            ir_emit_deref(c, result_temp, ap_temp);
            int eight_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, eight_temp, 8);
            int new_ap_temp = zc_alloc_temp(c);
            ir_emit_add(c, new_ap_temp, ap_temp, eight_temp);
            c->expr.is_float = is_fp;
        }
        return result_temp;
}

bool zc_is_libc_va_list_fn(const char *name) {
    if (!name) return false;
    static const char *const fns[] = {
        "vprintf", "vfprintf", "vsprintf", "vsnprintf", "vdprintf", "vasprintf",
        "vscanf", "vfscanf", "vsscanf",
        "vwprintf", "vfwprintf", "vswprintf",
        "vwscanf", "vfwscanf", "vswscanf",
        "vsyslog", "verr", "verrx", "vwarn", "vwarnx", "verrc", "vwarnc",
        "__vprintf_chk", "__vfprintf_chk", "__vsprintf_chk", "__vsnprintf_chk",
        "__vdprintf_chk", "__vasprintf_chk", "__vsyslog_chk",
        "__isoc99_vscanf", "__isoc99_vfscanf", "__isoc99_vsscanf",
        "__isoc99_vwscanf", "__isoc99_vfwscanf", "__isoc99_vswscanf",
    };
    for (size_t i = 0; i < sizeof(fns) / sizeof(fns[0]); i++) {
        if (strcmp(name, fns[i]) == 0) return true;
    }
    return false;
}
