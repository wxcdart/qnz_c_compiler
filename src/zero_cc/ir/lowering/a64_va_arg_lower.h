#ifndef ZERO_CC_IR_LOWERING_A64_VA_ARG_LOWER_H
#define ZERO_CC_IR_LOWERING_A64_VA_ARG_LOWER_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/a64_pair.h"
#include "zero_cc/isa/aarch64/aarch64_vararg_save.h"

static inline int zc_va_a64_add(ZeroCCCompiler *c, int base, int offset) {
    if (offset == 0) return base;
    int displacement = zc_alloc_temp(c), result = zc_alloc_temp(c);
    ir_emit_mov_imm(c, displacement, offset);
    ir_emit_add(c, result, base, displacement);
    return result;
}

static inline int zc_va_a64_align16(ZeroCCCompiler *c, int value) {
    int padded = zc_va_a64_add(c, value, 15);
    int mask = zc_alloc_temp(c), aligned = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, -16);
    ir_emit_and(c, aligned, padded, mask);
    return aligned;
}

/* AAPCS64 va_arg advances one bank's signed offset or the stack pointer.
 * Register and stack byte counts differ for HFAs. */
static inline int zc_va_a64_slot(ZeroCCCompiler *c, int ap, bool fp, int regs,
                                 int stack_bytes, bool align16, int in_regs) {
    int field = zc_va_a64_add(c, ap, fp ? ZC_A64_VA_VR_OFFS : ZC_A64_VA_GR_OFFS);
    int off = zc_alloc_temp(c), zero = zc_alloc_temp(c), test = zc_alloc_temp(c);
    int slot = zc_alloc_temp(c);
    uint16_t stack = c->ir.next_label++, end = c->ir.next_label++;
    ir_emit_load_32(c, off, field);
    ir_emit_sext(c, off, 4);
    ir_emit_mov_imm(c, zero, 0);
    ir_emit_cmp(c, off, zero);
    ir_emit_cond_set(c, test, CC_LT);
    ir_emit_je(c, test, stack);
    if (!fp && align16) off = zc_va_a64_align16(c, off);
    int next = zc_va_a64_add(c, off, regs * (fp ? ZC_A64_VA_VR_SLOT : ZC_A64_VA_GR_SLOT));
    ir_emit_store_32(c, next, field);
    ir_emit_cmp(c, next, zero);
    ir_emit_cond_set(c, test, CC_LE);
    ir_emit_je(c, test, stack);
    int top_field = zc_va_a64_add(c, ap, fp ? ZC_A64_VA_VR_TOP : ZC_A64_VA_GR_TOP);
    int top = zc_alloc_temp(c);
    ir_emit_deref(c, top, top_field);
    ir_emit_add(c, slot, top, off);
    if (in_regs != TEMP_NONE) ir_emit_mov_imm(c, in_regs, 1);
    ir_emit_jmp(c, end);
    ir_emit_label(c, stack);
    int ptr = zc_alloc_temp(c);
    ir_emit_deref(c, ptr, ap);
    if (align16) ptr = zc_va_a64_align16(c, ptr);
    ir_emit_mov_reg(c, slot, ptr);
    int advance = zc_va_a64_add(c, ptr, stack_bytes);
    ir_emit_store_64(c, advance, ap);
    if (in_regs != TEMP_NONE) ir_emit_mov_imm(c, in_regs, 0);
    ir_emit_label(c, end);
    return slot;
}

/* Sprint 1612: Apple arm64 va_arg reads the next stack slot(s); ap is
 * a plain pointer cursor, advanced by the object's 8-byte-rounded
 * span (16-byte alignment for over-aligned types). */
static inline int zc_va_darwin_slot(ZeroCCCompiler *c, int ap, int span,
                                    bool align16) {
    int slot = zc_alloc_temp(c);
    ir_emit_deref(c, slot, ap);
    if (align16) slot = zc_va_a64_align16(c, slot);
    int next = zc_va_a64_add(c, slot, span ? span : 8);
    ir_emit_store_64(c, next, ap);
    return slot;
}

