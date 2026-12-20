#ifndef ZERO_CC_X87_LD_LAYOUT_H
#define ZERO_CC_X87_LD_LAYOUT_H

#include "zero_cc/types/types.h"

/* Sprint 527: long double members inside a by-value struct. The internal
 * object model keeps a double-width value in the low 8 bytes of each
 * 16-byte LD slot; the SysV x86-64 boundary object carries true 80-bit
 * x87 values. Memory-struct copies crossing that boundary (caller stack
 * arg, callee param save, sret return both sides) must convert each LD
 * slot, or the other compiler reads 0/garbage. Collect LD slot offsets
 * recursively (nested structs/unions, arrays, _Complex long double =
 * two slots). Returns count, or -1 past the cap. */
static inline int zc_ld_offsets_walk(const ZeroCCType *t, size_t base_off,
                                     size_t *offs, int n, int cap, bool include_scalar) {
    if (!t || n < 0) return n;
    if (t->is_complex) {
        bool ld = t->is_long_double || (t->base && t->base->is_long_double);
        if (ld) {
            if (n + 2 > cap) return -1;
            offs[n++] = base_off;
            offs[n++] = base_off + 16;
        }
        return n;
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            size_t moff = base_off + m->offset;
            if (m->is_bitfield) continue;
            if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                size_t cnt = m->size / m->base->size;
                for (size_t k = 0; k < cnt; k++)
                    n = zc_ld_offsets_walk(m->base, moff + k * m->base->size,
                                           offs, n, cap, include_scalar);
            } else if (m->is_complex) {
                if (m->is_long_double) {
                    if (n + 2 > cap) return -1;
                    offs[n++] = moff;
                    offs[n++] = moff + 16;
                }
            } else if (m->is_long_double && include_scalar) {
                if (n + 1 > cap) return -1;
                offs[n++] = moff;
            } else if (m->base && (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION)) {
                n = zc_ld_offsets_walk(m->base, moff, offs, n, cap, include_scalar);
            }
            if (n < 0) return n;
        }
        return n;
    }
    if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
        size_t cnt = t->size / t->base->size;
        for (size_t k = 0; k < cnt; k++)
            n = zc_ld_offsets_walk(t->base, base_off + k * t->base->size,
                                   offs, n, cap, include_scalar);
        return n;
    }
    if (t->is_long_double && include_scalar) {
        if (n + 1 > cap) return -1;
        offs[n++] = base_off;
    }
    return n;
}

static inline bool zc_type_has_ld_member(const ZeroCCType *t) {
    size_t offs[8];
    return zc_ld_offsets_walk(t, 0, offs, 0, 8, true) != 0;
}

/* SysV X87/COMPLEX_X87 argument slots must remain in memory even
 * when a nested closure adds hidden integer arguments. */
static inline int zc_x87_tramp_stack_words(const ZeroCCType *t, bool ext80) {
    if (!ext80 || !zc_type_has_ld_member(t)) return 0;
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) return (int)((t->size + 7) / 8);
    return t->is_complex ? 4 : 2;
}

#endif
