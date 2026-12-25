#ifndef ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H
#define ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H

/* Sprint 158 (external ABI interop): System V AMD64 class merge for the
 * 8-byte units of a 9-16 byte struct/union argument or return value.
 * Returns true when unit `u` (0 or 1, covering bytes [8u, 8u+8)) must
 * travel in an SSE register (XMM); false = INTEGER register (GPR).
 * Members are walked in declaration order: a unit is SSE when a
 * float/double member starts in it or straddles it (long double and
 * other >8B members are conservatively treated as integer units - the
 * x86-64 corner cases the interop corpus does not exercise).  All-int
 * structs stay GPR (the pre-Sprint-158 behavior); all-FP structs move
 * to the XMM pair (pre-158 they wrongly rode GPR chunks, which gcc
 * interop exposed in test/abi_interop/s03_struct16).  Per System V
 * AMD64 ABI §3.2.3, INTEGER dominates SSE: if any integer, pointer, or
 * non-zero bitfield member overlaps the eightbyte (including inside a
 * union), the eightbyte is INTEGER, not SSE.
 *
 * Sprint 449: the walk recurses through array, _Complex and nested
 * struct/union members, and the TypeInfo twin below must agree with
 * it exactly - caller-side marshalling classifies with TypeInfo while
 * callee-side parameter saves and returns classify with ZeroCCType.
 * Pointer members are never unwrapped: struct { float *p; ... } is
 * INTEGER in that unit however FP the pointee is. */
static inline int zc_zt_unit_class(const ZeroCCType *t, size_t off,
                                   size_t lo, size_t hi, int depth) {
    if (!t || depth > 16 || t->size == 0) return 0;
    if (off >= hi || off + t->size <= lo) return 0;
    if (t->is_complex) {
        if (t->base && (t->base->tag == TYPE_FLOAT || t->base->tag == TYPE_DOUBLE) &&
            !t->base->is_long_double && !t->base->is_float128 && !t->base->is_decimal) {
            return 1;
        }
        return 2;
    }
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) {
        if (!t->is_long_double && !t->is_float128 && t->size <= 8) {
            return 1;
        }
        return 2;
    }
    if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
        size_t esz = t->base->size;
        size_t count = t->array_len ? t->array_len : t->size / esz;
        size_t first = (lo > off) ? (lo - off) / esz : 0;
        int cls = 0;
        for (size_t i = first; i < count && off + i * esz < hi; i++) {
            cls |= zc_zt_unit_class(t->base, off + i * esz, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->members) {
        int cls = 0;
        for (size_t m = 0; m < t->member_count; m++) {
            const ZeroCCStructMember *mm = &t->members[m];
            if (mm->size == 0) continue;
            if (mm->is_bitfield) {
                if (mm->bit_width == 0) continue;
                size_t mlo = off + mm->offset;
                if (mlo < hi && mlo + mm->size > lo) return 2;
                continue;
            }
            size_t mlo = off + mm->offset;
            if (mlo >= hi || mlo + mm->size <= lo) continue;
            if (mm->is_complex) {
                if (mm->base && (mm->base->tag == TYPE_FLOAT || mm->base->tag == TYPE_DOUBLE) &&
                    !mm->base->is_long_double && !mm->base->is_float128 && !mm->base->is_decimal) {
                    cls |= 1;
                } else {
                    return 2;
                }
            } else if (mm->tag == TYPE_FLOAT || mm->tag == TYPE_DOUBLE) {
                if ((!mm->base || (!mm->base->is_long_double && !mm->base->is_float128)) &&
                    mm->size <= 8) {
                    cls |= 1;
                } else {
                    return 2;
                }
            } else if (mm->tag == TYPE_ARRAY && mm->base && mm->base->size > 0) {
                size_t esz = mm->base->size;
                size_t count = mm->size / esz;
                size_t first = (lo > mlo) ? (lo - mlo) / esz : 0;
                for (size_t i = first; i < count && mlo + i * esz < hi; i++) {
                    cls |= zc_zt_unit_class(mm->base, mlo + i * esz, lo, hi, depth + 1);
                    if (cls & 2) return cls;
                }
            } else if ((mm->tag == TYPE_STRUCT || mm->tag == TYPE_UNION) && mm->base) {
                cls |= zc_zt_unit_class(mm->base, mlo, lo, hi, depth + 1);
            } else {
                return 2;
            }
            if (cls & 2) return cls;
        }
        return cls;
    }
    return 2;
}

