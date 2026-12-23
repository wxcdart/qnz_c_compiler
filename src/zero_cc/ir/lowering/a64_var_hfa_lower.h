/* ABI-specific IR for AArch64 HFAs and fixed FP pairs on AArch64/RV64. */
#ifndef ZERO_CC_IR_LOWERING_A64_VAR_HFA_LOWER_H
#define ZERO_CC_IR_LOWERING_A64_VAR_HFA_LOWER_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/rv64_f32_pair.h"
#include "zero_cc/isa/aarch64/aarch64_vararg_save.h"
#include "zero_cc/semantic/diagnostics.h"

/* Pack HFA lanes into the existing scalar V-register loads, or stage a
 * contiguous overflow object in the ordinary outgoing stack slots. */
static inline bool zc_a64_call_var_hfa(ZeroCCCompiler *c, int src, ZcA64VarHfa hfa,
                                int *fp_idx, int *fp_stream, int fp_limit,
                                int32_t *fp_off, uint8_t *fp_pos,
                                int *int_idx, int32_t *int_off, uint8_t *int_pos,
                                int *stack_count) {
    int total = *fp_idx + *int_idx;
    if (zc_a64_var_hfa_take_fp(hfa, fp_stream, fp_limit)) {
        if (total + (int)hfa.lanes >= IR_CALL_MAX_ARGS) return false;
        for (unsigned i = 0; i < hfa.lanes; ++i) {
            int addr = src, bits = zc_alloc_temp(c);
            if (i) {
                int offset = zc_alloc_temp(c);
                addr = zc_alloc_temp(c);
                ir_emit_mov_imm(c, offset, zc_a64_hfa_lane_offset(hfa, i));
                ir_emit_add(c, addr, src, offset);
            }
            if (hfa.lane_bytes == 16) {
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
                int32_t off = c->loc.stack_frame;
                int high_addr = zc_alloc_temp(c), eight = zc_alloc_temp(c);
                ir_emit_deref(c, bits, addr);
                ir_emit_store(c, bits, BE(c)->fp_reg, -off);
                ir_emit_mov_imm(c, eight, 8);
                ir_emit_add(c, high_addr, addr, eight);
                int high = zc_alloc_temp(c);
                ir_emit_deref(c, high, high_addr);
                ir_emit_store(c, high, BE(c)->fp_reg, -(off - 8));
                fp_off[*fp_idx] = off | (ZC_FPSLOT_V128 << 24);
                fp_pos[(*fp_idx)++] = 255;
                continue;
            }
            if (hfa.lane_bytes == 2) ir_emit_load_16(c, bits, addr);
            else if (hfa.lane_bytes == 4) ir_emit_load_32(c, bits, addr);
            else ir_emit_deref(c, bits, addr);
            c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
            ir_emit_store(c, bits, BE(c)->fp_reg, -c->loc.stack_frame);
            fp_off[*fp_idx] = c->loc.stack_frame;
            fp_pos[(*fp_idx)++] = 255;
        }
        return true;
    }
    *stack_count = zc_a64_var_hfa_stack_start(hfa, *stack_count);
    if (total + (int)hfa.stack_slots >= IR_CALL_MAX_ARGS ||
        *stack_count + (int)hfa.stack_slots > 255) return false;
    if (hfa.stack_alignment_slots > 1 && c->lowering.max_outgoing_align < 16)
        c->lowering.max_outgoing_align = 16;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + (int)(8 * hfa.stack_slots);
    int dest = zc_alloc_temp(c), zero = zc_alloc_temp(c);
    ir_emit_lea(c, dest, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_mov_imm(c, zero, 0);
    for (unsigned i = 0; i < hfa.stack_slots; ++i) {
        int32_t off = c->loc.stack_frame - (int32_t)(8 * i);
        ir_emit_store(c, zero, BE(c)->fp_reg, -off);
        int_off[*int_idx] = off;
        int_pos[(*int_idx)++] = (uint8_t)((*stack_count)++);
    }
    zc_emit_mem_copy(c, src, dest, zc_a64_hfa_object_bytes(hfa));
    return true;
}

/* Sprint 1022: RISC-V32 ilp32d two-FP-leaf struct argument in two
 * fa registers when both are free; otherwise the integer/by-ref
 * fallback in the ordinary path is already psABI-correct. */
static inline bool zc_rv32_fp_pair_ti(const TypeInfo *t, unsigned *elem_out,
                                      unsigned *lanes, unsigned depth) {
    if (!t || !depth) return false;
    if ((t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE) && !t->is_decimal &&
        (type_size(t) == 4 || type_size(t) == 8)) {
        if (!*elem_out) *elem_out = (unsigned)type_size(t);
        if ((unsigned)type_size(t) != *elem_out) return false;
        return ++*lanes <= 2;
    }
    if (t->kind != TYPE_KIND_STRUCT || t->details.record.is_vla_struct ||
        !t->details.record.fields) return false;
    unsigned initial = *lanes;
    for (size_t i = 0; i < t->details.record.field_count; ++i) {
        const struct StructField *f = &t->details.record.fields[i];
        if (f->is_bitfield || f->is_flexible ||
            !zc_rv32_fp_pair_ti(f->type, elem_out, lanes, depth - 1)) return false;
    }
    return *lanes > initial;
}
static inline int zc_rv32_call_fp_record(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                         ZeroCCASTNode *node, ZcHfaLayout layout,
                                         int *fp_idx, int *fp_stream,
                                       int fp_limit, int32_t *fp_off, uint8_t *fp_pos,
                                       int int_idx) {
    const TypeInfo *type = ast_node_get_typeinfo(c, node);
    unsigned elem = 4, lanes = 1;
    if (layout.lanes != 1) {
        elem = lanes = 0;
        if (!type || type->kind != TYPE_KIND_STRUCT ||
            !zc_rv32_fp_pair_ti(type, &elem, &lanes, 16) || lanes != 2 ||
            type_size(type) != elem * 2) return 0;
    }
    if (!zc_rv32_fp_record_fits(layout, *fp_stream, fp_limit)) return 0;
    if (*fp_idx + int_idx + (int)lanes >= IR_CALL_MAX_ARGS) {
        diag_report_error_at_token(c, "RV32 FP record exceeds call argument capacity");
        return -1;
    }
    int addr = TEMP_NONE;
    if (node->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, node->s.str);
        if (sym && sym->type.tag == TYPE_STRUCT) addr = zc_sym_addr(c, sym, 0);
    }
    if (addr == TEMP_NONE) {
        addr = lower_expr(c, arena, arg);
        /* Compound literal lowering fills its backing object but
         * returns only the first word; load the lanes from backing. */
        ZeroCCSym *backing = node->tag == NODE_COMPOUND_LIT
            ? lowering_local_sym(c, node, node->s.str) : NULL;
        if (backing) addr = zc_sym_addr(c, backing, 0);
        else if (!ast_expr_is_struct_addr(c, arena, arg)) addr = zc_spill_word_addr(c, addr);
    }
    for (unsigned i = 0; i < lanes; ++i) {
        int lane = i ? zc_a32_hfa_lane_addr(c, addr, i, elem) : addr;
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        int32_t slot = c->loc.stack_frame;
        if (elem == 4) {
            int bits = zc_alloc_temp(c);
            ir_emit_load_32(c, bits, lane);
            ir_emit_store(c, bits, BE(c)->fp_reg, -slot);
            fp_off[*fp_idx] = slot | (ZC_FPSLOT_F32 << 24);
        } else {
            int val = zc_alloc_temp(c);
            ir_emit_vloadsd(c, (uint32_t)val, (uint32_t)lane);
            ir_emit_fstore(c, (uint32_t)val, TEMP_NONE, -slot);
            fp_off[*fp_idx] = slot | (ZC_FPSLOT_F64 << 24);
        }
        fp_pos[(*fp_idx)++] = 255;
    }
    *fp_stream += (int)lanes;
    return 1;
}

