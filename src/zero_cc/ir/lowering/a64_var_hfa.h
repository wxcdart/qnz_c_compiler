/* AAPCS64 variadic HFA planning. The register image is one low FP lane
 * per member; the overflow image is the ordinary packed C object. */
#ifndef ZERO_CC_IR_LOWERING_A64_VAR_HFA_H
#define ZERO_CC_IR_LOWERING_A64_VAR_HFA_H

#include "zero_cc/semantic/type.h"

typedef struct {
    unsigned lane_bytes;
    unsigned lanes;
    unsigned stack_slots;
    unsigned stack_alignment_slots;
} ZcA64VarHfa;

/* Collect a single fundamental FP kind and its contiguous object lanes.
 * AAPCS64 groups the two half-precision formats by storage width. */
static inline bool zc_a64_var_hfa_leaves(const TypeInfo *type, unsigned *width,
                                        unsigned *leaves, unsigned depth) {
    if (!type || depth == 0) return false;
    if (type->kind == TYPE_KIND_FLOAT || type->kind == TYPE_KIND_DOUBLE ||
        (type->kind == TYPE_KIND_SHORT && (type->is_half || type->is_bf16))) {
        if (type->is_decimal) return false;
        unsigned bytes = (unsigned)type_size(type);
        if (bytes != 2 && bytes != 4 && bytes != 8 && bytes != 16) return false;
        if (*width && *width != bytes) return false;
        *width = bytes;
        *leaves = 1;
        return true;
    }
    if (type->kind == TYPE_KIND_COMPLEX) {
        unsigned sub = 0;
        if (!zc_a64_var_hfa_leaves(type->details.array.base, width, &sub, depth - 1) ||
            sub != 1 || type_size(type) != 2 * *width) return false;
        *leaves = 2;
        return true;
    }
    if (type->kind == TYPE_KIND_ARRAY) {
        size_t n = type->details.array.count;
        unsigned sub = 0;
        if (type->details.array.is_vla || n == 0 || n > 4 ||
            !zc_a64_var_hfa_leaves(type->details.array.base, width, &sub, depth - 1) ||
            n * sub > 4) return false;
        *leaves = (unsigned)n * sub;
        return true;
    }
    if (type->kind != TYPE_KIND_STRUCT && type->kind != TYPE_KIND_UNION) return false;
    if (type->details.record.is_vla_struct || !type->details.record.fields) return false;
    bool is_union = type->kind == TYPE_KIND_UNION;
    unsigned n = 0;
    for (size_t i = 0; i < type->details.record.field_count; ++i) {
        const struct StructField *field = &type->details.record.fields[i];
        unsigned sub = 0;
        if (field->is_bitfield && field->bit_width == 0) continue;
        if (field->is_bitfield || field->is_flexible ||
            !zc_a64_var_hfa_leaves(field->type, width, &sub, depth - 1)) return false;
        /* TypeInfo flattens anonymous records. Overlap is legal for
         * union alternatives; every uniquely addressable lane must still
         * lie in one gap-free prefix of the object. */
        if ((is_union && field->offset != 0) || field->offset > n * *width ||
            field->offset % *width != 0) return false;
        unsigned end = (unsigned)(field->offset / *width) + sub;
        if (end > n) n = end;
        if (n > 4) return false;
    }
    if (!n || type_size(type) != n * *width) return false;
    *leaves = n;
    return true;
}

static inline ZcA64VarHfa zc_a64_var_hfa_type(const TypeInfo *type) {
    ZcA64VarHfa result = {0};
    /* Sprint 974: a floating _Complex is a two-lane HFA on AAPCS64
     * (s0/s1, d0/d1, q0/q1; whole object on the stack past the FP
     * window), exactly like the record shape. */
    if (!type || (type->kind != TYPE_KIND_STRUCT && type->kind != TYPE_KIND_UNION &&
                  type->kind != TYPE_KIND_COMPLEX) ||
        !zc_a64_var_hfa_leaves(type, &result.lane_bytes, &result.lanes, 24))
        return (ZcA64VarHfa){0};
    result.stack_slots = (unsigned)((type_size(type) + 7) / 8);
    result.stack_alignment_slots = type_align(type) > 8 ? 2 : 1;
    return result;
}

/* Fixed-signature coverage is deliberately limited to two contiguous
 * binary32 record leaves. Variadic classification remains unchanged. */
static inline bool zc_a64_fixed_f32_pair(const TypeInfo *t, ZcA64VarHfa hfa) {
    return t && t->kind == TYPE_KIND_STRUCT && hfa.lanes == 2 && hfa.lane_bytes == 4;
}

/* Shared fixed argument classifier: an empty descriptor leaves placement
 * to the general argument path. Returns and variadics use their own paths. */
static inline ZcA64VarHfa zc_a64_fixed_f32_pair_arg(const TypeInfo *type) {
    ZcA64VarHfa hfa = zc_a64_var_hfa_type(type);
    return zc_a64_fixed_f32_pair(type, hfa) ? hfa : (ZcA64VarHfa){0};
}

static inline int zc_a64_var_hfa_stack_start(ZcA64VarHfa hfa, int slots) {
    int align = (int)hfa.stack_alignment_slots;
    return (slots + align - 1) & ~(align - 1);
}

/* C.2/C.3: an HFA never splits. If it doesn't fit, the FP stream is
 * exhausted for subsequent arguments, but the GP cursor is unchanged. */
static inline bool zc_a64_var_hfa_take_fp(ZcA64VarHfa hfa, int *cursor, int limit) {
    if (*cursor + (int)hfa.lanes > limit) {
        *cursor = limit;
        return false;
    }
    *cursor += (int)hfa.lanes;
    return true;
}

#endif
