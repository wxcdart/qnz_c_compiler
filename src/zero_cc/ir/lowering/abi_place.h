#ifndef ZERO_CC_LOWERING_ABI_PLACE_H
#define ZERO_CC_LOWERING_ABI_PLACE_H

/* Return placement (Joint 11): where a struct, union or vector result goes.
 *
 * A return path asks here and then emits; it does not test the target or the
 * type's shape itself. The per-target predicates this calls move here as
 * Joint 11 slices D to G take each target. Include after
 * zero_cc/ir/lowering/internal.h. */

typedef enum {
    ZC_RET_HIDDEN_PTR,      /* copied through the caller's result pointer     */
    ZC_RET_X87,             /* x86-64: ST0                                    */
    ZC_RET_A32_HFA,         /* AArch32: s0-s3 / d0-d3                         */
    ZC_RET_RV32_F32,        /* RV32: one-float record in fa0                  */
    ZC_RET_RV32_FP_PAIR,    /* RV32: two FP leaves in fa0/fa1                 */
    ZC_RET_A32_D0,          /* AArch32: 8-byte vector in d0                   */
    ZC_RET_GP_WORD,         /* one integer register                           */
    ZC_RET_GP32_PAIR,       /* 32-bit targets: 5-8 bytes in two words         */
    ZC_RET_ZMM,             /* x86-64 AVX-512: whole 64-byte vector           */
    ZC_RET_YMM,             /* x86-64 AVX: whole 32-byte vector               */
    ZC_RET_VEC128,          /* XMM0 or q0: whole 16-byte vector               */
    ZC_RET_SYSV_UNITS,      /* x86-64: 9-16 bytes with at least one SSE unit  */
    ZC_RET_GP_PAIR          /* 9-16 bytes in two integer registers            */
} ZcRetPlaceKind;

typedef struct {
    ZcRetPlaceKind kind;
    bool unit_fp[2];        /* ZC_RET_SYSV_UNITS: which 8-byte unit is SSE    */
} ZcRetPlace;

/* `t` is the returned value's type, `fn` the function returning it. */
static inline ZcRetPlace zc_abi_place_return(ZeroCCCompiler *c, const ZeroCCType *t,
                                             const ZeroCCFunction *fn) {
    ZcRetPlace p = { ZC_RET_HIDDEN_PTR, { false, false } };
    bool fixed = fn && !fn->is_variadic;
    /* Sprint 527: struct { long double x; } returns in ST0. */
    if (fn && !fn->is_ms_abi && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
        zc_abi_struct_x87_return(&fn->return_type)) {
        p.kind = ZC_RET_X87;
        return p;
    }
    if (fn && zc_group_current_result(c, &fn->return_type).indirect) return p;

    if (fixed && zc_hfa_a32_result(c, t).lanes) p.kind = ZC_RET_A32_HFA;
    else if (fixed && !fn->is_nested && zc_rv32_f32_record_result(c, &fn->return_type))
        p.kind = ZC_RET_RV32_F32;
    else if (zc_rv32_fp_pair(c, t, NULL)) p.kind = ZC_RET_RV32_FP_PAIR;
    else if (c->tgt.isa == ISA_AARCH32 && fixed && zero_cc_type_is_vector(t) && t->size == 8)
        p.kind = ZC_RET_A32_D0; /* Sprint 1022: matches its argument placement. */
    else if (zc_target_is_32bit(c) && t->size > 4 && t->size <= 8) p.kind = ZC_RET_GP32_PAIR;
    else if (t->size <= 8) p.kind = ZC_RET_GP_WORD;
    else if (zero_cc_abi_vec512_in_zmm_cur(c, t)) p.kind = ZC_RET_ZMM;
    else if (zero_cc_abi_vec256_in_ymm_cur(c, t)) p.kind = ZC_RET_YMM;
    else if (t->tag == TYPE_USER_0 && t->size == 16 && zero_cc_type_is_vector(t) &&
             (zc_target_traits(c)->pass_large_struct_by_value_on_stack ||
              zc_short_vector_layout(c, t, true).lane == ZC_SHORT_VEC_A64_Q))
        p.kind = ZC_RET_VEC128;
    else if (t->size <= 16) {
        p.kind = ZC_RET_GP_PAIR;
        if (zc_target_traits(c)->struct_units_split_fp) {
            p.unit_fp[0] = zc_struct_unit_is_fp(t, 0);
            p.unit_fp[1] = zc_struct_unit_is_fp(t, 1);
            if (p.unit_fp[0] || p.unit_fp[1]) p.kind = ZC_RET_SYSV_UNITS;
        }
    }
    return p;
}

#endif /* ZERO_CC_LOWERING_ABI_PLACE_H */