/* 0: not an HFA argument, 1: lowered, -1: diagnosed. */
static inline int zc_try_call_fp_record(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                     ZeroCCASTNode *node, ZcHfaLayout layout,
                                     int *fp_idx, int *fp_stream, int fp_limit,
                                     int32_t *fp_off, uint8_t *fp_pos, int *int_idx,
                                     int32_t *int_off, uint8_t *int_pos, int *stack_count) {
    if (layout.route == ZC_HFA_RV32)
        return zc_rv32_call_fp_record(c, arena, arg, node, layout, fp_idx, fp_stream,
                                      fp_limit, fp_off, fp_pos, *int_idx);
    if (layout.route == ZC_HFA_RV64)
        return zc_rv64_call_f32_pair(c, arena, arg, layout, fp_idx, fp_stream, fp_limit,
                                    fp_off, fp_pos, *int_idx);
    if (layout.route != ZC_HFA_A64) return 0;
    ZcA64VarHfa hfa = zc_hfa_a64_placement(layout);
    int src = TEMP_NONE;
    if (node->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, node->s.str);
        if (sym) src = zc_sym_addr(c, sym, 0);
    }
    if (src == TEMP_NONE) {
        int val = lower_expr(c, arena, arg);
        if (ast_expr_is_struct_addr(c, arena, arg)) src = val;
        else {
            unsigned bytes = zc_a64_hfa_object_bytes(hfa);
            c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + (int32_t)(8 * hfa.stack_slots);
            int32_t off = c->loc.stack_frame;
            src = zc_alloc_temp(c);
            ir_emit_lea(c, src, BE(c)->fp_reg, -off);
            if (bytes > 8) ir_emit_store(c, VREG_2, BE(c)->fp_reg, -(off - 8));
            ir_emit_store(c, val, BE(c)->fp_reg, -off);
        }
    }
    if (!zc_a64_call_var_hfa(c, src, hfa, fp_idx, fp_stream, fp_limit, fp_off, fp_pos,
                             int_idx, int_off, int_pos, stack_count)) {
        diag_report_error_at_token(c, "AArch64 HFA exceeds call argument capacity");
        return -1;
    }
    return 1;
}

