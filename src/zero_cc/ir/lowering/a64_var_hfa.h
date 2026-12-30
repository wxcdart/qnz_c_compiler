/* AAPCS64 variadic HFA planning. The register image is one low FP lane
 * per member; the overflow image is the ordinary packed C object. */
#ifndef ZERO_CC_IR_LOWERING_A64_VAR_HFA_H
#define ZERO_CC_IR_LOWERING_A64_VAR_HFA_H

#include "zero_cc/ir/lowering/fp_record_shape.h"
#include "zero_cc/semantic/type.h"

typedef struct {
    unsigned lane_bytes;
    unsigned lanes;
    unsigned stack_slots;
    unsigned stack_alignment_slots;
} ZcA64VarHfa;

typedef enum {
    ZC_A64_HFA_FIXED_PAIR,
    ZC_A64_HFA_FIXED_ARGUMENT,
    ZC_A64_HFA_VARIADIC_RECORD,
    ZC_A64_HFA_COMPLEX_OBJECT,
} ZcA64HfaUse;

/* Short vectors (HVA) are their own fundamental kind: the width carries
 * this bit while collecting so a vector never groups with a double. */
#define ZC_A64_HVA_WIDTH 0x100u

/* Collect a single fundamental FP or short-vector kind and its contiguous
 * object lanes. AAPCS64 groups the two half-precision formats by storage width. */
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
    if (type->kind == TYPE_KIND_VECTOR) {
        unsigned bytes = (unsigned)type_size(type);
        if ((bytes != 8 && bytes != 16) || (*width && *width != (bytes | ZC_A64_HVA_WIDTH))) return false;
        *width = bytes | ZC_A64_HVA_WIDTH;
        *leaves = 1;
        return true;
    }
    if (type->kind == TYPE_KIND_COMPLEX) {
        unsigned sub = 0;
        if (!zc_a64_var_hfa_leaves(type->details.array.base, width, &sub, depth - 1) ||
            sub != 1 || type_size(type) != 2 * (*width & 0xffu)) return false;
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
        unsigned w = *width & 0xffu;
        if ((is_union && field->offset != 0) || field->offset > n * w ||
            field->offset % w != 0) return false;
        unsigned end = (unsigned)(field->offset / w) + sub;
        if (end > n) n = end;
        if (n > 4) return false;
    }
    if (!n || type_size(type) != n * (*width & 0xffu)) return false;
    *leaves = n;
    return true;
}

/* Keep the existing binary32 paths and only add the ordinary binary64
 * struct pair to fixed signatures. Half returns remain excluded.
 * Complex object lanes are described here, but their conversion belongs
 * to complex lowering, not the ordinary outgoing record path. */
static inline ZcA64VarHfa zc_a64_hfa_classify(const TypeInfo *type, ZcA64HfaUse use) {
    if (!type) return (ZcA64VarHfa){0};
    switch (use) {
    case ZC_A64_HFA_FIXED_PAIR:
        if (type->kind != TYPE_KIND_STRUCT) return (ZcA64VarHfa){0};
        break;
    case ZC_A64_HFA_FIXED_ARGUMENT:
    case ZC_A64_HFA_VARIADIC_RECORD:
        /* A plain short vector in the variadic part takes one SIMD register. */
        if (type->kind != TYPE_KIND_STRUCT && type->kind != TYPE_KIND_UNION &&
            !(use == ZC_A64_HFA_VARIADIC_RECORD && type->kind == TYPE_KIND_VECTOR))
            return (ZcA64VarHfa){0};
        break;
    case ZC_A64_HFA_COMPLEX_OBJECT:
        if (type->kind != TYPE_KIND_COMPLEX) return (ZcA64VarHfa){0};
        break;
    }
    ZcA64VarHfa hfa = {0};
    if (!zc_a64_var_hfa_leaves(type, &hfa.lane_bytes, &hfa.lanes, 24)) return (ZcA64VarHfa){0};
    hfa.lane_bytes &= 0xffu;
    /* Half-precision records keep their former integer placement. */
    if (use == ZC_A64_HFA_FIXED_ARGUMENT && hfa.lane_bytes == 2) return (ZcA64VarHfa){0};
    if (use == ZC_A64_HFA_FIXED_PAIR) {
        if (hfa.lanes != 2 || (hfa.lane_bytes != 4 && hfa.lane_bytes != 8)) return (ZcA64VarHfa){0};
        if (hfa.lane_bytes == 8 && !zc_flat_fp_struct(type, TYPE_KIND_DOUBLE, 8, 2))
            return (ZcA64VarHfa){0};
    }
    hfa.stack_slots = (unsigned)((type_size(type) + 7) / 8);
    size_t align = type->kind == TYPE_KIND_COMPLEX ? hfa.lane_bytes : type_align(type);
    hfa.stack_alignment_slots = align > 8 ? 2 : 1;
    return hfa;
}

/* Variadic object eligibility shared by va_arg and the address-form
 * query. Top-level complex retains its own conversion path. */
static inline ZcA64VarHfa zc_a64_var_hfa_type(const TypeInfo *type) {
    ZcA64HfaUse use = type && type->kind == TYPE_KIND_COMPLEX
        ? ZC_A64_HFA_COMPLEX_OBJECT : ZC_A64_HFA_VARIADIC_RECORD;
    return zc_a64_hfa_classify(type, use);
}

static inline unsigned zc_a64_hfa_lane_offset(ZcA64VarHfa hfa, unsigned lane) {
    return lane * hfa.lane_bytes;
}

static inline unsigned zc_a64_hfa_object_bytes(ZcA64VarHfa hfa) {
    return zc_a64_hfa_lane_offset(hfa, hfa.lanes);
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
