/* Trampoline stub support - shared unit model (Phase 3b cross-ISA port)
 *
 * A capturing nested function's mangled symbol has the hidden capture
 * parameters in its ABI, so calls through a function pointer must go
 * through a trampoline stub (see the per-ISA emitters:
 * zero_cc_x86_emit_tramp_stub, zero_cc_aarch64_emit_tramp_stub,
 * zero_cc_riscv_emit_tramp_stub). The stub takes the USER arguments,
 * loads the captures from the static ctx object and re-places everything
 * in the real function's argument slots.
 *
 * The unit model below MUST match the prologue's param-save stream
 * (lowering/core.c) and the caller-side marshalling (lowering/call.c):
 *   - float/double          : 1 FP unit (complex: 2 consecutive FP units)
 *   - struct/union > 16B    : 1 GPR unit (hidden pointer convention)
 *   - struct/union 9..16B   : 2 GPR units (8-byte chunks)
 *   - vector args           : 8-byte chunks (GPR units), never hidden ptr
 *   - everything else       : 1 GPR unit
 *
 * The >16B hidden-pointer rule (zerocc's own convention, see
 * lowering/call.c "big_struct_ptr_conv") is what the real nested
 * function's prologue expects for its struct captures/params, so the
 * stub must use it too - a 17..32B struct capture is copied into the
 * stub's frame and its address is passed.
 */
#ifndef ZERO_CC_ISA_TRAMP_STUB_H
#define ZERO_CC_ISA_TRAMP_STUB_H

#include <stdint.h>
#include "zero_cc/types/types.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/hfa_return.h"
#include "zero_cc/ir/lowering/x87_ld_layout.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/ir/lowering/sysv_eightbyte.h"
#include "zero_cc/ir/lowering/sysv_place.h"
#include "zero_cc/isa/rv32_tramp_record.h"

/* Hard cap on the total units (sret + captures + user params) a stub
 * can re-marshal; AArch32 VFP-group stubs count 4-byte words (Sprint
 * 750), other stubs 8-byte units. Checked at registration time so an
 * overflowing nested function falls back to the "no trampoline"
 * diagnostic instead of a truncated stub. */
#define ZERO_CC_TRAMP_MAX_UNITS 64

/* Eight entry GPR slots precede a full-width, eight-byte FP save. */
static inline int zero_cc_riscv_tramp_fp_save_offset(int gpr_size) {
    return 8 * gpr_size + 8;
}

static inline bool zero_cc_tramp_unit_is_fp(const ZeroCCType *t) {
    /* Sprint 1493: scalar halves use the FP stream (Sprint 1478). */
    if ((t->is_half || t->is_bf16) && t->size == 2 && !t->is_complex) return true;
    return (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE);
}

static inline bool zc_tramp_is_quad_cx(const ZeroCCType *t) {
    return t && t->is_complex && t->tag == TYPE_DOUBLE &&
           ((t->base && t->base->size == 16) || t->size == 32);
}

static inline bool zc_tramp_is_quad_scalar(const ZeroCCType *t) {
    return t && !t->is_complex && t->tag == TYPE_DOUBLE &&
           (t->is_float128 || t->is_long_double) && t->size == 16;
}

static inline bool zc_tramp_is_f32_cx(const ZeroCCType *t) {
    return t && t->is_complex && t->tag == TYPE_FLOAT;
}

static inline bool zero_cc_tramp_unit_is_fp_isa(const ZeroCCType *t, ZeroCCISA isa) {
    if ((isa == ISA_RISCV64 || isa == ISA_RISCV32) &&
        (zc_tramp_is_quad_cx(t) || zc_tramp_is_quad_scalar(t))) return false;
    return zero_cc_tramp_unit_is_fp(t);
}

/* x86-64 SysV: a _Complex _Float16 is one XMM eightbyte. */
static inline bool zc_tramp_x86_cx_half(const ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                        const ZeroCCType *t) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !nf->is_ms_abi && t->is_complex &&
           t->base && t->base->is_half;
}

/* A user parameter of a nested function: scalar float/double, or on x86-64
 * a one-word float/double record, which also arrives in an XMM register. */
static inline bool zc_tramp_param_is_fp(const ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                        const ZeroCCType *t) {
    return zero_cc_tramp_unit_is_fp_isa(t, c->tgt.isa) || zc_sysv_sse8(c, t, nf->is_ms_abi) ||
           zc_tramp_x86_cx_half(c, nf, t);
}