typedef struct {
    struct { int32_t src, dst; unsigned size; } copies[ZERO_CC_MAX_PARAMS];
    unsigned count;
    /* Sprint 985: _Complex long double params arrive as binary128
     * q lanes; convert to internal double payloads after saves. */
    int32_t quad_off[ZERO_CC_MAX_PARAMS];
    unsigned quad_count;
} ZcA64IncomingHfas;

static inline bool zc_a64_hfa_named_cursor(ZeroCCCompiler *c, ZcHfaLayout layout, int *fp_idx, int *stack_idx) {
    if (layout.route != ZC_HFA_A64) return false;
    ZcA64VarHfa hfa = zc_hfa_a64_placement(layout);
    if (!zc_a64_var_hfa_take_fp(hfa, fp_idx, BE(c)->conv->fp_arg_reg_count))
        *stack_idx = zc_a64_var_hfa_stack_start(hfa, *stack_idx) + (int)hfa.stack_slots;
    return true;
}

static inline bool zc_fp_record_save_named(ZeroCCCompiler *c, ZcHfaLayout layout, const ZeroCCSym *sym,
                                        ZcA64IncomingHfas *pending, int *fp_idx, int *stack_idx) {
    if (layout.route == ZC_HFA_RV32) {
        /* RV32 named FP records keep integer placement when not
         * enough fa registers remain. */
        if (!zc_rv32_fp_record_fits(layout, *fp_idx, BE(c)->conv->fp_arg_reg_count)) return false;
        for (unsigned i = 0; i < layout.lanes; ++i)
            ir_emit_param_save_fp(c, (*fp_idx)++,
                                  sym->stack_offset - (int)(i * layout.lane_bytes),
                                  layout.lane_bytes == 4);
        return true;
    }
    if (layout.route == ZC_HFA_RV64) {
        if (*fp_idx + (int)layout.lanes > BE(c)->conv->fp_arg_reg_count) return false;
        for (unsigned i = 0; i < layout.lanes; ++i)
            ir_emit_param_save_fp(c, (*fp_idx)++, sym->stack_offset - (int)(i * layout.lane_bytes), 1);
        return true;
    }
    if (layout.route != ZC_HFA_A64) return false;
    ZcA64VarHfa hfa = zc_hfa_a64_placement(layout);
    if (hfa.lane_bytes == 16 && zero_cc_type_is_complex(&sym->type) &&
        pending->quad_count < ZERO_CC_MAX_PARAMS)
        pending->quad_off[pending->quad_count++] = sym->stack_offset;
    int first = *fp_idx;
    if (zc_a64_var_hfa_take_fp(hfa, fp_idx, BE(c)->conv->fp_arg_reg_count)) {
        int mode = hfa.lane_bytes == 16 ? 2 : hfa.lane_bytes == 2 ? 5 : hfa.lane_bytes == 4;
        for (unsigned i = 0; i < hfa.lanes; ++i) {
            int lane_off = (int)zc_a64_hfa_lane_offset(hfa, i);
            ir_emit_param_save_fp(c, first + (int)i, sym->stack_offset - lane_off, mode);
        }
    } else {
        *stack_idx = zc_a64_var_hfa_stack_start(hfa, *stack_idx);
        unsigned n = pending->count++;
        pending->copies[n].src = zc_target_caller_arg_offset(c) + 8 * *stack_idx;
        pending->copies[n].dst = -sym->stack_offset;
        pending->copies[n].size = zc_a64_hfa_object_bytes(hfa);
        *stack_idx += (int)hfa.stack_slots;
    }
    return true;
}

