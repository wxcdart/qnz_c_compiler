#ifndef ZERO_CC_IR_LOWERING_RV64_VA_ARG_LOWER_H
#define ZERO_CC_IR_LOWERING_RV64_VA_ARG_LOWER_H

#include "zero_cc/ir/lowering/internal.h"

static inline int zc_rv64_va_add(ZeroCCCompiler *c, int base, int offset) {
    int displacement = zc_alloc_temp(c), result = zc_alloc_temp(c);
    ir_emit_mov_imm(c, displacement, offset);
    ir_emit_add(c, result, base, displacement);
    return result;
}

/* Entry SP is 16-aligned, so rounding the pointer up skips the same
 * holes in the register save area that it skips in caller stack slots. */
static inline int zc_rv64_va_take(ZeroCCCompiler *c, int ap, int bytes, bool align_pair) {
    int slot = zc_alloc_temp(c);
    ir_emit_deref(c, slot, ap);
    if (align_pair) {
        int padded = zc_rv64_va_add(c, slot, 15);
        int mask = zc_alloc_temp(c);
        slot = zc_alloc_temp(c);
        ir_emit_mov_imm(c, mask, -16);
        ir_emit_and(c, slot, padded, mask);
    }
    int next = zc_rv64_va_add(c, slot, bytes);
    ir_emit_store_64(c, next, ap);
    return slot;
}

static inline int zc_lower_rv64_va_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                       ZeroCCASTNode *node, TypeInfo *t) {
    c->expr.is_float = 0;
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;
    TypeInfo *element = t && t->kind == TYPE_KIND_COMPLEX ? t->details.array.base : NULL;
    if (element && type_is_floating(element))
        return zc_cx_rv_va_arg(c, arena, node, type_size(element));
    int ap = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (ap == TEMP_NONE) return TEMP_NONE;
    if (zc_rv64_scalar_quad(c) && zc_ti_is_quad(c, t))
        return zc_rv64_va_take(c, ap, 16, true);
    size_t bytes = t ? type_size(t) : ZC_RV64_VA_WORD;
    bool record = type_is_struct_or_union(t);
    bool vla = record && t->details.record.is_vla_struct;
    bool indirect = bytes > 16 || vla;
    bool pair = t && t->kind == TYPE_KIND_INT128;
    /* The scalar long-double extension is still sent as GP words without
     * pair alignment by the RV64 caller; 16-byte vectors follow the psABI. */
    bool vector = t && type_is_vector(t);
    bool model_double = t && (t->is_long_double || t->is_float128);
    int span = vla ? 16 : !indirect && !model_double && bytes > 8 ? 16 : 8;
    bool align_pair = !indirect && !model_double && t &&
        type_align(t->kind == TYPE_KIND_COMPLEX ? t->details.array.base : t) > 8;
    int slot = zc_rv64_va_take(c, ap, span, align_pair);
    int result = zc_alloc_temp(c);
    if (indirect) {
        ir_emit_deref(c, result, slot);
    } else if (vector && bytes == 16) {
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
        ir_emit_lea(c, result, BE(c)->fp_reg, -c->loc.stack_frame);
        for (int word = 0; word < 2; word++) {
            int value = zc_alloc_temp(c);
            int src = word ? zc_rv64_va_add(c, slot, 8) : slot;
            int dst = word ? zc_rv64_va_add(c, result, 8) : result;
            ir_emit_deref(c, value, src);
            ir_emit_store_64(c, value, dst);
        }
    } else if (vector || element) {
        return slot;
    } else if (pair || (record && bytes > 8)) {
        int high = pair ? zc_alloc_temp(c) : VREG_2;
        int upper = zc_rv64_va_add(c, slot, 8);
        ir_emit_deref(c, result, slot);
        ir_emit_deref(c, high, upper);
        if (pair) {
            int full = zc_alloc_temp(c);
            ir_emit_mk128(c, full, result, high);
            c->expr.is_128 = 1;
            return full;
        }
    } else if (t && (t->is_half || t->is_bf16) && bytes == 2) {
        ir_emit_load_16(c, result, slot);
    } else if (t && (t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE)) {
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