/* Stack words of a parameter that is MEMORY class at 16 bytes or less, else 0. */
static inline int zc_tramp_memory_words(const ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                        const ZeroCCType *t, bool ext80) {
    int words = zc_x87_tramp_stack_words(t, ext80);
    if (!words && !nf->is_ms_abi && zc_abi_sysv_unaligned_record(c, t)) return 2;
    if (!words && !nf->is_ms_abi && c->tgt.isa == ISA_X86_64 && t->size > 16 &&
        t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t))
        return (int)(t->size / 8); /* SysV without AVX: wholly in memory */
    return words;
}

/* x86-64: does this record, __int128 or _Complex double go wholly to the stack, with `gp_used` and
 * `fp_used` argument registers already taken (zc_sysv_record_spills)? A stub
 * asks once for the entry layout and once for the final one. Records with an
 * SSE unit are left to the stubs' integer-word handling. */
static inline bool zc_tramp_record_spills(const ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                          const ZeroCCType *t, int gp_used, int fp_used) {
    if (t->is_complex)
        return t->tag == TYPE_DOUBLE && !t->is_long_double && t->size == 16 &&
               zc_sysv_cx_spills(c, 8, nf->is_ms_abi, fp_used, 8);
    if ((t->tag != TYPE_STRUCT && t->tag != TYPE_UNION &&
         t->tag != TYPE_INT128 && t->tag != TYPE_UINT128) ||
        !zc_sysv_record_needs_fit(c, t->size, nf->is_ms_abi) ||
        zc_sysv_record_units(c, t).sse) return false;
    return zc_sysv_record_spills(false, false, zc_sysv_tail_empty(c, t, nf->is_ms_abi),
                                 gp_used, 6, fp_used, 8);
}

/* Number of ABI units this type occupies in the argument stream. */
static inline int zero_cc_tramp_unit_slots_isa(const ZeroCCType *t, ZeroCCISA isa) {
    if ((isa == ISA_RISCV64 || isa == ISA_RISCV32) && zc_tramp_is_quad_cx(t)) return 1;
    if (isa == ISA_RISCV64 && zc_tramp_is_quad_scalar(t)) return 2;
    if (isa == ISA_RISCV32 && zc_tramp_is_quad_scalar(t)) return 1;
    if (zero_cc_tramp_unit_is_fp(t)) return t->is_complex ? 2 : 1;
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->is_vla_struct)
        return 2; /* (hidden pointer, total size) GPR pair */
    bool is_32 = (isa == ISA_AARCH32 || isa == ISA_RISCV32);
    size_t limit = is_32 ? 8 : 16;
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
        !(t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) &&
        t->size > limit)
        return 1; /* hidden pointer convention */
    size_t w_sz = is_32 ? 4 : 8;
    size_t s = t->size ? t->size : w_sz;
    return (int)((s + w_sz - 1) / w_sz);
}

/* x86's legacy closure convention uses a pointer for values >32 B.
 * SysV x87 aggregates instead keep their complete stack object. */
static inline int zc_x86_tramp_units(const ZeroCCType *t) {
    if (zero_cc_tramp_unit_is_fp(t)) return t->is_complex ? 2 : 1;
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->is_vla_struct) return 2;
    if (t->size > 32) return 1;
    return (int)(((t->size ? t->size : 8) + 7) / 8);
}

static inline int zc_x86_tramp_total_units(const ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    bool ext80 = c->opts.ext80_long_double && !fn->is_ms_abi;
    int total = (ext80 ? zero_cc_abi_type_uses_sret_var(c, &fn->return_type, false, fn->is_variadic)
                       : fn->ret_struct_sz > 16 ||
                         (!fn->is_ms_abi && zc_abi_sysv_unaligned_record(c, &fn->return_type))) + 2 * fn->goto_pair_count;
    for (size_t i = 0; i < fn->param_count; i++) {
        if (i < fn->nested_captured_count) {
            total += fn->nested_capture_byref[i] ? 1 : zc_x86_tramp_units(&fn->nested_capture_types[i]);
        } else {
            const ZeroCCType *t = &fn->param_types[i];
            int memory_words = zc_tramp_memory_words(c, fn, t, ext80);
            int record_words = zc_sysv_value_words(c, fn->is_ms_abi, t);
            total += memory_words ? memory_words
                   : record_words ? record_words : zc_x86_tramp_units(t);
        }
    }
    return total;
}

static inline int zero_cc_tramp_unit_slots(const ZeroCCType *t) {
    return zero_cc_tramp_unit_slots_isa(t, ISA_X86_64);
}

/* Value source of a stub unit:
 *   0 = ctx object (src_off = 32*ci + 8*w)
 *   1 = entry GPR-arg save in the stub frame
 *   2 = entry FP-arg save in the stub frame
 *   3 = entry stack-arg save in the stub frame
 *   5 = address of a >16B by-value capture copied into the stub frame
 *   6 = zero word (stack alignment padding, Sprint 750)
 */
