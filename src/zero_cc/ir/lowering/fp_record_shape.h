/* Shape only: callers choose the ISA's eligible contexts and placement. */
#ifndef ZERO_CC_IR_LOWERING_FP_RECORD_SHAPE_H
#define ZERO_CC_IR_LOWERING_FP_RECORD_SHAPE_H

#include "zero_cc/semantic/type.h"

static inline bool zc_flat_fp_struct(const TypeInfo *t, TypeKind kind, unsigned bytes,
                                    unsigned lanes) {
    if (!t || t->kind != TYPE_KIND_STRUCT || t->details.record.is_vla_struct ||
        t->details.record.field_count != lanes || !t->details.record.fields ||
        type_size(t) != bytes * lanes || type_align(t) != bytes) return false;
    for (unsigned i = 0; i < lanes; i++) {
        const struct StructField *f = &t->details.record.fields[i];
        if (f->offset != bytes * i || f->is_bitfield || f->is_flexible || f->sso_be ||
            !f->type || f->type->kind != kind || f->type->is_decimal ||
            type_size(f->type) != bytes) return false;
    }
    return true;
}

#endif
