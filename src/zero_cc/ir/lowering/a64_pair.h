#ifndef ZERO_CC_IR_LOWERING_A64_PAIR_H
#define ZERO_CC_IR_LOWERING_A64_PAIR_H

#include "zero_cc/ir/lowering/internal.h"

/* AAPCS64 C.10: a two-word value with 16-byte natural alignment starts at an
 * even GP register, or at a 16-byte-aligned stack slot. Natural alignment
 * comes from the members: an aligned attribute on the record itself does not
 * count, one on a member does (as GCC). */
static inline bool zc_a64_even_pair(const ZeroCCType *t) {
    if (!t) return false;
    if (t->tag == TYPE_INT128 || t->tag == TYPE_UINT128) return true;
    if ((t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->is_vla_struct || t->size != 16)
        return false;
    for (size_t i = 0; i < t->member_count; i++)
        if (t->members[i].align >= 16) return true;
    return false;
}

/* The same question for an argument or va_arg type. The record table entry
 * holds the member alignments; an untagged record falls back to its type
 * alignment. */
static inline bool zc_a64_even_arg(ZeroCCCompiler *c, const ZeroCCType *t, TypeInfo *ti) {
    if (t) return zc_a64_even_pair(t);
    if (!ti) return false;
    if (ti->kind == TYPE_KIND_STRUCT || ti->kind == TYPE_KIND_UNION) {
        const ZeroCCType *rec = ti->details.record.tag
            ? zero_cc_find_struct(c, ti->details.record.tag) : NULL;
        if (rec) return zc_a64_even_pair(rec);
    }
    return type_align(ti) > 8;
}

#endif