static inline int zc_lower_a64_va_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      ZeroCCASTNode *node, TypeInfo *t) {
    int ap = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (ap == TEMP_NONE) return TEMP_NONE;
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;

    size_t bytes = t ? type_size(t) : 8;
    bool record = type_is_struct_or_union(t);
    bool pair = t && t->kind == TYPE_KIND_INT128;
    bool complex = t && t->kind == TYPE_KIND_COMPLEX;
    bool vector16 = t && type_is_vector(t) && bytes == 16;
    bool quad = zc_ti_is_quad(c, t) || (t && t->is_decimal && t->dec_width == 128);
    bool half = t && (t->is_half || t->is_bf16) && bytes == 2;
    bool decimal32 = t && t->is_decimal && t->dec_width == 32 && zc_dec_active(c);
    bool scalar_fp = t && (t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE);
    bool fp = scalar_fp || half || quad || decimal32;
    bool indirect = (record && (bytes > 16 || t->details.record.is_vla_struct)) ||
                    (t && type_is_vector(t) && bytes > 16);
    if (vector16) {
        /* The existing variadic short-vector extension uses two GP
         * words, even when only one register remains. */
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
        int object = zc_alloc_temp(c);
        ir_emit_lea(c, object, BE(c)->fp_reg, -c->loc.stack_frame);
        int darwin_vec = c->tgt.is_darwin ? zc_va_darwin_slot(c, ap, 16, true)
                                          : TEMP_NONE;
        for (int word = 0; word < 2; ++word) {
            int src = c->tgt.is_darwin
                ? zc_va_a64_add(c, darwin_vec, word * 8)
                : zc_va_a64_slot(c, ap, false, 1, 8, false, TEMP_NONE);
            int bits = zc_alloc_temp(c);
            ir_emit_deref(c, bits, src);
            ir_emit_store_64(c, bits, zc_va_a64_add(c, object, word * 8));
        }
        return object;
    }
    int span = indirect ? 8 : (int)((bytes + 7) & ~(size_t)7);
    /* A record's padding rule follows its natural alignment, not an
     * aligned attribute on the record type. */
    bool aligned = !indirect && t && (record ? span > 8 && zc_a64_even_arg(c, NULL, t)
                                             : type_align(complex ? t->details.array.base : t) > 8);
    int slot = c->tgt.is_darwin
        ? zc_va_darwin_slot(c, ap, span, aligned)
        : zc_va_a64_slot(c, ap, fp, fp ? 1 : (span > 8 ? 2 : 1),
                         span ? span : 8, aligned, TEMP_NONE);
    int result = zc_alloc_temp(c);
    if (indirect) {
        ir_emit_deref(c, result, slot);
        if (record && t->details.record.is_vla_struct) {
            if (c->tgt.is_darwin) (void)zc_va_darwin_slot(c, ap, 8, false);
            else (void)zc_va_a64_slot(c, ap, false, 1, 8, false, TEMP_NONE);
        }
    } else if (quad || complex) {
        return slot;
    } else if (pair || (record && bytes > 8)) {
        int high = pair ? zc_alloc_temp(c) : VREG_2;
        int upper = zc_va_a64_add(c, slot, 8);
        ir_emit_deref(c, result, slot);
        ir_emit_deref(c, high, upper);
        if (pair) {
            int full = zc_alloc_temp(c);
            ir_emit_mk128(c, full, result, high);
            c->expr.is_128 = 1;
            return full;
        }
    } else if (half) {
        ir_emit_load_16(c, result, slot);
    } else if (decimal32) {
        ir_emit_load_32(c, result, slot);
    } else if (scalar_fp) {
        if (t->kind == TYPE_KIND_FLOAT) ir_emit_vloadss(c, result, slot);
        else ir_emit_vloadsd(c, result, slot);
        c->expr.is_float = 1;
    } else {
        ir_emit_deref(c, result, slot);
        if (!record && bytes > 0 && bytes < 8) {
            if (t && (t->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext(c, result, (int)bytes);
            else ir_emit_sext(c, result, (int)bytes);
        }
    }
    return result;
}

#endif