static inline bool zc_struct_unit_is_fp(const ZeroCCType *t, int u) {
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION)) return false;
    size_t lo = (size_t)u * 8;
    return zc_zt_unit_class(t, 0, lo, lo + 8, 0) == 1;
}

/* Same classification for the semantic TypeInfo (fields with offsets and
 * member TypeInfo*s) - the form the call/return lowering usually holds.
 * Must agree with zc_zt_unit_class on every shape (Sprint 449). */
static inline int zc_ti_unit_class(const TypeInfo *t, size_t off,
                                   size_t lo, size_t hi, int depth) {
    if (!t || depth > 16) return 0;
    size_t sz = type_size(t);
    if (sz == 0 || off >= hi || off + sz <= lo) return 0;
    if (t->kind == TYPE_KIND_COMPLEX && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        if ((base->kind == TYPE_KIND_FLOAT || base->kind == TYPE_KIND_DOUBLE) &&
            !base->is_long_double && !base->is_float128 && !base->is_decimal) {
            return 1;
        }
        return 2;
    }
    if (t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE) {
        if (!t->is_long_double && !t->is_float128 && sz <= 8) {
            return 1;
        }
        return 2;
    }
    if (t->kind == TYPE_KIND_ARRAY && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        size_t esz = type_size(base);
        if (esz == 0) return 0;
        size_t count = t->details.array.count ? t->details.array.count : sz / esz;
        size_t first = (lo > off) ? (lo - off) / esz : 0;
        int cls = 0;
        for (size_t i = first; i < count && off + i * esz < hi; i++) {
            cls |= zc_ti_unit_class(base, off + i * esz, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    if ((t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION) &&
        t->details.record.fields) {
        int cls = 0;
        for (size_t m = 0; m < t->details.record.field_count; m++) {
            const struct StructField *mm = &t->details.record.fields[m];
            if (!mm->type) continue;
            if (mm->is_bitfield) {
                if (mm->bit_width == 0) continue;
                size_t msz = type_size(mm->type);
                size_t mlo = off + mm->offset;
                if (mlo < hi && mlo + (msz ? msz : 1) > lo) return 2;
                continue;
            }
            cls |= zc_ti_unit_class(mm->type, off + mm->offset, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    return 2;
}

static inline bool zc_typeinfo_unit_is_fp(const TypeInfo *t, int u) {
    if (!t || (t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION)) return false;
    size_t lo = (size_t)u * 8;
    return zc_ti_unit_class(t, 0, lo, lo + 8, 0) == 1;
}

/* Decoupled ABI query: check if an 8B unit of a struct/union is an FP/SSE class unit */
static inline bool zc_abi_unit_is_fp(ZeroCCCompiler *c, const TypeInfo *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_typeinfo_unit_is_fp(t, u);
}

static inline bool zc_abi_struct_unit_is_fp(ZeroCCCompiler *c, const ZeroCCType *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_struct_unit_is_fp(t, u);
}

/* Sprint 1282: a record of at most one eightbyte made only of float/double is
 * SSE class under System V x86-64: it is passed and returned in an XMM
 * register. Lowering keeps it as an integer word and converts at the call
 * boundary. */
static inline bool zc_sysv_sse8(const ZeroCCCompiler *c, const ZeroCCType *t, bool ms_abi) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi && t &&
           (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->size && t->size <= 8 &&
           !t->is_vla_struct && zc_struct_unit_is_fp(t, 0);
}

#endif /* ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H */
