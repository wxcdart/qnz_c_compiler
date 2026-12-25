/* Shared ABI value layouts for lowering at calls, returns and va_list boundaries. */
#ifndef ZERO_CC_IR_LOWERING_ABI_VALUE_LAYOUT_H
#define ZERO_CC_IR_LOWERING_ABI_VALUE_LAYOUT_H

#include "zero_cc/semantic/type.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/ir/lowering/a64_var_hfa.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/fp_record_shape.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/types/symbols.h"

/* LP64D has two XLEN words for a scalar quad. A fixed argument may
 * split between the last GPR and the stack. An anonymous argument is
 * either an even register pair or an aligned pair entirely on stack. */
typedef struct {
    int skipped_gp;
    int gp_first, gp_words, stack_first;
} ZcRv64QuadArg;

static inline ZcRv64QuadArg zc_rv64_quad_arg(int *gp, int *stack, int cap, bool unnamed) {
    int skipped = unnamed && *gp < cap && (*gp & 1) ? 1 : 0;
    *gp += skipped;
    int left = cap - *gp;
    int gp_words = left <= 0 ? 0 : left == 1 ? 1 : 2;
    if (!gp_words) *stack = (*stack + 1) & ~1;
    ZcRv64QuadArg result = {skipped && gp_words, *gp, gp_words, *stack};
    *gp += gp_words;
    *stack += 2 - gp_words;
    return result;
}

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
    ZC_CX_RET_RV_QUAD_SRET,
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
    if (part == 16 && (c->tgt.isa == ISA_RISCV64 || zc_rv32_scalar_quad(c)))
        l.result = ZC_CX_RET_RV_QUAD_SRET;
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

/* RV32 psABI requires both FP registers for a named complex double.
 * A variadic signature cannot split one named half onto the stack and
 * still put unnamed values in the GP suffix: its native cursor is linear. */
static inline bool zc_rv32_va_named_cx_ref(const ZeroCCCompiler *c, size_t part,
                                          bool variadic, int fp_left) {
    return c->tgt.isa == ISA_RISCV32 && variadic && part == 8 && fp_left < 2;
}