typedef struct {
    bool is_fp;      /* FP stream vs GPR stream */
    bool word;       /* Sprint 750: 4-byte AArch32 group word; fin_slot
                      * is an S lane when is_fp, else a GPR */
    bool f32;        /* 32-bit float unpacked from a 64-bit slot */
    int  fin_slot;   /* final register slot (0..cap-1), -1 = final stack */
    int  fin_stack;  /* final stack unit index, -1 = final register */
    int  src;        /* one of the TRAMP_UNIT_SRC_* values above */
    int  src_off;    /* frame/ctx offset for the source */
} ZeroCCTrampUnit;

/* ---- AArch32 VFP group shapes (Sprint 750: shared by lowering and
 * trampolines so caller, callee and stub agree by construction) ---- */
typedef enum { A32_VFP_NONE, A32_VFP_SCALAR, A32_VFP_HALF, A32_VFP_COMPLEX, A32_VFP_OBJECT } A32VfpKind;
typedef struct {
    A32VfpKind kind;
    unsigned units;     /* number of contiguous registers, not independent args */
    unsigned words;     /* S unit = 1, D unit = 2 */
    unsigned align;     /* S-lane start alignment */
    unsigned elem_bytes; /* OBJECT element size: 2 (half HFA), 4 or 8 */
} A32VfpShape;

static inline A32VfpShape zc_a32_vfp_shape(const ZeroCCType *t);
/* AAPCS32 takes a composite's argument alignment from its members, not from an
 * aligned attribute on the type itself (Sprint 1435, matches GCC). */
static inline bool zc_a32_dword_aligned(const ZeroCCType *t) {
    if (zero_cc_type_is_vector(t)) return t->size >= 8;
    if ((t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || !t->members) return t->align >= 8;
    size_t widest = 1;
    bool has_vec8 = false;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->align > widest) widest = m->align;
        if ((m->tag == TYPE_USER_0 || (m->base && zero_cc_type_is_vector(m->base))) &&
            m->size >= 8 && m->align != 1)
            has_vec8 = true;
    }
    return (widest >= 8 && t->align >= 8) || (has_vec8 && t->align != 1);
}

/* The RISC-V psABI, unlike AAPCS32, does count an aligned attribute on the
 * record itself (Sprint 1495, matches GCC). */
static inline bool zc_rv32_dword_aligned(const ZeroCCType *t) {
    return zc_a32_dword_aligned(t) ||
           ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->align >= 8);
}

/* Sprint 825: non-HFA composite competitor (F5, MixDF): AAPCS32 passes
 * it by value in core registers/stack words, not zerocc's hidden
 * pointer for >8B aggregates. */
static inline bool zc_a32_composite_competitor(const ZeroCCType *t) {
    if (t && t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t) && t->size > 16) return true;
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || !t->members ||
        t->is_vla_struct || t->size <= 8 || zc_a32_vfp_shape(t).kind != A32_VFP_NONE)
        return false;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        /* Sprint 1424: AArch32 long double is binary64, so an 8-byte member
         * is ordinary data; wider long double forms stay out. */
        if ((m->is_long_double && m->size != 8) || m->is_float128 || m->is_decimal ||
            m->is_flexible)
            return false;
    }
    return true;
}

static inline A32VfpShape zc_a32_vfp_shape(const ZeroCCType *t) {
    if (t->is_long_double || t->is_decimal || t->is_float128)
        return (A32VfpShape){0};
    /* Sprint 742: __bf16 rides one S lane like _Float16; excluding it
     * forced the legacy placement whose raw callee receive dropped it. */
    if (t->is_half || t->is_bf16) return t->size == 2 ? (A32VfpShape){A32_VFP_HALF, 1, 1, 1, 2} : (A32VfpShape){0};
    if (zero_cc_type_is_complex(t)) {
        if (t->base && !t->base->is_long_double &&
            (t->base->tag == TYPE_FLOAT || t->base->tag == TYPE_DOUBLE)) {
            unsigned w = t->base->tag == TYPE_FLOAT ? 1 : 2;
            return (A32VfpShape){A32_VFP_COMPLEX, 2, w, w, 4 * w};
        }
        return (A32VfpShape){0};
    }
    if (zero_cc_type_is_vector(t)) {
        if (t->size == 8 || t->size == 16)
            return (A32VfpShape){A32_VFP_OBJECT, (unsigned)t->size / 8, 2, (unsigned)t->size / 4, 8};
        return (A32VfpShape){0};
    }
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) {
        unsigned w = t->tag == TYPE_FLOAT ? 1 : 2;
        return (A32VfpShape){A32_VFP_SCALAR, 1, w, w, 4 * w};
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        /* Sprint 825/1494: homogeneous float, double and half aggregates
         * (nested, unions, record arrays, packed) are VFP objects. */
        unsigned elem = 0, leaves = zc_a32_homogeneous_leaves(t, &elem);
        if (leaves && t->size == (size_t)elem * leaves) {
            unsigned w = elem == 8 ? 2 : 1;
            return (A32VfpShape){A32_VFP_OBJECT, leaves, w, w, elem};
        }
        /* AAPCS32 homogeneous short-vector aggregate: one to four 8- or
         * 16-byte vectors of one size travel like the vectors themselves. */
        size_t one = 0;
        if (t->tag == TYPE_STRUCT && t->members && !t->is_vla_struct && t->member_count >= 1 &&
            t->member_count <= 4) {
            for (size_t i = 0; i < t->member_count; i++) {
                const ZeroCCStructMember *m = &t->members[i];
                /* A typedef'd vector member keeps its vector type in base. */
                if ((m->tag != TYPE_USER_0 && !(m->base && zero_cc_type_is_vector(m->base))) ||
                    m->is_complex || m->is_bitfield ||
                    (m->size != 8 && m->size != 16) || (one && m->size != one)) {
                    one = 0;
                    break;
                }
                one = m->size;
            }
        }
        if (one && t->size == one * t->member_count)
            return (A32VfpShape){A32_VFP_OBJECT, (unsigned)(t->size / 8), 2,
                                 (unsigned)(one / 4), 8};
        return (A32VfpShape){0};
    }
    return (A32VfpShape){0};
}

