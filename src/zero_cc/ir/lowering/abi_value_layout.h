/* Complex ABI value layout. This describes the lanes and representation at
 * the call boundary, not the register or stack position of a value. */
#ifndef ZERO_CC_IR_LOWERING_ABI_VALUE_LAYOUT_H
#define ZERO_CC_IR_LOWERING_ABI_VALUE_LAYOUT_H

#include "zero_cc/semantic/type.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/types/symbols.h"

typedef enum {
    ZC_CX_ARG_DEFAULT,
    ZC_CX_ARG_A64_HFA,
    ZC_CX_ARG_RV64_FP,
    ZC_CX_ARG_RV64_GP,
    ZC_CX_ARG_RV64_QUAD_REF,
    ZC_CX_ARG_RV32_REF,
} ZcComplexArgRoute;

typedef enum {
    ZC_CX_RET_DEFAULT,
    ZC_CX_RET_PACKED_F32,
    ZC_CX_RET_A32_SPAIR,
    ZC_CX_RET_A64_QUAD,
    ZC_CX_RET_RV64_QUAD_SRET,
} ZcComplexReturnKind;

typedef struct {
    size_t part_bytes;
    size_t object_bytes;
    unsigned fp_units;
    unsigned int_pair_offset; /* Zero if an integer result fits one register. */
    bool floating;
    ZcComplexReturnKind result;
} ZcComplexLayout;

static inline ZcComplexLayout zc_complex_layout(const ZeroCCCompiler *c, size_t part,
                                                size_t object, bool floating) {
    ZcComplexLayout l = { .part_bytes = part, .object_bytes = object ? object : 2 * part,
                          .floating = floating };
    if (!floating) {
        if (l.object_bytes > 8) l.int_pair_offset = 8;
        else if (l.object_bytes == 8 && zc_target_is_32bit(c)) l.int_pair_offset = 4;
        return l;
    }
    l.fp_units = part == 4 && zc_target_complex_float_in_single_fp_reg(c) ? 1 : 2;
    if (part == 4 && c->tgt.isa == ISA_X86_64) l.result = ZC_CX_RET_PACKED_F32;
    if (part == 4 && c->tgt.isa == ISA_AARCH32) l.result = ZC_CX_RET_A32_SPAIR;
    if (part == 16 && c->tgt.isa == ISA_AARCH64) l.result = ZC_CX_RET_A64_QUAD;
    if (part == 16 && c->tgt.isa == ISA_RISCV64) l.result = ZC_CX_RET_RV64_QUAD_SRET;
    return l;
}

/* A return has a declared object size. Some target-local return paths also
 * recognize the long-double marker without a scalar FLOAT or DOUBLE tag. */
static inline ZcComplexLayout zc_complex_result_layout(const ZeroCCCompiler *c,
                                                       const ZeroCCType *type,
                                                       bool recognize_ld_marker) {
    const ZeroCCType *el = type->base;
    bool fp = zero_cc_type_is_floating(el) || (el && recognize_ld_marker && el->is_long_double);
    size_t part = el && el->size ? el->size : (fp ? 8 : 4);
    return zc_complex_layout(c, part, type->size, fp);
}

static inline ZcComplexArgRoute zc_complex_rv64_arg_route(size_t part, bool anonymous,
                                                         int fp_left) {
    if (part == 16) return ZC_CX_ARG_RV64_QUAD_REF;
    if (part == 4 || part == 8)
        return anonymous || fp_left < 2 ? ZC_CX_ARG_RV64_GP : ZC_CX_ARG_RV64_FP;
    return ZC_CX_ARG_DEFAULT;
}

static inline unsigned zc_complex_rv64_gp_words(size_t part) {
    return part == 8 ? 2 : 1;
}

static inline ZcComplexArgRoute zc_complex_arg_route(const ZeroCCCompiler *c, ZcComplexLayout l,
                                                    bool nested, bool anonymous, int fp_left) {
    if (!l.floating) return ZC_CX_ARG_DEFAULT;
    const size_t part = l.part_bytes;
    if (c->tgt.isa == ISA_RISCV32 && anonymous && part >= 8) return ZC_CX_ARG_RV32_REF;
    if (nested) return ZC_CX_ARG_DEFAULT;
    if (c->tgt.isa == ISA_RISCV64) return zc_complex_rv64_arg_route(part, anonymous, fp_left);
    if (c->tgt.isa == ISA_AARCH64 && (part == 2 || part == 4 || part == 8 || part == 16))
        return ZC_CX_ARG_A64_HFA;
    return ZC_CX_ARG_DEFAULT;
}

static inline size_t zc_complex_call_part(const ZeroCCType *formal_elem,
                                         const TypeInfo *actual_elem) {
    return formal_elem && formal_elem->size ? formal_elem->size :
           actual_elem ? type_size(actual_elem) : 8;
}

/* The formal parameter sets the ABI width; reading a complex source uses
 * the source width. Half elements are HFA lanes only for typed A64 calls. */
static inline ZcComplexLayout zc_complex_call_layout(const ZeroCCCompiler *c,
                                                     const ZeroCCType *formal_elem,
                                                     const TypeInfo *actual_elem) {
    size_t part = zc_complex_call_part(formal_elem, actual_elem);
    bool fp = formal_elem ? (zero_cc_type_is_floating(formal_elem) ||
               (c->tgt.isa == ISA_AARCH64 && (formal_elem->is_half || formal_elem->is_bf16))) :
              actual_elem ? type_is_floating(actual_elem) : true;
    if (fp && part != 2 && part != 4 && part != 8 && part != 16) part = 8;
    if (!fp && part != 1 && part != 2 && part != 4 && part != 8) part = 4;
    return zc_complex_layout(c, part, 0, fp);
}

#endif
