/* Sprint 830: AArch32 HFA return classification, shared by lowering
 * (abi_classify.h) and the nested trampoline stub (tramp_stub.h). */
#ifndef ZERO_CC_IR_HFA_RETURN_H
#define ZERO_CC_IR_HFA_RETURN_H

#include <stdbool.h>
#include <stddef.h>
#include "zero_cc/types/types.h"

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
        if (m->is_bitfield || m->sso_be || m->is_complex || m->is_long_double ||
            m->is_float128 || m->is_decimal || m->is_flexible || m->is_half || m->is_bf16)
            return 0;
        unsigned e = 0, n = 1;
        if (m->tag == TYPE_FLOAT && m->size == 4) e = 4;
        else if (m->tag == TYPE_DOUBLE && m->size == 8) e = 8;
        else if (m->tag == TYPE_STRUCT && m->base) {
            n = zc_a32_hfa_ret_leaves(m->base, &e);
            if (!n || m->size != (size_t)e * n) return 0;
        } else return 0;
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

#endif