/* Mix only known VFP shapes and ordinary one/two-word integer or pointer
 * args, plus the core/stack competitors of Sprints 742/744. Variadic
 * functions are checked by the caller and do not enter this path;
 * nested functions do (Sprint 750). */
static inline bool zc_a32_vfp_supported_param(const ZeroCCType *t, A32VfpShape shape) {
    /* Sprint 742: _Complex _Float16 is a 4-byte core-word competitor
     * (GCC placement); admitting it lets the plain FP neighbours use
     * group S-lane placement on both sides instead of the legacy
     * window, whose callee FP counting disagreed with the caller. */
    if (zero_cc_type_is_complex(t) && t->base && t->base->is_half && t->size == 4)
        return true;
    /* Sprint 744: vector sizes without a VFP object shape (4, 32),
     * _Float128, and __int128 are core/stack competitors like
     * _Complex _Float16: generic placement for the competitor itself,
     * group S-lane placement for plain FP neighbours. The legacy
     * window lost the plain float after such a competitor. */
    if (zero_cc_type_is_vector(t) || t->is_float128 ||
        (zero_cc_type_is_integer(t) && t->size == 16))
        return true;
    if (zc_a32_composite_competitor(t)) return true; /* Sprint 825 */
    /* Sprint 1431: records of up to 8 bytes are ordinary core words; rejecting
     * them dropped the whole signature out of group mode. */
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && !t->is_vla_struct &&
        t->size <= 8 && t->align <= 8 && shape.kind == A32_VFP_NONE)
        return true;
    return shape.kind != A32_VFP_NONE ||
           (!t->is_half && !t->is_bf16 && !t->is_decimal && !t->is_long_double && !t->is_float128 &&
            (zero_cc_type_is_pointer(t) || (zero_cc_type_is_integer(t) && t->size <= 8)));
}

static inline bool zc_a32_group_signature(const ZeroCCType *params, size_t n) {
    bool has_group = false;
    if (!params) return false;
    for (size_t i = 0; i < n; i++) {
        A32VfpShape shape = zc_a32_vfp_shape(&params[i]);
        if (!zc_a32_vfp_supported_param(&params[i], shape)) return false;
        if (shape.kind > A32_VFP_SCALAR || zero_cc_type_is_complex(&params[i]) ||
            zero_cc_type_is_vector(&params[i]) || params[i].is_float128 ||
            (zero_cc_type_is_integer(&params[i]) && params[i].size == 16) ||
            zc_a32_composite_competitor(&params[i])) has_group = true;
    }
    return has_group;
}

/* Sprint 750: word-level AArch32 group placement for trampoline stubs.
 * Entry geometry is the user signature alone (what an indirect caller
 * marshals); final geometry prepends capture/goto core words, exactly
 * as the direct caller and the callee parameter save place them. */
typedef struct {
    ZeroCCTrampUnit u[ZERO_CC_TRAMP_MAX_UNITS];
    int n;
    int entry_stack_n;
    int fin_stack_n;
} ZeroCCTrampPlan32;

typedef struct {
    int lane;       /* first S lane, -1 = not lane-placed */
    int gpr;        /* first GPR for core words, -1 = none in GPRs */
    int stack;      /* first stack word, -1 = none on stack */
    int words;
    int gpr_words;  /* core words in GPRs (split competitors) */
} ZcA32GroupPlace;