/* Deferred until the prologue has saved all incoming argument registers. */
static inline void zc_a64_hfa_reload_named(ZeroCCCompiler *c, const ZcA64IncomingHfas *pending) {
    for (unsigned i = 0; i < pending->count; ++i) {
        int src = zc_alloc_temp(c), dst = zc_alloc_temp(c);
        ir_emit_lea(c, src, BE(c)->fp_reg, pending->copies[i].src);
        ir_emit_lea(c, dst, BE(c)->fp_reg, pending->copies[i].dst);
        zc_emit_mem_copy(c, src, dst, pending->copies[i].size);
    }
    for (unsigned i = 0; i < pending->quad_count; ++i) {
        int32_t off = pending->quad_off[i];
        /* Conversion scratch slots grow from stack_frame; keep them
         * clear of the parameter object being converted. */
        if (c->loc.stack_frame < off + 32) c->loc.stack_frame = off + 32;
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
        int rv = zc_cx_quad_to_double(c, addr);
        int o16 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16, 16);
        int addr2 = zc_alloc_temp(c);
        ir_emit_add(c, addr2, addr, o16);
        int iv = zc_cx_quad_to_double(c, addr2);
        ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)rv);
        ir_emit_vstoresd(c, (uint32_t)addr2, (uint32_t)iv);
        int z0 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z0, 0);
        ir_emit_store(c, z0, BE(c)->fp_reg, -(off - 8));
        ir_emit_store(c, z0, BE(c)->fp_reg, -(off - 24));
    }
}

/* Keep the ordinary one- or two-word record form inside lowering.
 * Only the ABI boundary places the two lanes in FP registers. */
