/* RISC-V LP64D / ILP32D: which records travel in FP registers (psABI hardware
 * floating-point calling convention). Integer leaves are at most XLEN wide. Shape only; callers check that the
 * registers are still free and fall back to the integer convention. */
#ifndef ZERO_CC_IR_LOWERING_RV64_FP_RECORD_H
#define ZERO_CC_IR_LOWERING_RV64_FP_RECORD_H

#include "zero_cc/semantic/type.h"
#include "zero_cc/types/type_funcs.h"

typedef struct {
    uint8_t off, size;
    bool fp;
} ZcRv64Leaf;

/* One or two FP leaves, or one FP leaf and one integer leaf. n == 0 means
 * the record is not eligible. */
typedef struct {
    unsigned n, nfp;
    ZcRv64Leaf leaf[2];
} ZcRv64FpRec;

static inline bool zc_rv64_add_leaf(ZcRv64FpRec *r, size_t off, size_t size, bool fp) {
    if (r->n == 2 || off + size > 16 ||
        (r->n && off < (size_t)r->leaf[r->n - 1].off + r->leaf[r->n - 1].size)) return false;
    r->leaf[r->n++] = (ZcRv64Leaf){(uint8_t)off, (uint8_t)size, fp};
    r->nfp += fp;
    return true;
}

/* Flatten nested structs and arrays. Unions, pointers and wider scalars make
 * the record ineligible, as GCC does. */
static inline bool zc_rv64_flatten(const TypeInfo *t, size_t base, ZcRv64FpRec *r, unsigned depth,
                                  size_t xlen) {
    if (!t || !depth) return false;
    size_t size = type_size(t);
    /* _Float16 and __bf16 are floating members, stored as 16-bit units. */
    if ((t->is_half || t->is_bf16) && size == 2) return zc_rv64_add_leaf(r, base, size, true);
    switch (t->kind) {
    case TYPE_KIND_FLOAT:
    case TYPE_KIND_DOUBLE:
        return !t->is_decimal && !t->is_long_double && !t->is_float128 &&
               (size == 4 || size == 8) && zc_rv64_add_leaf(r, base, size, true);
    case TYPE_KIND_BOOL: case TYPE_KIND_CHAR: case TYPE_KIND_SHORT:
    case TYPE_KIND_INT: case TYPE_KIND_LONG: case TYPE_KIND_ENUM:
        return size <= xlen && zc_rv64_add_leaf(r, base, size, false);
    case TYPE_KIND_COMPLEX:
    case TYPE_KIND_ARRAY: {
        if (t->details.array.is_vla || !t->details.array.base) return false;
        const TypeInfo *el = t->details.array.base;
        if (t->details.array.count > 2) return false;
        for (size_t i = 0; i < t->details.array.count; ++i)
            if (!zc_rv64_flatten(el, base + i * type_size(el), r, depth - 1, xlen)) return false;
        return true;
    }
    case TYPE_KIND_STRUCT:
        if (t->details.record.is_vla_struct) return false;
        for (size_t i = 0; i < t->details.record.field_count; ++i) {
            const struct StructField *f = &t->details.record.fields[i];
            if (f->is_flexible || f->sso_be) return false;
            if (f->is_bitfield) {
                size_t at = base + f->offset;
                size_t room = f->offset < size ? size - f->offset : 0;
                size_t unit = f->type ? type_size(f->type) : 0;
                if (!f->bit_width) continue;
                if (!room || !unit || unit > xlen || !zc_rv64_add_leaf(r, at, unit < room ? unit : room, false))
                    return false;
            } else if (!zc_rv64_flatten(f->type, base + f->offset, r, depth - 1, xlen)) {
                return false;
            }
        }
        return true;
    default:
        return false;
    }
}

static inline ZcRv64FpRec zc_rv64_fp_record(const TypeInfo *t, size_t xlen) {
    ZcRv64FpRec r = {0};
    if (!t || t->kind != TYPE_KIND_STRUCT || type_size(t) > 16 ||
        !zc_rv64_flatten(t, 0, &r, 16, xlen) || !r.nfp) return (ZcRv64FpRec){0};
    return r;
}

static inline bool zc_rv64_fp_record_fits(const ZcRv64FpRec *r, int fp_used, int gp_used,
                                          int fp_cap, int gp_cap) {
    /* gp_used counts past gp_cap once arguments spill; an FP-only record
     * needs no integer register, so that must not push it to the stack. */
    int gp_need = (int)(r->n - r->nfp);
    return r->n && fp_used + (int)r->nfp <= fp_cap && (!gp_need || gp_used + gp_need <= gp_cap);
}

#endif