static inline ZcA32GroupPlace zc_a32_group_place(const ZeroCCType *t,
        uint32_t *used, int *gpr, int *stack) {
    A32VfpShape shape = zc_a32_vfp_shape(t);
    ZcA32GroupPlace pl = { -1, -1, -1, 0, 0 };
    if (shape.kind != A32_VFP_NONE || t->is_float128) {
        pl.words = t->is_float128 ? 4 : (int)(shape.units * shape.words);
        pl.lane = abi32_a32_take_vfp(used, (unsigned)pl.words,
                                     t->is_float128 ? 2 : shape.align);
        if (pl.lane < 0) {
            if (!t->is_float128 && shape.words == 2) *stack = (*stack + 1) & ~1;
            /* Sprint 825: half HFA stack form is packed object bytes. */
            if (shape.elem_bytes == 2) pl.words = (int)((shape.units * 2 + 3) / 4);
            pl.stack = *stack;
            *stack += pl.words;
        }
        return pl;
    }
    /* Core/stack competitor or ordinary integer/pointer: word stream.
     * A 64-bit integer keeps its even pair together (registers or an
     * aligned stack pair); wider competitors split word by word. */
    /* Sprint 765: __int128 is one hidden-pointer word, like a
     * >8B aggregate, not four value words. */
    pl.words = t->tag == TYPE_PTR || (zero_cc_type_is_integer(t) && t->size == 16)
                   ? 1 : (int)((t->size + 3) / 4);
    if (pl.words < 1) pl.words = 1;
    bool record = t->tag == TYPE_STRUCT || t->tag == TYPE_UNION;
    if (zc_a32_composite_competitor(t) || (record && zc_a32_dword_aligned(t))) {
        Abi32A32Words place = abi32_a32_place_words(*gpr, *stack,
                                                     (unsigned)pl.words, zc_a32_dword_aligned(t));
        pl.gpr_words = place.core_words;
        if (pl.gpr_words) pl.gpr = place.core_first;
        int stack_words = pl.words - pl.gpr_words;
        if (stack_words) pl.stack = place.stack_first;
        *gpr = place.core_first + pl.gpr_words;
        *stack = place.stack_first + stack_words;
        return pl;
    }
    if (zero_cc_type_is_integer(t) && !t->is_complex && t->size == 8) {
        Abi32A32Pair pair = abi32_a32_take_i64_pair(gpr, stack);
        pl.gpr = pair.gpr;
        pl.stack = pair.stack;
        pl.gpr_words = pair.gpr >= 0 ? 2 : 0;
        return pl;
    }
    if (pl.words > 1 && *gpr == 3 && *stack > 0) *gpr = 4;
    for (int w = 0; w < pl.words; w++) {
        if (*gpr < 4) {
            if (pl.gpr < 0) pl.gpr = *gpr;
            pl.gpr_words++;
            (*gpr)++;
        } else {
            if (pl.stack < 0) pl.stack = *stack;
            (*stack)++;
        }
    }
    return pl;
}

static inline bool zc_tramp_plan32_push(ZeroCCTrampPlan32 *p,
        bool is_fp, int fin_slot, int fin_stack, int src, int src_off) {
    if (p->n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
    ZeroCCTrampUnit *a = &p->u[p->n++];
    a->is_fp = is_fp;
    a->word = true;
    a->f32 = false;
    a->fin_slot = fin_slot;
    a->fin_stack = fin_stack;
    a->src = src;
    a->src_off = src_off;
    return true;
}

/* The fixed scalar callback path uses only these value shapes. Hidden
 * by-reference captures are handled separately as one XLEN pointer. */
static inline bool zc_tramp_plain_fp(const ZeroCCType *t) {
    return (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) &&
           !t->is_complex && !t->is_half && !t->is_bf16 &&
           !t->is_long_double && !t->is_float128 && !t->is_decimal;
}

static inline bool zc_tramp_fixed_scalar(const ZeroCCFunction *nf) {
    if (!nf || !nf->is_nested || nf->is_variadic || !nf->nested_captured_count ||
        nf->goto_pair_count || !nf->param_types ||
        nf->param_count < nf->nested_captured_count) return false;
    for (size_t i = 0; i < nf->nested_captured_count; i++)
        if (!nf->nested_capture_byref[i]) return false;
    for (size_t i = nf->nested_captured_count; i < nf->param_count; i++) {
        const ZeroCCType *t = &nf->param_types[i];
        if (t->tag != TYPE_PTR && !zc_tramp_plain_fp(t) &&
            !(zero_cc_type_is_integer(t) && !t->is_complex && t->size <= 8))
            return false;
    }
    return true;
}

static inline bool zc_tramp_ilp32_sret(const ZeroCCCompiler *c,
                                      const ZeroCCFunction *nf) {
    return (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32 ||
            c->tgt.isa == ISA_RISCV64) &&
           zero_cc_abi_type_uses_sret_var(c, &nf->return_type,
                                          nf->is_ms_abi, nf->is_variadic);
}

/* Plain scalar fixed prototypes need the word planner as well: VFP
 * backfill, overflow slots and the hidden result word are not expressible
 * as the legacy list of 64-bit FP units. */
/* Records need the word planner too: the unit list copies stack words
 * through d7, which may hold the last FP argument. */
static inline bool zc_tramp_a32_record_signature(const ZeroCCType *params, size_t n) {
    bool has_record = false;
    for (size_t i = 0; i < n; i++) {
        const ZeroCCType *t = &params[i];
        /* Without a group signature lowering does not place VFP objects the
         * way the word planner does; those keep the unit list. */
        if (zc_a32_vfp_shape(t).kind > A32_VFP_SCALAR) return false;
        if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && !t->is_vla_struct) {
            has_record = true;
            continue;
        }
        if (!zc_a32_vfp_supported_param(t, zc_a32_vfp_shape(t))) return false;
    }
    return has_record;
}

