#ifndef ZERO_CC_LOWERING_ABI_VIEW_H
#define ZERO_CC_LOWERING_ABI_VIEW_H

/* The one type view ABI placement rules read (Joint 11).
 *
 * The frontend has two type representations, ZeroCCType and TypeInfo. A
 * placement rule never walks either: it reads the leaves that overlap a byte
 * window of a value. The two adapters below only enumerate members; which
 * leaf goes where is decided by the rule that receives them.
 *
 * Add a leaf kind when a target's rule needs to tell two leaves apart. Do not
 * add a second walker.
 *
 * Contract: zc_abi_view_zt / zc_abi_view_ti report every leaf overlapping
 * [lo, hi), in declaration order, and return false as soon as the callback
 * does. Pointer members are leaves; what they point at is never walked. */

typedef enum {
    ZC_ABI_LEAF_FLOAT = 0,  /* binary or decimal floating, at most 8 bytes */
    ZC_ABI_LEAF_OTHER = 1,  /* integer, pointer, bit-field, wide floating, unknown */
    ZC_ABI_LEAF_VEC128 = 2  /* 16-byte vector; an 8-byte one is a FLOAT leaf */
} ZcAbiLeafKind;

typedef bool (*ZcAbiLeafFn)(void *ctx, ZcAbiLeafKind kind);

#define ZC_ABI_VIEW_MAX_DEPTH 16

static inline bool zc_abi_complex_is_float(const ZeroCCType *base) {
    return base && (base->is_half || ((base->tag == TYPE_FLOAT || base->tag == TYPE_DOUBLE) &&
           !base->is_long_double && !base->is_float128 && !base->is_decimal));
}

static inline ZcAbiLeafKind zc_abi_vector_leaf(size_t size) {
    return size == 16 ? ZC_ABI_LEAF_VEC128 : size == 8 ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER;
}

static inline bool zc_abi_view_zt(const ZeroCCType *t, size_t off, size_t lo, size_t hi,
                                  int depth, ZcAbiLeafFn fn, void *ctx);

static inline bool zc_abi_view_zt_array(const ZeroCCType *elem, size_t count, size_t off,
                                        size_t lo, size_t hi, int depth,
                                        ZcAbiLeafFn fn, void *ctx) {
    size_t esz = elem->size;
    size_t first = (lo > off) ? (lo - off) / esz : 0;
    for (size_t i = first; i < count && off + i * esz < hi; i++) {
        if (!zc_abi_view_zt(elem, off + i * esz, lo, hi, depth + 1, fn, ctx)) return false;
    }
    return true;
}

