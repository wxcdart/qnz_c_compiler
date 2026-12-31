/* RV32 ILP32D record parameters of nested functions. A nested function
 * takes records as the psABI says when its stub can forward them, so a call
 * through a pointer (which cannot know the callee is nested) agrees with a
 * direct call. */
#ifndef ZERO_CC_ISA_RV32_TRAMP_RECORD_H
#define ZERO_CC_ISA_RV32_TRAMP_RECORD_H

#include "zero_cc/common/arena.h"
#include "zero_cc/ir/lowering/rv64_fp_record.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/type_info.h"

/* Whether every parameter is a shape the RV32 stub plan can place. A
 * function without captures has no stub. */
static inline bool zc_rv32_nested_forwards(const ZeroCCFunction *nf) {
    if (!nf->nested_captured_count) return true;
    if (nf->is_variadic || nf->goto_pair_count || !nf->param_types ||
        nf->param_count < nf->nested_captured_count) return false;
    for (size_t i = 0; i < nf->nested_captured_count; i++)
        if (!nf->nested_capture_byref || !nf->nested_capture_byref[i]) return false;
    for (size_t i = nf->nested_captured_count; i < nf->param_count; i++) {
        const ZeroCCType *t = &nf->param_types[i];
        if (t->is_complex || t->is_decimal || t->is_float128) return false;
        /* Vectors: one pointer word above 8 bytes, else one or two words. */
        if (t->tag == TYPE_PTR || zero_cc_type_is_vector(t)) continue;
        if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && !t->is_vla_struct) continue;
        if ((t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) && !t->is_long_double &&
            (t->size == 4 || t->size == 8)) continue;
        if (zero_cc_type_is_integer(t) && t->size <= 8) continue;
        return false;
    }
    return true;
}

static inline ZcRv64FpRec zc_rv32_tramp_fp_record(const ZeroCCType *t) {
    ZcRv64FpRec rec = {0};
    if (t->tag != TYPE_STRUCT || t->size > 16) return rec;
    Arena *scratch = arena_create(4096);
    if (!scratch) return rec;
    zero_cc_t2ti_memo_reset();
    rec = zc_rv64_fp_record(zero_cc_type_to_typeinfo(scratch, *t), 4);
    zero_cc_t2ti_memo_reset();
    arena_destroy(scratch);
    return rec;
}

#endif