/* Outside a VFP group signature, lowering passes a record over 8 bytes
 * that is not a VFP object as one pointer word. */
static inline ZcA32GroupPlace zc_tramp_a32_param_place(const ZeroCCType *t, bool group,
        uint32_t *used, int *gpr, int *stack) {
    ZeroCCType pointer = {.tag = TYPE_PTR, .size = 4, .align = 4};
    bool by_ref = !group && (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                  t->size > 8 && zc_a32_vfp_shape(t).kind == A32_VFP_NONE;
    return zc_a32_group_place(by_ref ? &pointer : t, used, gpr, stack);
}

static inline bool zc_tramp_a32_uses_word_plan(const ZeroCCFunction *nf) {
    size_t captures = nf->nested_captured_count;
    if (nf->is_variadic || nf->param_count < captures || !nf->param_types)
        return false;
    return zc_tramp_fixed_scalar(nf) ||
           zc_tramp_a32_record_signature(nf->param_types + captures, nf->param_count - captures) ||
           (zc_a32_group_signature(nf->param_types + captures, nf->param_count - captures) &&
            zc_a32_group_signature(nf->param_types, nf->param_count));
}

/* Returns false when the signature uses the legacy unit model or the
 * word count overflows. */
static inline bool zero_cc_tramp_a32_group_build(const ZeroCCFunction *nf,
        bool has_sret, int entry_gpr_off, int entry_fp_off, int entry_st_off,
        ZeroCCTrampPlan32 *p) {
    size_t C = nf->nested_captured_count;
    if (!zc_tramp_a32_uses_word_plan(nf)) return false;
    p->n = 0;
    p->entry_stack_n = 0;
    p->fin_stack_n = 0;

    /* Entry placements (user params only). */
    ZcA32GroupPlace entry[ZERO_CC_MAX_PARAMS];
    size_t U = nf->param_count - C;
    if (U > ZERO_CC_MAX_PARAMS) return false;
    uint32_t used = 0;
    int gpr = has_sret ? 1 : 0, stack = 0;
    bool group = zc_a32_group_signature(nf->param_types + C, U);
    for (size_t ui = 0; ui < U; ui++)
        entry[ui] = zc_tramp_a32_param_place(&nf->param_types[C + ui], group, &used, &gpr, &stack);
    p->entry_stack_n = stack;

    /* Final placements: sret, captures and goto pairs are core words
     * first, matching the direct caller and callee save order. */
    used = 0;
    gpr = 0;
    stack = 0;
    if (has_sret) {
        if (!zc_tramp_plan32_push(p, false, gpr++, -1, 1, entry_gpr_off))
            return false;
    }
    for (size_t ci = 0; ci < C; ci++) {
        int fin_slot = gpr < 4 ? gpr++ : -1;
        int fin_stack = fin_slot < 0 ? stack++ : -1;
        if (!zc_tramp_plan32_push(p, false, fin_slot, fin_stack, 0, (int)(32 * ci)))
            return false;
    }
    for (int pi = 0; pi < nf->goto_pair_count; pi++)
        for (int w = 0; w < 2; w++) {
            int fin_slot = gpr < 4 ? gpr++ : -1;
            int fin_stack = fin_slot < 0 ? stack++ : -1;
            if (!zc_tramp_plan32_push(p, false, fin_slot, fin_stack, 0,
                                         (int)(32 * C + 16 * pi) + 4 * w))
                return false;
        }
    for (size_t ui = 0; ui < U; ui++) {
        ZcA32GroupPlace fin = zc_tramp_a32_param_place(&nf->param_types[C + ui], group,
                                                       &used, &gpr, &stack);
        const ZcA32GroupPlace *en = &entry[ui];
        for (int w = 0; w < fin.words; w++) {
            int src, src_off;
            if (en->lane >= 0) {
                int lane = en->lane + w;
                src = 2;
                src_off = entry_fp_off + 8 * (lane / 2) - 4 * (lane % 2); /* saves descend */
            } else if (w < en->gpr_words) {
                src = 1;
                src_off = entry_gpr_off + 4 * (en->gpr + w);
            } else {
                src = 3;
                src_off = entry_st_off + 4 * (en->stack + (w - en->gpr_words));
            }
            bool ok;
            if (fin.lane >= 0)
                ok = zc_tramp_plan32_push(p, true, fin.lane + w, -1, src, src_off);
            else if (w < fin.gpr_words)
                ok = zc_tramp_plan32_push(p, false, fin.gpr + w, -1, src, src_off);
            else
                ok = zc_tramp_plan32_push(p, false, -1,
                                             fin.stack + (w - fin.gpr_words),
                                             src, src_off);
            if (!ok) return false;
        }
    }
    /* Stack alignment padding words the placements skipped. */
    for (int s = 0; s < stack; s++) {
        bool covered = false;
        for (int i = 0; i < p->n; i++)
            if (p->u[i].fin_stack == s) { covered = true; break; }
        if (!covered &&
            !zc_tramp_plan32_push(p, false, -1, s, 6, 0))
            return false;
    }
    p->fin_stack_n = stack;
    return true;
}

typedef struct {
    int gp, fp, stack;
} ZcTrampRv32Cursor;

/* Uses ilp32d's named rules: after fa0-fa7, FP values travel through
 * the integer stream, including a split a7/stack double. A fully
 * stacked double begins at an aligned pair. */
static inline ZcA32GroupPlace zc_tramp_rv32_scalar_place(const ZeroCCType *t,
                                                         ZcTrampRv32Cursor *cur) {
    ZcA32GroupPlace pl = {-1, -1, -1, 1, 0};
    bool half = (t->is_half || t->is_bf16) && t->size == 2 && !t->is_complex;
    if ((zc_tramp_plain_fp(t) || half) && cur->fp < ABI32_RV32_FP_REGS) {
        pl.lane = cur->fp++;
    } else if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        /* Integer convention: one or two words, or a pointer above 8. */
        pl.words = t->size > 4 && t->size <= 8 ? 2 : 1;
        if (pl.words == 2 && t->align == 8) {
            Abi32Rv32Pair pair = abi32_rv32_take_named_scalar_pair(&cur->gp, &cur->stack);
            pl.gpr = pair.gpr;
            pl.gpr_words = pair.gpr_words;
            pl.stack = pair.stack;
            return pl;
        }
        int words = pl.words;
        for (int w = 0; w < words; w++) {
            Abi32Rv32Word word = abi32_rv32_take_named_word(&cur->gp, &cur->stack,
                                                            ABI32_RV32_CORE_REGS);
            if (word.gpr >= 0) {
                if (pl.gpr < 0) pl.gpr = word.gpr;
                pl.gpr_words++;
            } else if (pl.stack < 0) {
                pl.stack = word.stack;
            }
        }
        pl.words = words;
    } else if (t->tag != TYPE_PTR && t->size == 8) {
        Abi32Rv32Pair pair = abi32_rv32_take_named_scalar_pair(&cur->gp, &cur->stack);
        pl.gpr = pair.gpr;
        pl.gpr_words = pair.gpr_words;
        pl.stack = pair.stack;
        pl.words = 2;
    } else if (zc_tramp_plain_fp(t)) {
        Abi32Rv32Word word = abi32_rv32_take_named_word(&cur->gp, &cur->stack, ABI32_RV32_CORE_REGS);
        pl.gpr = word.gpr;
        pl.gpr_words = word.gpr >= 0;
        pl.stack = word.stack;
    } else if (cur->gp < ABI32_RV32_CORE_REGS) {
        pl.gpr = cur->gp++;
        pl.gpr_words = 1;
    } else {
        pl.stack = cur->stack++;
    }
    return pl;
}