static inline bool zc_abi_view_zt_member(const ZeroCCStructMember *mm, size_t off,
                                         size_t lo, size_t hi, int depth,
                                         ZcAbiLeafFn fn, void *ctx) {
    if (mm->size == 0 || (mm->is_bitfield && mm->bit_width == 0)) return true;
    size_t mlo = off + mm->offset;
    if (mlo >= hi || mlo + mm->size <= lo) return true;
    if (mm->is_bitfield) return fn(ctx, ZC_ABI_LEAF_OTHER);
    if (mm->tag == TYPE_USER_0 || (mm->tag != TYPE_ARRAY && mm->tag != TYPE_PTR && mm->base &&
                                   mm->base->tag == TYPE_USER_0 && mm->base->size == mm->size))
        return fn(ctx, zc_abi_vector_leaf(mm->size));
    if (mm->is_complex) {
        /* A scalar complex member has no base: its tag is the element type and
         * its size is both parts, so anything wider than two doubles is out. */
        bool narrow = mm->base ? zc_abi_complex_is_float(mm->base)
            : ((mm->tag == TYPE_FLOAT || mm->tag == TYPE_DOUBLE) && mm->size <= 16) ||
              (mm->is_half && mm->size == 4);
        return fn(ctx, narrow ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    }
    /* _Float16 and __bf16 members are stored as 16-bit units (1472). */
    if ((mm->is_half || mm->is_bf16) && mm->tag == TYPE_UINT16) return fn(ctx, ZC_ABI_LEAF_FLOAT);
    if (mm->tag == TYPE_FLOAT || mm->tag == TYPE_DOUBLE) {
        bool narrow = (!mm->base || (!mm->base->is_long_double && !mm->base->is_float128)) &&
                      mm->size <= 8;
        return fn(ctx, narrow ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    }
    if (mm->tag == TYPE_ARRAY && mm->base && mm->base->size > 0)
        return zc_abi_view_zt_array(mm->base, mm->size / mm->base->size, mlo, lo, hi, depth,
                                    fn, ctx);
    if ((mm->tag == TYPE_STRUCT || mm->tag == TYPE_UNION) && mm->base)
        return zc_abi_view_zt(mm->base, mlo, lo, hi, depth + 1, fn, ctx);
    return fn(ctx, ZC_ABI_LEAF_OTHER);
}

static inline bool zc_abi_view_zt(const ZeroCCType *t, size_t off, size_t lo, size_t hi,
                                  int depth, ZcAbiLeafFn fn, void *ctx) {
    if (!t || depth > ZC_ABI_VIEW_MAX_DEPTH || t->size == 0) return true;
    if (off >= hi || off + t->size <= lo) return true;
    if (t->tag == TYPE_USER_0) return fn(ctx, zc_abi_vector_leaf(t->size));
    if (t->is_complex)
        return fn(ctx, zc_abi_complex_is_float(t->base) ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) {
        bool narrow = !t->is_long_double && !t->is_float128 && t->size <= 8;
        return fn(ctx, narrow ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    }
    if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
        size_t count = t->array_len ? t->array_len : t->size / t->base->size;
        return zc_abi_view_zt_array(t->base, count, off, lo, hi, depth, fn, ctx);
    }
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->members) {
        for (size_t m = 0; m < t->member_count; m++) {
            if (!zc_abi_view_zt_member(&t->members[m], off, lo, hi, depth, fn, ctx))
                return false;
        }
        return true;
    }
    return fn(ctx, ZC_ABI_LEAF_OTHER);
}

static inline bool zc_abi_view_ti(const TypeInfo *t, size_t off, size_t lo, size_t hi,
                                  int depth, ZcAbiLeafFn fn, void *ctx) {
    if (!t || depth > ZC_ABI_VIEW_MAX_DEPTH) return true;
    size_t sz = type_size(t);
    if (sz == 0 || off >= hi || off + sz <= lo) return true;
    if (type_is_vector(t)) return fn(ctx, zc_abi_vector_leaf(sz));
    if ((t->is_half || t->is_bf16) && sz == 2) return fn(ctx, ZC_ABI_LEAF_FLOAT);
    if (t->kind == TYPE_KIND_COMPLEX && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        bool narrow = base->is_half || ((base->kind == TYPE_KIND_FLOAT || base->kind == TYPE_KIND_DOUBLE) &&
                      !base->is_long_double && !base->is_float128 && !base->is_decimal);
        return fn(ctx, narrow ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    }
    if (t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE) {
        bool narrow = !t->is_long_double && !t->is_float128 && sz <= 8;
        return fn(ctx, narrow ? ZC_ABI_LEAF_FLOAT : ZC_ABI_LEAF_OTHER);
    }
    if (t->kind == TYPE_KIND_ARRAY && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        size_t esz = type_size(base);
        if (esz == 0) return true;
        size_t count = t->details.array.count ? t->details.array.count : sz / esz;
        size_t first = (lo > off) ? (lo - off) / esz : 0;
        for (size_t i = first; i < count && off + i * esz < hi; i++) {
            if (!zc_abi_view_ti(base, off + i * esz, lo, hi, depth + 1, fn, ctx)) return false;
        }
        return true;
    }
    if ((t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION) &&
        t->details.record.fields) {
        for (size_t m = 0; m < t->details.record.field_count; m++) {
            const struct StructField *mm = &t->details.record.fields[m];
            if (!mm->type) continue;
            if (mm->is_bitfield) {
                if (mm->bit_width == 0) continue;
                size_t msz = type_size(mm->type);
                size_t mlo = off + mm->offset;
                if (mlo < hi && mlo + (msz ? msz : 1) > lo && !fn(ctx, ZC_ABI_LEAF_OTHER))
                    return false;
                continue;
            }
            if (!zc_abi_view_ti(mm->type, off + mm->offset, lo, hi, depth + 1, fn, ctx))
                return false;
        }
        return true;
    }
    return fn(ctx, ZC_ABI_LEAF_OTHER);
}

#endif /* ZERO_CC_LOWERING_ABI_VIEW_H */