static inline ZcComplexArgRoute zc_complex_arg_route(const ZeroCCCompiler *c, ZcComplexLayout l,
                                                    bool nested, bool anonymous, int fp_left) {
    if (!l.floating) return ZC_CX_ARG_DEFAULT;
    const size_t part = l.part_bytes;
    if (c->tgt.isa == ISA_RISCV32 &&
        ((anonymous && part >= 8) || zc_rv_cx_quad_storage(c, part)))
        return ZC_CX_ARG_RV32_REF;
    if (c->tgt.isa == ISA_RISCV64 && zc_rv_cx_quad_storage(c, part))
        return ZC_CX_ARG_RV64_QUAD_REF;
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

typedef struct {
    unsigned lanes;
    unsigned lane_bytes;
} ZcRv64F32Pair;

static inline ZcRv64F32Pair zc_rv64_f32_pair_layout(void) {
    return (ZcRv64F32Pair){ .lanes = 2, .lane_bytes = 4 };
}

/* RV64 qualifies actual leaves, not overlapping union alternatives. This
 * handles the two contiguous binary32 fields of an eight-byte record only. */
static inline bool zc_rv64_f32_leaves(const TypeInfo *t, unsigned *lanes, unsigned depth) {
    if (!t || !depth) return false;
    ZcRv64F32Pair layout = zc_rv64_f32_pair_layout();
    if (t->kind == TYPE_KIND_FLOAT && !t->is_decimal && type_size(t) == layout.lane_bytes)
        return ++*lanes <= layout.lanes;
    if (t->kind == TYPE_KIND_ARRAY && !t->details.array.is_vla &&
        t->details.array.count > 0 && t->details.array.count <= layout.lanes) {
        for (size_t i = 0; i < t->details.array.count; ++i)
            if (!zc_rv64_f32_leaves(t->details.array.base, lanes, depth - 1)) return false;
        return true;
    }
    if (t->kind != TYPE_KIND_STRUCT || t->details.record.is_vla_struct || !t->details.record.fields)
        return false;
    unsigned initial = *lanes;
    for (size_t i = 0; i < t->details.record.field_count; ++i) {
        const struct StructField *f = &t->details.record.fields[i];
        if (f->is_bitfield || f->is_flexible || f->offset != layout.lane_bytes * (*lanes - initial) ||
            !zc_rv64_f32_leaves(f->type, lanes, depth - 1)) return false;
    }
    return *lanes > initial && type_size(t) == layout.lane_bytes * (*lanes - initial);
}

static inline ZcRv64F32Pair zc_rv64_f32_pair_type(const TypeInfo *t) {
    ZcRv64F32Pair layout = zc_rv64_f32_pair_layout();
    unsigned lanes = 0;
    if (!t || t->kind != TYPE_KIND_STRUCT || type_size(t) != layout.lanes * layout.lane_bytes ||
        !zc_rv64_f32_leaves(t, &lanes, 16) || lanes != layout.lanes)
        return (ZcRv64F32Pair){0};
    return layout;
}

/* Placement remains target-owned: A64 overflows the whole group to the
 * stack; RV64 falls back to the ordinary integer aggregate path. */
typedef enum { ZC_HFA_NONE, ZC_HFA_A64, ZC_HFA_RV64, ZC_HFA_RV32, ZC_HFA_A32_RETURN } ZcHfaRoute;
typedef enum {
    ZC_HFA_NO_USE,
    ZC_HFA_FIXED_ARG,
    ZC_HFA_VAR_RECORD,
    ZC_HFA_RV32_NAMED_VAR_F32_PAIR,
    ZC_HFA_NAMED_COMPLEX,
    ZC_HFA_VA_ARG,
    ZC_HFA_FIXED_RETURN,
} ZcHfaUse;

typedef struct {
    ZcHfaRoute route;
    unsigned lane_bytes, lanes;
    unsigned stack_slots, stack_alignment_slots;
} ZcHfaLayout;

static inline ZcA64VarHfa zc_hfa_a64_placement(ZcHfaLayout hfa) {
    return (ZcA64VarHfa){hfa.lane_bytes, hfa.lanes, hfa.stack_slots, hfa.stack_alignment_slots};
}

/* Fixed return lane-width table. A 2-byte half HFA is ineligible on all
 * of these targets; that exclusion does not apply to argument layouts. */
static inline bool zc_hfa_return_width(ZcHfaRoute route, unsigned lane_bytes) {
    switch (route) {
    case ZC_HFA_A32_RETURN: return lane_bytes == 4 || lane_bytes == 8;
    case ZC_HFA_A64: return lane_bytes == 4 || lane_bytes == 8;
    case ZC_HFA_RV64: return lane_bytes == 4;
    default: return false;
    }
}


/* Sprint 1022: RV32 ilp32d two same-width FP leaves (float or double)
 * pass/return in fa0/fa1 at fixed boundaries. */
static inline bool zc_rv32_fp_leaves(const TypeInfo *t, unsigned *elem,
                                     unsigned *lanes, unsigned depth) {
    if (!t || !depth) return false;
    if ((t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE) &&
        !t->is_decimal && (type_size(t) == 4 || type_size(t) == 8)) {
        if (!*elem) *elem = (unsigned)type_size(t);
        if ((unsigned)type_size(t) != *elem) return false;
        return ++*lanes <= 2;
    }
    if (t->kind != TYPE_KIND_STRUCT || t->details.record.is_vla_struct ||
        !t->details.record.fields) return false;
    unsigned initial = *lanes;
    for (size_t i = 0; i < t->details.record.field_count; ++i) {
        const struct StructField *f = &t->details.record.fields[i];
        if (f->is_bitfield || f->is_flexible ||
            !zc_rv32_fp_leaves(f->type, elem, lanes, depth - 1)) return false;
    }
    return *lanes > initial;
}

static inline bool zc_rv32_fp_record_fits(ZcHfaLayout layout, int used, int limit) {
    return layout.route == ZC_HFA_RV32 && used + (int)layout.lanes <= limit;
}

static inline ZcHfaLayout zc_hfa_layout_ti(const ZeroCCCompiler *c, const TypeInfo *type,
                                          ZcHfaUse use) {
    if (use == ZC_HFA_NO_USE) return (ZcHfaLayout){0};
    ZcHfaLayout l = {0};
    if (c->tgt.isa == ISA_AARCH64) {
        ZcA64VarHfa hfa;
        if (use == ZC_HFA_VA_ARG) hfa = zc_a64_var_hfa_type(type);
        else {
            ZcA64HfaUse a64_use = use == ZC_HFA_NAMED_COMPLEX ? ZC_A64_HFA_COMPLEX_OBJECT :
                                 use == ZC_HFA_VAR_RECORD ? ZC_A64_HFA_VARIADIC_RECORD :
                                 use == ZC_HFA_FIXED_ARG ? ZC_A64_HFA_FIXED_ARGUMENT :
                                 ZC_A64_HFA_FIXED_PAIR;
            hfa = zc_a64_hfa_classify(type, a64_use);
        }
        if (hfa.lanes)
            l = (ZcHfaLayout){ ZC_HFA_A64, hfa.lane_bytes, hfa.lanes,
                               hfa.stack_slots, hfa.stack_alignment_slots };
    } else if (c->tgt.isa == ISA_RISCV64 && (use == ZC_HFA_FIXED_ARG || use == ZC_HFA_FIXED_RETURN)) {
        ZcRv64F32Pair pair = zc_rv64_f32_pair_type(type);
        if (pair.lanes) l = (ZcHfaLayout){ .route = ZC_HFA_RV64, .lane_bytes = pair.lane_bytes,
                                           .lanes = pair.lanes };
    } else if (c->tgt.isa == ISA_RISCV32 && use == ZC_HFA_RV32_NAMED_VAR_F32_PAIR) {
        if (zc_flat_fp_struct(type, TYPE_KIND_FLOAT, 4, 2))
            l = (ZcHfaLayout){ .route = ZC_HFA_RV32, .lane_bytes = 4, .lanes = 2 };
    } else if (c->tgt.isa == ISA_RISCV32 && use == ZC_HFA_FIXED_ARG &&
               type && type->kind == TYPE_KIND_STRUCT) {
        unsigned elem = 0, lanes = 0;
        if (zc_flat_fp_struct(type, TYPE_KIND_FLOAT, 4, 1))
            l = (ZcHfaLayout){ .route = ZC_HFA_RV32, .lane_bytes = 4, .lanes = 1 };
        else if (zc_rv32_fp_leaves(type, &elem, &lanes, 16) && lanes == 2 &&
                 type_size(type) == elem * 2)
            l = (ZcHfaLayout){ .route = ZC_HFA_RV32, .lane_bytes = elem, .lanes = lanes };
    }
    if (use == ZC_HFA_FIXED_RETURN && !zc_hfa_return_width(l.route, l.lane_bytes))
        return (ZcHfaLayout){0};
    return l;
}

static inline ZcHfaUse zc_hfa_call_use(const ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                       bool variadic, bool named) {
    if (fn && fn->is_nested) return ZC_HFA_NO_USE;
    if (c->tgt.isa == ISA_AARCH64) return variadic ? ZC_HFA_VAR_RECORD : ZC_HFA_FIXED_ARG;
    if (c->tgt.isa == ISA_RISCV32 && variadic && named) return ZC_HFA_RV32_NAMED_VAR_F32_PAIR;
    if ((c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) && !variadic) return ZC_HFA_FIXED_ARG;
    return ZC_HFA_NO_USE;
}

static inline ZcHfaLayout zc_hfa_named_layout(const ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                             const ZeroCCSym *sym) {
    ZcHfaUse use = zc_hfa_call_use(c, fn, fn->is_variadic, true);
    const ZeroCCType *t = &sym->type;
    if (use == ZC_HFA_NO_USE || !c->sem_ctx) return (ZcHfaLayout){0};
    if (c->tgt.isa == ISA_AARCH64 && zero_cc_type_is_complex(t)) use = ZC_HFA_NAMED_COMPLEX;
    else if (use == ZC_HFA_FIXED_ARG && c->tgt.isa == ISA_AARCH64 &&
             t->tag != TYPE_STRUCT && t->tag != TYPE_UNION)
        return (ZcHfaLayout){0};
    else if (use == ZC_HFA_FIXED_ARG && c->tgt.isa != ISA_AARCH64 && (t->tag != TYPE_STRUCT ||
             (t->size != 8 &&
              !(c->tgt.isa == ISA_RISCV32 && (t->size == 4 || t->size == 16)))))
        return (ZcHfaLayout){0};
    else if (use == ZC_HFA_RV32_NAMED_VAR_F32_PAIR && (t->tag != TYPE_STRUCT || t->size != 8))
        return (ZcHfaLayout){0};
    else if (use == ZC_HFA_VAR_RECORD && t->tag != TYPE_STRUCT && t->tag != TYPE_UNION)
        return (ZcHfaLayout){0};
    return zc_hfa_layout_ti(c, zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t), use);
}