static inline int zc_read_fp_pair(ZeroCCCompiler *c, ZcHfaLayout layout) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    int bytes = 2 * (int)layout.lane_bytes;
    int32_t off = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + bytes;
    int a = zc_alloc_temp(c);
    ir_emit_lea(c, a, BE(c)->fp_reg, -off);
    int b = zc_a32_hfa_lane_addr(c, a, 1, layout.lane_bytes);
    if (layout.lane_bytes == 8) {
        ir_emit_vstoresd(c, (uint32_t)a, VREG_F0);
        ir_emit_vstoresd(c, (uint32_t)b, VREG_F1);
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -off);
        ir_emit_load(c, VREG_2, BE(c)->fp_reg, -off + 8);
        c->expr.is_float = 0;
        return VREG_0;
    }
    int result = zc_alloc_temp(c);
    ir_emit_vstoress_raw(c, (uint32_t)a, VREG_F0);
    ir_emit_vstoress_raw(c, (uint32_t)b, VREG_F1);
    ir_emit_deref(c, result, a);
    c->expr.is_float = 0;
    return result;
}

static inline bool zc_return_fp_pair(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                     ASTRef ref, ZcHfaLayout layout) {
    if (!layout.lanes) return false;
    int v = lower_expr(c, arena, ref);
    if (!ast_expr_is_struct_addr(c, arena, ref)) {
        if (layout.lane_bytes == 4) v = zc_spill_word_addr(c, v);
        else {
            int32_t off = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
            ir_emit_store(c, v, BE(c)->fp_reg, -off);
            ir_emit_store(c, VREG_2, BE(c)->fp_reg, -off + 8);
            v = zc_alloc_temp(c);
            ir_emit_lea(c, v, BE(c)->fp_reg, -off);
        }
    }
    int other = zc_a32_hfa_lane_addr(c, v, 1, layout.lane_bytes);
    if (layout.lane_bytes == 8) {
        ir_emit_vloadsd(c, VREG_F0, (uint32_t)v);
        ir_emit_vloadsd(c, VREG_F1, (uint32_t)other);
    } else {
        ir_emit_vloadss_raw(c, VREG_F0, (uint32_t)v);
        ir_emit_vloadss_raw(c, VREG_F1, (uint32_t)other);
    }
    c->expr.is_float = 0;
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

/* The save area grows down in 8-byte slots. The caller's stack grows
 * up through packed objects. Select the entire source before consuming it. */
static inline int zc_va_a64_add(ZeroCCCompiler *c, int base, int offset) {
    if (offset == 0) return base;
    int displacement = zc_alloc_temp(c), result = zc_alloc_temp(c);
    ir_emit_mov_imm(c, displacement, offset);
    ir_emit_add(c, result, base, displacement);
    return result;
}

static inline int zc_va_a64_hfa(ZeroCCCompiler *c, int ap, ZcA64VarHfa hfa,
                                bool convert_complex_quad) {
    if (ap == TEMP_NONE) return TEMP_NONE;
    int fp = zc_va_a64_add(c, ap, 16), end = zc_va_a64_add(c, ap, 24);
    int ovf = zc_va_a64_add(c, ap, 32);
    int cur = zc_alloc_temp(c), limit = zc_alloc_temp(c);
    ir_emit_deref(c, cur, fp);
    ir_emit_deref(c, limit, end);
    int next = zc_va_a64_add(c, cur, -(int)(8 * hfa.lanes));
    int fits = zc_alloc_temp(c);
    uint16_t stack_label = c->ir.next_label++, end_label = c->ir.next_label++;
    int frame_bytes = (int)(hfa.stack_slots * 8);
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + ((frame_bytes + 15) & ~15);
    int result = zc_alloc_temp(c);
    ir_emit_lea(c, result, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_cmp(c, next, limit);
    ir_emit_cond_set(c, fits, CC_GE);
    ir_emit_je(c, fits, stack_label);
    int bank = cur, stride = 8;
    if (hfa.lane_bytes == ZC_A64_VA_Q_SLOT_BYTES) {
        /* Remaining low-bank slots measure from cur down to limit.
         * The Q bank is immediately below limit, in register order. */
        int remaining = zc_alloc_temp(c), q_pos = zc_alloc_temp(c);
        ir_emit_sub(c, remaining, cur, limit);
        ir_emit_add(c, q_pos, cur, remaining);
        bank = zc_va_a64_add(c, q_pos, -ZC_A64_VA_Q_SAVE_BYTES - ZC_A64_VA_Q_SLOT_BYTES);
        stride = ZC_A64_VA_Q_SLOT_BYTES;
    }
    for (unsigned i = 0; i < hfa.lanes; ++i) {
        int src = zc_va_a64_add(c, bank, -(int)i * stride);
        int dst = zc_va_a64_add(c, result, (int)zc_a64_hfa_lane_offset(hfa, i));
        int bits = zc_alloc_temp(c);
        if (hfa.lane_bytes == ZC_A64_VA_Q_SLOT_BYTES) {
            int hi_src = zc_va_a64_add(c, src, 8), hi_dst = zc_va_a64_add(c, dst, 8);
            ir_emit_deref(c, bits, src);
            ir_emit_store_64(c, bits, dst);
            int high = zc_alloc_temp(c);
            ir_emit_deref(c, high, hi_src);
            ir_emit_store_64(c, high, hi_dst);
        } else if (hfa.lane_bytes == 2) {
            ir_emit_load_16(c, bits, src);
            ir_emit_store_16(c, bits, dst);
        } else if (hfa.lane_bytes == 4) {
            ir_emit_load_32(c, bits, src);
            ir_emit_store_32(c, bits, dst);
        } else {
            ir_emit_deref(c, bits, src);
            ir_emit_store_64(c, bits, dst);
        }
    }
    ir_emit_store_64(c, next, fp);
    ir_emit_jmp(c, end_label);
    ir_emit_label(c, stack_label);
    ir_emit_store_64(c, limit, fp);
    int stk = zc_alloc_temp(c);
    ir_emit_deref(c, stk, ovf);
    if (hfa.stack_alignment_slots > 1) {
        int mask = zc_alloc_temp(c), aligned = zc_alloc_temp(c);
        int padded = zc_va_a64_add(c, stk, 15);
        ir_emit_mov_imm(c, mask, -16);
        ir_emit_and(c, aligned, padded, mask);
        stk = aligned;
    }
    zc_emit_mem_copy(c, stk, result, zc_a64_hfa_object_bytes(hfa));
    int stk_next = zc_va_a64_add(c, stk, frame_bytes);
    ir_emit_store_64(c, stk_next, ovf);
    ir_emit_label(c, end_label);
    if (convert_complex_quad) {
        /* Only top-level _Complex long double needs the internal double
         * payloads. Ordinary HFAs retain their binary128 object bytes. */
        int rv = zc_cx_quad_to_double(c, result);
        int o16 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16, 16);
        int result2 = zc_alloc_temp(c);
        ir_emit_add(c, result2, result, o16);
        int iv = zc_cx_quad_to_double(c, result2);
        ir_emit_vstoresd(c, (uint32_t)result, (uint32_t)rv);
        ir_emit_vstoresd(c, (uint32_t)result2, (uint32_t)iv);
        int z0 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z0, 0);
        int o8 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o8, 8);
        int r3 = zc_alloc_temp(c);
        ir_emit_add(c, r3, result, o8);
        ir_emit_store_64(c, z0, r3);
        int o24 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o24, 24);
        int r4 = zc_alloc_temp(c);
        ir_emit_add(c, r4, result, o24);
        ir_emit_store_64(c, z0, r4);
    }
    return result;
}

static inline bool zc_a64_try_va_hfa(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                                    const TypeInfo *type, ZcHfaLayout layout, int *out) {
    if (layout.route != ZC_HFA_A64) return false;
    ZcA64VarHfa hfa = zc_hfa_a64_placement(layout);
    int ap = zero_cc_lower_lvalue_addr(c, arena, node->left);
    c->expr.is_float = 0;
    bool convert_complex_quad = type->kind == TYPE_KIND_COMPLEX && hfa.lane_bytes == 16;
    *out = zc_va_a64_hfa(c, ap, hfa, convert_complex_quad);
    return true;
}

#endif
