/* Sprint 830: AArch32 HFA return classification, shared by lowering
 * (abi_classify.h) and the nested trampoline stub (tramp_stub.h). */
#ifndef ZERO_CC_IR_HFA_RETURN_H
#define ZERO_CC_IR_HFA_RETURN_H

#include "zero_cc/ir/lowering/rv64_fp_record.h"
#include "zero_cc/types/type_info.h"
#include <stdbool.h>
#include <stddef.h>
#include "zero_cc/types/types.h"

/* Sprint 1423: AAPCS32 counts each element of a float/double array member
 * and both parts of a _Complex member as HFA leaves. Returns the leaf count
 * of such a member (leaf bytes in *elem), else 0. */
static inline unsigned zc_a32_hfa_member_leaves(const ZeroCCStructMember *m, unsigned *elem) {
    /* AArch32 long double is binary64: an 8-byte member is a double leaf. */
    if (m->is_long_double && !(m->tag == TYPE_DOUBLE && m->size == 8 && !m->is_complex)) return 0;
    if (m->is_bitfield || m->sso_be || m->is_float128 ||
        m->is_decimal || m->is_flexible || m->is_half || m->is_bf16 || m->vla_dim)
        return 0;
    const ZeroCCType *b = m->base;
    ZeroTypeTag tag = m->tag;
    size_t one = 0;
    if (m->is_complex) {
        if (b && (b->is_long_double || b->is_float128 || b->is_decimal)) return 0;
        tag = b ? b->tag : m->tag;
        one = b ? b->size : m->size / 2;
    } else if (tag == TYPE_ARRAY) {
        while (b && b->tag == TYPE_ARRAY) b = b->base;
        if (!b || b->is_long_double || b->is_float128 || b->is_decimal || b->is_half ||
            b->is_bf16 || b->is_complex) return 0;
        tag = b->tag;
        one = b->size;
    } else {
        one = tag == TYPE_FLOAT ? 4 : 8;
    }
    if (!((tag == TYPE_FLOAT && one == 4) || (tag == TYPE_DOUBLE && one == 8))) return 0;
    if (!m->size || m->size % one || m->size / one > 4) return 0;
    *elem = (unsigned)one;
    return (unsigned)(m->size / one);
}

/* Sprint 830: AArch32 HFA return (AAPCS32 VFP): a struct of 1-4
 * homogeneous float/double leaves (nested included) returns in
 * s0-s3 / d0-d3, not via the hidden sret pointer. Half HFAs are
 * excluded: GCC returns only the last member in s0 (self-inconsistent,
 * Sprint 825). Packed (align != elem) shapes keep the sret form. */
static inline unsigned zc_a32_hfa_ret_leaves(const ZeroCCType *t, unsigned *elem) {
    if (!t || t->tag != TYPE_STRUCT || !t->members || t->is_vla_struct) return 0;
    unsigned total = 0;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        unsigned e = 0, n = 0;
        if (m->tag == TYPE_STRUCT && m->base && !m->is_complex) {
            n = zc_a32_hfa_ret_leaves(m->base, &e);
            if (!n || m->size != (size_t)e * n) return 0;
        } else n = zc_a32_hfa_member_leaves(m, &e);
        if (!n) return 0;
        if (!*elem) *elem = e;
        if (e != *elem) return 0;
        total += n;
        if (total > 4) return 0;
    }
    return total;
}
static inline bool zc_a32_hfa_return_type(const ZeroCCType *t, unsigned *elem_out, unsigned *leaves_out) {
    if (!t || t->tag != TYPE_STRUCT) return false;
    unsigned elem = 0, leaves = zc_a32_hfa_ret_leaves(t, &elem);
    if (!leaves || t->size != (size_t)elem * leaves || t->align != elem) return false;
    if (elem_out) *elem_out = elem;
    if (leaves_out) *leaves_out = leaves;
    return true;
}

/* Sprint 1494: the AAPCS32 homogeneous-aggregate count as GCC computes it:
 * struct members add, union members take the widest, arrays of records
 * multiply, and packing does not matter. Zero when not homogeneous. */