static inline ZcHfaLayout zc_hfa_fixed_pair_result(const ZeroCCCompiler *c, const ZeroCCType *t,
                                                   bool variadic, bool nested) {
    if (variadic || nested || (c->tgt.isa != ISA_AARCH64 && c->tgt.isa != ISA_RISCV64) ||
        !c->sem_ctx || t->tag != TYPE_STRUCT ||
        (t->size != 8 && !(c->tgt.isa == ISA_AARCH64 && t->size == 16))) return (ZcHfaLayout){0};
    return zc_hfa_layout_ti(c, zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, *t), ZC_HFA_FIXED_RETURN);
}

/* Preserve A32's separate frontend type query and the caller's rules about
 * when a fixed return may use VFP. Do not replace its trampoline query. */
static inline ZcHfaLayout zc_hfa_a32_result(const ZeroCCCompiler *c, const ZeroCCType *t) {
    unsigned lane_bytes, lanes;
    if (!zc_a32_hfa_return(c, t, &lane_bytes, &lanes) ||
        !zc_hfa_return_width(ZC_HFA_A32_RETURN, lane_bytes)) return (ZcHfaLayout){0};
    return (ZcHfaLayout){ .route = ZC_HFA_A32_RETURN, .lane_bytes = lane_bytes, .lanes = lanes };
}