static inline bool zc_tramp_rv32_build(const ZeroCCFunction *nf, bool has_sret,
        int entry_gpr_off, int entry_fp_off, int entry_st_off, ZeroCCTrampPlan32 *p) {
    if (!nf || !nf->is_nested || !nf->nested_captured_count || !zc_rv32_nested_forwards(nf))
        return false;
    ZcTrampRv32Cursor en = {.gp = has_sret}, fin = {.gp = has_sret};
    p->n = 0;
    if (has_sret && !zc_tramp_plan32_push(p, false, 0, -1, 1, entry_gpr_off))
        return false;
    for (size_t i = 0; i < nf->nested_captured_count; i++) {
        int reg = fin.gp < ABI32_RV32_CORE_REGS ? fin.gp++ : -1;
        int stack = reg < 0 ? fin.stack++ : -1;
        if (!zc_tramp_plan32_push(p, false, reg, stack, 0, (int)(32 * i)))
            return false;
    }
    for (size_t i = nf->nested_captured_count; i < nf->param_count; i++) {
        const ZeroCCType *t = &nf->param_types[i];
        ZcRv64FpRec rec = zc_rv32_tramp_fp_record(t);
        if (zc_rv64_fp_record_fits(&rec, en.fp, en.gp, ABI32_RV32_FP_REGS, ABI32_RV32_CORE_REGS)) {
            if (!zc_rv64_fp_record_fits(&rec, fin.fp, fin.gp, ABI32_RV32_FP_REGS,
                                        ABI32_RV32_CORE_REGS))
                return false;
            for (unsigned l = 0; l < rec.n; l++) {
                bool fp = rec.leaf[l].fp;
                if (!zc_tramp_plan32_push(p, fp, fp ? fin.fp++ : fin.gp++, -1, fp ? 2 : 1,
                                          fp ? entry_fp_off + 16 * en.fp++
                                             : entry_gpr_off + 4 * en.gp++))
                    return false;
            }
            continue;
        }
        ZcA32GroupPlace in = zc_tramp_rv32_scalar_place(t, &en);
        ZcA32GroupPlace out = zc_tramp_rv32_scalar_place(t, &fin);
        for (int w = 0; w < out.words; w++) {
            int src, off;
            if (in.lane >= 0) {
                src = 2;
                off = entry_fp_off + 16 * in.lane;
            } else if (w < in.gpr_words) {
                src = 1;
                off = entry_gpr_off + 4 * (in.gpr + w);
            } else {
                src = 3;
                off = entry_st_off + 4 * (in.stack + w - in.gpr_words);
            }
            int slot = out.lane >= 0 ? out.lane :
                       w < out.gpr_words ? out.gpr + w : -1;
            int stack = slot < 0 ? out.stack + w - out.gpr_words : -1;
            if (!zc_tramp_plan32_push(p, out.lane >= 0, slot, stack, src, off))
                return false;
        }
    }
    for (int s = 0; s < fin.stack; s++) {
        bool covered = false;
        for (int i = 0; i < p->n; i++)
            if (p->u[i].fin_stack == s) { covered = true; break; }
        if (!covered && !zc_tramp_plan32_push(p, false, -1, s, 6, 0))
            return false;
    }
    p->entry_stack_n = en.stack;
    p->fin_stack_n = fin.stack;
    return true;
}