static inline unsigned zc_a32_homogeneous_leaves(const ZeroCCType *t, unsigned *elem) {
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || !t->members ||
        t->is_vla_struct) return 0;
    unsigned total = 0;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        const ZeroCCType *b = m->base;
        while (m->tag == TYPE_ARRAY && b && b->tag == TYPE_ARRAY) b = b->base;
        unsigned e = 0, n = 0;
        if (m->is_half && m->size == 2 && !m->is_complex && !m->is_bitfield) {
            e = 2;
            n = 1;
        } else if (b && (b->tag == TYPE_STRUCT || b->tag == TYPE_UNION) && !m->is_complex &&
                   (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION || m->tag == TYPE_ARRAY)) {
            unsigned one = zc_a32_homogeneous_leaves(b, &e);
            if (!one || b->size != (size_t)e * one || !m->size || m->size % b->size) return 0;
            n = (unsigned)(m->size / b->size) * one;
        } else n = zc_a32_hfa_member_leaves(m, &e);
        if (!n || n > 4) return 0;
        if (!*elem) *elem = e;
        if (e != *elem) return 0;
        total = t->tag == TYPE_UNION ? (n > total ? n : total) : total + n;
        if (total > 4) return 0;
    }
    return total;
}

/* The float/double form returned in s0-s3 / d0-d3. Half HFAs stay excluded
 * (see zc_a32_hfa_ret_leaves). */
static inline bool zc_a32_vfp_return_type(const ZeroCCType *t, unsigned *elem_out,
                                          unsigned *leaves_out) {
    unsigned elem = 0, leaves = zc_a32_homogeneous_leaves(t, &elem);
    if (!leaves || elem == 2 || t->size != (size_t)elem * leaves) return false;
    if (elem_out) *elem_out = elem;
    if (leaves_out) *leaves_out = leaves;
    return true;
}

static inline bool zc_a32_hva_return_type(const ZeroCCType *t, unsigned *elem_out, unsigned *leaves_out) {
    if (!t || t->tag != TYPE_STRUCT || !t->members || t->is_vla_struct ||
        t->member_count < 1 || t->member_count > 4 || t->align == 1 || t->size > 32)
        return false;
    size_t one = 0;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if ((m->tag != TYPE_USER_0 && !(m->base && zero_cc_type_is_vector(m->base))) ||
            m->is_complex || m->is_bitfield ||
            (m->size != 8 && m->size != 16) || (one && m->size != one))
            return false;
        one = m->size;
    }
    if (!one || t->size != one * t->member_count) return false;
    if (elem_out) *elem_out = 8;
    if (leaves_out) *leaves_out = (unsigned)(t->size / 8);
    return true;
}

/* RV32 ILP32D fixed signatures pass an ordinary single-float
 * struct as its binary32 field. Only this shape is enabled here. */
static inline bool zc_rv32_f32_record_type(const ZeroCCType *t) {
    unsigned elem = 0;
    return t && t->tag == TYPE_STRUCT && t->members && t->member_count == 1 &&
           t->members[0].tag == TYPE_FLOAT && t->size == 4 && t->align == 4 &&
           zc_a32_hfa_ret_leaves(t, &elem) == 1 && elem == 4;
}

/* Sprint 1022: RISC-V32 ilp32d two-FP-leaf struct (psABI): exactly
 * two homogeneous float/double leaves travel in two fa registers
 * for argument and return, beating the >2*XLEN by-reference rule
 * for struct{double,double}. Other shapes use their own ABI paths. */
static inline bool zc_rv32_fp_pair_type(const ZeroCCType *t, unsigned *elem_out) {
    unsigned elem = 0, leaves = 0;
    if (!zc_a32_hfa_return_type(t, &elem, &leaves) || leaves != 2) return false;
    if (elem_out) *elem_out = elem;
    return true;
}

/* ILP32D: a record with FP fields that returns in registers. */
static inline bool zc_rv32_fp_return_type(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (c->tgt.no_fpu && c->tgt.soft_float_ok) return false;
    if (!c->sem_ctx || t->tag != TYPE_STRUCT || t->size > 16) return false;
    return zc_rv64_fp_record(zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t), 4).n != 0;
}

#endif