/* Scalar payloads up to one 64-bit unit. The word count describes the
 * payload in XLEN-sized words, not whether it uses GPR or FP placement. */
typedef struct {
    unsigned value_bytes, words;
    bool floating;
} ZcScalarLayout;

static inline ZcScalarLayout zc_scalar_layout(const ZeroCCCompiler *c, unsigned bytes, bool fp) {
    return (ZcScalarLayout){ bytes, bytes == 8 && zc_target_is_32bit(c) ? 2u : 1u, fp };
}

static inline ZcScalarLayout zc_scalar_layout_zt(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (!t) return (ZcScalarLayout){0};
    if (t->tag == TYPE_INT64 || t->tag == TYPE_UINT64) return zc_scalar_layout(c, 8, false);
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE)
        return zc_scalar_layout(c, t->tag == TYPE_FLOAT ? 4 : 8, true);
    return (ZcScalarLayout){0};
}

static inline bool zc_scalar_i64_pair(const ZeroCCCompiler *c, const ZeroCCType *t) {
    ZcScalarLayout scalar = zc_scalar_layout_zt(c, t);
    return scalar.words == 2 && !scalar.floating;
}

/* Preserve the AST's unpromoted width and the existing wide-float
 * fallback. A struct or union is handled by the separate aggregate path. */
static inline ZcScalarLayout zc_scalar_va_layout(const ZeroCCCompiler *c, const TypeInfo *t, bool fp) {
    bool wide = t && ((fp && t->kind == TYPE_KIND_DOUBLE) ||
                      (type_size(t) == 8 && t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION));
    return zc_scalar_layout(c, wide ? 8 : 4, fp);
}

typedef struct {
    int gpr, gpr_words, stack;
} ZcScalarPair;

/* A named RV32 scalar pair may straddle a7; a fully spilled scalar pair
 * keeps its 8-byte stack alignment (unlike a two-word aggregate). */