/* Frame room before pushes: align the *caller's final SP*, not the
 * pre-push SP. save_bytes already includes all entry spill storage. */
static inline size_t zc_tramp_pre_push_frame(size_t save_bytes, int stack_bytes, int align) {
    return ((save_bytes + (size_t)stack_bytes + (size_t)align - 1) &
            ~((size_t)align - 1)) - (size_t)stack_bytes;
}

/* Validate the same bounded ILP32 plan at registration and emission. */
static inline int zero_cc_tramp_total_units_isa(const ZeroCCCompiler *c,
                                                const ZeroCCFunction *nf) {
    ZeroCCISA isa = c->tgt.isa;
    bool sret = zc_tramp_ilp32_sret(c, nf);
    ZeroCCTrampPlan32 p;
    if (isa == ISA_AARCH32 && zc_tramp_a32_uses_word_plan(nf))
        return zero_cc_tramp_a32_group_build(nf, sret, 4, 24, 88, &p)
               ? p.n : ZERO_CC_TRAMP_MAX_UNITS + 1;
    if (isa == ISA_RISCV32 && nf->nested_captured_count && zc_rv32_nested_forwards(nf)) {
        int fp_off = zero_cc_riscv_tramp_fp_save_offset(4);
        return zc_tramp_rv32_build(nf, sret, 4, fp_off, fp_off + 8 * 16, &p)
               ? p.n : ZERO_CC_TRAMP_MAX_UNITS + 1;
    }
    int n = sret;
    for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
        n += nf->nested_capture_byref[ci] ? 1 :
             zero_cc_tramp_unit_slots_isa(&nf->nested_capture_types[ci], isa);
    }
    for (size_t i = nf->nested_captured_count; i < nf->param_count; i++)
        n += zero_cc_tramp_unit_slots_isa(&nf->param_types[i], isa);
    return n;
}

#endif /* ZERO_CC_ISA_TRAMP_STUB_H */