static inline ZcScalarPair zc_scalar_arg32_pair(const ZeroCCCompiler *c, bool rv32_named,
                                               int cap, int *gp, int *stack) {
    if (c->tgt.isa == ISA_RISCV32 && cap == ABI32_RV32_CORE_REGS) {
        Abi32Rv32Pair p = rv32_named ? abi32_rv32_take_named_scalar_pair(gp, stack)
                                    : abi32_rv32_take_pair(gp, stack, 1);
        return (ZcScalarPair){p.gpr, p.gpr_words, p.stack};
    }
    if (c->tgt.isa == ISA_AARCH32 && cap == 4) {
        Abi32A32Pair p = abi32_a32_take_i64_pair(gp, stack);
        return (ZcScalarPair){p.gpr, p.gpr >= 0 ? 2 : 0, p.stack};
    }
    /* Keep the cursor rules when a consumer supplies a nonstandard cap. */
    int g = rv32_named ? *gp : abi32_a32_even_word(*gp);
    if (g + 1 < cap) {
        *gp = g + 2;
        return (ZcScalarPair){g, 2, -1};
    }
    if (rv32_named && g < cap) {
        *gp = cap;
        return (ZcScalarPair){g, 1, (*stack)++};
    }
    if (!rv32_named) *gp = cap;
    int first = abi32_a32_even_word(*stack);
    *stack = first + 2;
    return (ZcScalarPair){-1, 0, first};
}

/* Whole aggregate groups keep their payload width, slot rounding and
 * alignment separate from the cursor that assigns their location. */
typedef struct {
    size_t unit_bytes, units, slot_align_bytes;
} ZcGroupLayout;

static inline ZcGroupLayout zc_group_layout(size_t bytes, size_t align, size_t unit) {
    return (ZcGroupLayout){unit, (bytes + unit - 1) / unit, align > unit ? align : unit};
}

static inline bool zc_group_uses_a32_vfp(const ZeroCCCompiler *c, const ZeroCCType *params,
                                         size_t count, bool variadic) {
    return c->tgt.isa == ISA_AARCH32 && !variadic && zc_a32_group_signature(params, count);
}

/* A hidden result location can consume argument slot zero or use a
 * dedicated register. Keep that distinction independent of payload size. */
typedef struct {
    bool indirect, caller_buffer_result;
    unsigned reserved_gp;
    int save_index;
} ZcGroupResult;

static inline ZcGroupResult zc_group_result(const ZeroCCCompiler *c, bool indirect) {
    if (!indirect) return (ZcGroupResult){0};
    bool consumes_arg0 = zc_target_sret_consumes_arg0(c);
    return (ZcGroupResult){true, !consumes_arg0, consumes_arg0 ? 1u : 0u,
                           consumes_arg0 ? 0 : zc_target_sret_gpr(c)};
}

static inline ZcGroupResult zc_group_decl_result(const ZeroCCCompiler *c, const ZeroCCType *t,
                                                 bool ms_abi, bool variadic) {
    ZcGroupResult result = zc_group_result(c, zero_cc_abi_type_uses_sret_var(c, t, ms_abi, variadic));
    if (result.indirect && !result.caller_buffer_result && zc_a32_fixed_union8_sret(c, t, variadic))
        result.caller_buffer_result = true;
    return result;
}

static inline ZcGroupResult zc_group_current_result(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return zc_group_result(c, zero_cc_abi_type_uses_sret(c, t));
}

/* Distinguish a single AArch64 D/Q lane from an AArch32 D-register
 * pair, even when the total payload widths are the same. */
typedef struct {
    ZcShortVectorLane lane;
    unsigned bytes, lane_bytes, lanes;
    bool core_result;
} ZcShortVectorLayout;

static inline ZcShortVectorLayout zc_short_vector_layout(const ZeroCCCompiler *c,
                                                        const ZeroCCType *type, bool result) {
    ZcShortVectorLane lane = zc_abi_short_vector_lane(c, type, result);
    switch (lane) {
    case ZC_SHORT_VEC_A64_D: return (ZcShortVectorLayout){lane, 8, 8, 1, false};
    case ZC_SHORT_VEC_A64_Q: return (ZcShortVectorLayout){lane, 16, 16, 1, false};
    case ZC_SHORT_VEC_A32_D0_D1_RETURN: return (ZcShortVectorLayout){lane, 16, 8, 2, false};
    default: return (ZcShortVectorLayout){0};
    }
}

static inline ZcShortVectorLayout zc_short_vector_result(const ZeroCCCompiler *c,
                                                        const ZeroCCType *type, bool variadic) {
    ZcShortVectorLayout layout = zc_short_vector_layout(c, type, true);
    if (layout.lane == ZC_SHORT_VEC_A32_D0_D1_RETURN && variadic) {
        layout.core_result = true;
        layout.lane_bytes = 4;
        layout.lanes = 4;
    }
    return layout;
}

#endif
