/* System V AMD64 ABI Struct/Union Eightbyte Classification */
#ifndef ZERO_CC_ABI_CLASSIFY_H
#define ZERO_CC_ABI_CLASSIFY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "zero_cc/isa/riscv/riscv32_softfp.h"
#include "zero_cc/types/type_system.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/isa/target_traits.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/vregs.h"
#include "zero_cc/ir/hfa_return.h"
#include "zero_cc/ir/lowering/abi_view.h"

/*
 * Classify a struct/union or scalar type according to System V AMD64 ABI §3.2.3.
 *
 * Rules:
 * 1. If size > 16 bytes or 0 bytes -> MEMORY.
 * 2. If size <= 8 bytes -> 1 eightbyte.
 * 3. If size <= 16 bytes -> 2 eightbytes.
 * 4. Each eightbyte is classified:
 *    - If all members/bytes in the eightbyte are float/double -> SSE.
 *    - If any member in the eightbyte is integer/pointer -> INTEGER (INTEGER has precedence).
 *    - If unaligned or complex fields -> MEMORY.
 */
/* Sprint 527: does this aggregate contain a long double member
 * (recursively: nested struct/union, array element, _Complex long
 * double)? SysV AMD64: an aggregate containing x87 fields is MEMORY
 * class at ANY size - struct { long double x; } (16B) travels on the
 * stack / via sret, never in registers. */
static inline bool zc_abi_type_has_ld_member(const ZeroCCType *t) {
    if (!t || t->tag == TYPE_PTR) return false;
    if (t->is_complex)
        return t->is_long_double || (t->base && t->base->is_long_double);
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            /* For pointer members base is the pointee (or function return),
             * not stored aggregate data. It can lead back to this record. */
            if (m->is_bitfield || m->tag == TYPE_PTR) continue;
            if (m->is_long_double) return true;
            if (m->base && zc_abi_type_has_ld_member(m->base)) return true;
        }
        return false;
    }
    if (t->tag == TYPE_ARRAY && t->base)
        return zc_abi_type_has_ld_member(t->base);
    return t->is_long_double;
}

/* An aggregate with the exact X87/X87UP shape returns in ST0. A
 * struct has one inline member; union alternatives must all have that
 * same shape. An array of exactly one such element introduces no class. */
static inline bool zc_abi_x87_return_shape(const ZeroCCType *t);

static inline bool zc_abi_x87_member_shape(const ZeroCCStructMember *m) {
    if (m->offset || m->size != 16 || m->is_complex || m->tag == TYPE_PTR) return false;
    if (m->is_long_double) return true;
    if (m->tag == TYPE_ARRAY && m->base && m->base->size != m->size) return false;
    return zc_abi_x87_return_shape(m->base);
}

static inline bool zc_abi_x87_return_shape(const ZeroCCType *t) {
    if (!t || t->size != 16 || t->is_complex) return false;
    if (t->tag == TYPE_DOUBLE && t->is_long_double) return true;
    if (t->tag == TYPE_ARRAY) return zc_abi_x87_return_shape(t->base);
    if (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) return false;
    int found = 0;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->size == 0) continue;
        if (m->is_bitfield || (found && t->tag == TYPE_STRUCT) || !zc_abi_x87_member_shape(m)) return false;
        found++;
    }
    return found != 0;
}

static inline bool zc_abi_struct_x87_return(const ZeroCCType *t) {
    return t && (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && zc_abi_x87_return_shape(t);
}

/* Does any scalar inside `t`, placed at byte `off`, sit off its natural
 * alignment (a packed record)? */
static inline bool zc_abi_unaligned_at(const ZeroCCType *t, size_t off) {
    if (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) return false;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->is_bitfield || !m->size) continue;
        size_t at = off + m->offset, size = m->size;
        if (m->tag == TYPE_ARRAY && m->base && m->base->size) {
            size = m->base->size;
            if (zc_abi_unaligned_at(m->base, at) ||
                (m->size > size && zc_abi_unaligned_at(m->base, at + size))) return true;
        } else if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
            if (zc_abi_unaligned_at(m->base, at)) return true;
            continue;
        }
        if (m->is_complex) size /= 2;
        if ((size == 2 || size == 4 || size == 8 || size == 16) && at % size) return true;
    }
    return false;
}

/* SysV x86-64: a record of at most 16 bytes with a misaligned member is MEMORY
 * class: stack argument, hidden-pointer return. */
static inline bool zc_abi_sysv_unaligned_record(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && t && t->size <= 16 &&
           zc_abi_unaligned_at(t, 0);
}

/* A 16-byte record whose psABI classes are SSE then SSEUP, so it is placed
 * exactly like a vector: the high eightbyte holds only the upper half of a
 * 16-byte vector and the low one holds nothing integer. A float array or a
 * double pair sharing the high half makes it SSE, SSE; an integer makes that
 * eightbyte INTEGER. */
static inline bool zc_abi_leaf_vec_high(void *ctx, ZcAbiLeafKind kind) {
    *(bool *)ctx = kind == ZC_ABI_LEAF_VEC128;
    return *(bool *)ctx;
}

static inline bool zc_abi_leaf_not_integer(void *ctx, ZcAbiLeafKind kind) {
    (void)ctx;
    return kind != ZC_ABI_LEAF_OTHER;
}

static inline bool zc_abi_vector_record(const ZeroCCType *t) {
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->size != 16) return false;
    bool high = false;
    return zc_abi_view_zt(t, 0, 8, 16, 0, zc_abi_leaf_vec_high, &high) && high &&
           zc_abi_view_zt(t, 0, 0, 8, 0, zc_abi_leaf_not_integer, NULL);
}

/* A value the ABI passes as a vector: a vector, or on SysV x86-64 a record
 * that only wraps a 16-byte one. */
static inline bool zc_abi_vector_class(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (!t) return false;
    if (t->tag == TYPE_USER_0) return true;
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && zc_abi_vector_record(t);
}

/* Whether a function of this convention passes long double and x87 records by
 * the System V rules: a stack slot for an argument, ST0 (ST1 for complex) for a
 * result. Under the Microsoft convention both go through a pointer. Callers,
 * returns and callee entry ask this before any x87 placement. */
static inline bool zc_abi_sysv_x87(const ZeroCCCompiler *c, bool ms_abi) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi;
}

/* A record that travels on the stack at 16 bytes or less: x87 members or a
 * misaligned member. */
static inline bool zc_abi_x87_record_arg(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (zc_abi_sysv_unaligned_record(c, t)) return true;
    return t && (t->tag == TYPE_STRUCT || (c->opts.ext80_long_double && t->tag == TYPE_UNION)) &&
           zc_abi_type_has_ld_member(t);
}

static inline ABIStructClassification abi_classify_struct(const ZeroCCType *type) {
    ABIStructClassification result = {{ABI_CLASS_NO_CLASS, ABI_CLASS_NO_CLASS}, 0};

    if (!type) {
        result.count = 1;
        result.classes[0] = ABI_CLASS_INTEGER;
        return result;
    }

    /* Sprint 1281: a union over two eightbytes is MEMORY like a struct. */
    if (type->tag == TYPE_UNION && type->size > 16) {
        result.classes[0] = ABI_CLASS_MEMORY;
        return result;
    }

    if (type->tag != TYPE_STRUCT) {
        result.count = 1;
        if (type->tag == TYPE_FLOAT || type->tag == TYPE_DOUBLE) {
            result.classes[0] = ABI_CLASS_SSE;
        } else {
            result.classes[0] = ABI_CLASS_INTEGER;
        }
        return result;
    }

    size_t size = type->size;
    if (size > 16 || size == 0 || zc_abi_type_has_ld_member(type)) {
        result.count = 0;
        result.classes[0] = ABI_CLASS_MEMORY;
        return result;
    }

    result.count = (size <= 8) ? 1 : 2;

    /* Classify each eightbyte based on member tags and byte ranges */
    for (int eb = 0; eb < result.count; eb++) {
        size_t eb_start = eb * 8;
        size_t eb_end = eb_start + 8;
        bool has_sse = false;
        bool has_int = false;

        for (size_t m = 0; m < type->member_count; m++) {
            const ZeroCCStructMember *mem = &type->members[m];
            size_t m_start = mem->offset;
            size_t m_end = m_start + (mem->size ? mem->size : 1);

            /* Check if this member overlaps with eightbyte eb */
            if (m_start < eb_end && m_end > eb_start) {
                if (mem->tag == TYPE_FLOAT || mem->tag == TYPE_DOUBLE) {
                    has_sse = true;
                } else {
                    has_int = true;
                }
            }
        }

        /* ABI precedence rule: If any member in the eightbyte is INTEGER,
         * the entire eightbyte is classified as INTEGER.
         * Only if all overlapping fields are float/double is it SSE. */
        if (has_int) {
            result.classes[eb] = ABI_CLASS_INTEGER;
        } else if (has_sse) {
            result.classes[eb] = ABI_CLASS_SSE;
        } else {
            result.classes[eb] = ABI_CLASS_INTEGER;
        }
    }

    return result;
}

/*
 * Architecture-decoupled ABI classification for function argument or return.
 */
static inline ABIStructClassification abi_classify_arg(ZeroCCISA isa, const ZeroCCType *type) {
    if (isa == ISA_X86_64) {
        return abi_classify_struct(type);
    }

    ABIStructClassification result = {{ABI_CLASS_NO_CLASS, ABI_CLASS_NO_CLASS}, 0};
    if (!type) {
        result.count = 1;
        result.classes[0] = ABI_CLASS_INTEGER;
        return result;
    }

    if (type->tag == TYPE_UNION &&
        type->size > (size_t)zero_cc_get_target_traits(isa)->ret_struct_max_regs_size) {
        result.classes[0] = ABI_CLASS_MEMORY;
        return result;
    }

    if (type->tag != TYPE_STRUCT) {
        if (type->size > 8) {
            /* 16-byte wide FP types (__float128, _Float128, _Float64x):
             * two consecutive SSE eightbytes (xmmN:xmmN+1), matching gcc's
             * System V ABI for 16-byte floating-point arguments/returns. */
            result.count = 2;
            if (type->tag == TYPE_FLOAT || type->tag == TYPE_DOUBLE) {
                result.classes[0] = ABI_CLASS_SSE;
                result.classes[1] = ABI_CLASS_SSE;
            } else {
                result.classes[0] = ABI_CLASS_INTEGER;
                result.classes[1] = ABI_CLASS_INTEGER;
            }
        } else {
            result.count = 1;
            if (type->tag == TYPE_FLOAT || type->tag == TYPE_DOUBLE) {
                result.classes[0] = ABI_CLASS_SSE;
            } else {
                result.classes[0] = ABI_CLASS_INTEGER;
            }
        }
        return result;
    }

    size_t size = type->size;
    const TargetTraits *traits = zero_cc_get_target_traits(isa);
    size_t max_size = (size_t)traits->ret_struct_max_regs_size;
    if (size > max_size || size == 0) {
        result.count = 0;
        result.classes[0] = ABI_CLASS_MEMORY;
        return result;
    }

    result.count = (size <= (size_t)traits->word_size) ? 1 : 2;
    result.classes[0] = ABI_CLASS_INTEGER;
    result.classes[1] = (result.count > 1) ? ABI_CLASS_INTEGER : ABI_CLASS_NO_CLASS;
    return result;
}

static inline ABIStructClassification abi_classify_return(ZeroCCISA isa, const ZeroCCType *type) {
    return abi_classify_arg(isa, type);
}

/*
 * Decoupled ABI lowering classification query via backend vtable hooks (Phase 3).
 */
static inline ABIStructClassification zero_cc_classify_arg(const ZeroCCCompiler *c, const ZeroCCType *type) {
    if (c && c->tgt.isa_backend && c->tgt.isa_backend->core.classify_arg) {
        return c->tgt.isa_backend->core.classify_arg(type);
    }
    return abi_classify_arg(c ? c->tgt.isa : ISA_X86_64, type);
}

static inline ABIStructClassification zero_cc_classify_return(const ZeroCCCompiler *c, const ZeroCCType *type) {
    if (c && c->tgt.isa_backend && c->tgt.isa_backend->core.classify_return) {
        return c->tgt.isa_backend->core.classify_return(type);
    }
    return abi_classify_return(c ? c->tgt.isa : ISA_X86_64, type);
}

typedef enum {
    ZC_SHORT_VEC_NONE = 0,
    ZC_SHORT_VEC_A64_D,
    ZC_SHORT_VEC_A64_Q,
    ZC_SHORT_VEC_A32_D0_D1_RETURN,
} ZcShortVectorLane;

/* AAPCS64 fixed short vectors take one SIMD register: low D or full Q.
 * AAPCS-VFP uses the d0/d1 pair for a fixed 16-byte result only.
 * Callers select r0-r3 for a variadic AArch32 result. */
static inline ZcShortVectorLane zc_abi_short_vector_lane(const ZeroCCCompiler *c,
                                                       const ZeroCCType *type,
                                                       bool is_return) {
    if (!c || !type || type->tag != TYPE_USER_0) return ZC_SHORT_VEC_NONE;
    ZcShortVectorLane lane = ZC_SHORT_VEC_NONE;
    if (c->tgt.isa == ISA_AARCH64) {
        if (type->size == 8) lane = ZC_SHORT_VEC_A64_D;
        if (type->size == 16) lane = ZC_SHORT_VEC_A64_Q;
    } else if (c->tgt.isa == ISA_AARCH32 && is_return && type->size == 16) {
        lane = ZC_SHORT_VEC_A32_D0_D1_RETURN;
    }
    return lane != ZC_SHORT_VEC_NONE && zero_cc_type_is_vector(type) ? lane : ZC_SHORT_VEC_NONE;
}

static inline bool zc_a64_abi_vec128(const ZeroCCCompiler *c, const ZeroCCType *type) {
    return zc_abi_short_vector_lane(c, type, false) == ZC_SHORT_VEC_A64_Q;
}

static inline bool zc_a64_abi_vec8(const ZeroCCCompiler *c, const ZeroCCType *type) {
    return zc_abi_short_vector_lane(c, type, false) == ZC_SHORT_VEC_A64_D;
}

static inline bool zc_a32_abi_vec128(const ZeroCCCompiler *c, const ZeroCCType *type) {
    return zc_abi_short_vector_lane(c, type, true) == ZC_SHORT_VEC_A32_D0_D1_RETURN;
}

/* Base AAPCS32 returns variadic containerized vectors in four core words. */
static inline int zc_a32_vec128_core_result_reg(unsigned word) {
    static const int regs[4] = {VREG_0, VREG_2, VREG_A32_R2, VREG_3};
    return regs[word];
}

/* SysV x86-64 with -mavx: a 32-byte vector (__m256 & co) is SSE/SSEUP class,
 * passed in one YMM register and returned in YMM0 (gcc does the same). */
static inline bool zero_cc_abi_vec256_in_ymm(const ZeroCCCompiler *c, const ZeroCCType *type, bool is_ms_abi) {
    return c && c->tgt.isa == ISA_X86_64 && c->tgt.has_avx && !is_ms_abi && !c->is_win64_abi &&
           type && type->tag == TYPE_USER_0 && type->size == 32 && zero_cc_type_is_vector(type);
}

/* Same for 64-byte vectors (__m512 & co) with -mavx512f: one ZMM register. */
static inline bool zero_cc_abi_vec512_in_zmm(const ZeroCCCompiler *c, const ZeroCCType *type, bool is_ms_abi) {
    return c && c->tgt.isa == ISA_X86_64 && c->tgt.has_avx512f && !is_ms_abi && !c->is_win64_abi &&
           type && type->tag == TYPE_USER_0 && type->size == 64 && zero_cc_type_is_vector(type);
}

/* Size above which a by-value aggregate argument travels as a hidden pointer.
 * RISC-V ILP32 passes anything larger than 2*XLEN (8 bytes) by reference;
 * AArch32 does the same (zerocc-internal: the 4-byte AAPCS register copy of
 * 9-16B structs was never implemented; the 8-byte chunk loops dropped words);
 * every other target keeps the 16-byte limit. */
static inline size_t zero_cc_abi_agg_ref_threshold(const ZeroCCCompiler *c, bool is_vector) {
    (void)is_vector;
    return (c && (c->tgt.isa == ISA_RISCV32 || c->tgt.isa == ISA_AARCH32)) ? 8 : 16;
}

static inline bool zc_a32_hfa_return(const ZeroCCCompiler *c, const ZeroCCType *t,
                                     unsigned *elem_out, unsigned *leaves_out) {
    if (!c || c->tgt.isa != ISA_AARCH32 || zc_a32_base_pcs(c, false) || !t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION))
        return false;
    unsigned elem = 0, leaves = 0;
    if (!zc_a32_vfp_return_type(t, &elem, &leaves) &&
        !zc_a32_hva_return_type(t, &elem, &leaves)) return false;
    if (elem_out) *elem_out = elem;
    if (leaves_out) *leaves_out = leaves;
    return true;
}

/* Check for a hidden return pointer under the target/result ABI. */
static inline bool zero_cc_abi_type_uses_sret_fn(const ZeroCCCompiler *c, const ZeroCCType *type, bool is_ms_abi) {
    if (!type) return false;
    if (c && c->tgt.isa == ISA_X86_64 && (is_ms_abi || c->is_win64_abi)) {
        if (zc_zt_is_ext80(c, type) || (type->is_complex && zc_zt_is_ext80(c, type->base))) return true;
        /* _Complex follows the record rule: 8 bytes in RAX, larger by sret. */
        if (type->is_complex) return type->size > 8;
        /* Vectors over XMM0 are returned through the hidden pointer. */
        if (type->tag == TYPE_USER_0 && zero_cc_type_is_vector(type)) return type->size > 16;
        if (type->tag == TYPE_STRUCT || type->tag == TYPE_UNION) {
            size_t sz = type->size;
            /* Microsoft x64 ABI: structs/unions of size 1, 2, 4, 8 return in RAX; all other sizes use sret */
            if (sz == 1 || sz == 2 || sz == 4 || sz == 8) return false;
            return true;
        }
        return false;
    }
    if (type->tag == TYPE_USER_0 && zero_cc_type_is_vector(type)) {
        if (zero_cc_abi_vec256_in_ymm(c, type, is_ms_abi)) return false;
        if (zero_cc_abi_vec512_in_zmm(c, type, is_ms_abi)) return false;
        if (zc_a32_abi_vec128(c, type)) return false;
        /* RISC-V ILP32: an aggregate larger than 2*XLEN (8 bytes) is returned
         * in memory, so a 16-byte vector uses the hidden sret pointer. */
        if (c && ((c->tgt.isa == ISA_RISCV32 && !c->tgt.has_rvv) || c->tgt.isa == ISA_AARCH32)) return type->size > 8;
        return type->size > 16;
    }
    if (zc_rv32_scalar_quad(c) && zc_zt_is_quad(c, type)) return true;
    /* RV32 soft float: _Complex double is over 2*XLEN with no FP return
     * registers, so it uses the hidden pointer (ilp32). */
    if (zc_rv32_softfp(c) && type->is_complex && type->base &&
        zero_cc_type_is_floating(type->base) && type->size > 8)
        return true;
    /* Sprint 765: __int128 on the 32-bit targets is address-form
     * (Sprint 716) and gcc has no such type there, so the internal
     * ABI follows the 16-byte aggregate convention: hidden sret
     * pointer return, hidden-pointer argument. */
    if (c && (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32) &&
        (type->tag == TYPE_INT128 || type->tag == TYPE_UINT128))
        return true;
    if (zc_rv32_scalar_quad(c) && type->is_complex && type->base &&
        zc_zt_is_quad(c, type->base)) return true;
    if (c && c->tgt.isa == ISA_AARCH32 && type->is_complex && type->base &&
        !zero_cc_type_is_floating(type->base) && type->size > 4)
        return true;
    /* Sprint 974: RV64 _Complex long double / _Float128 is > 2*XLEN,
     * returned through the hidden sret pointer (psABI). */
    if (c && c->tgt.isa == ISA_RISCV64 && type->is_complex && type->base &&
        type->base->tag == TYPE_DOUBLE && type->base->size == 16)
        return true;
    if (type->tag == TYPE_STRUCT || type->tag == TYPE_UNION) {
        if (zc_a32_hfa_return(c, type, NULL, NULL)) return false; /* 830: s/d lanes */
        /* ILP32D: records with FP fields return in registers. */
        if (c && c->tgt.isa == ISA_RISCV32 && zc_rv32_fp_return_type(c, type)) return false;
        if (c && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi) {
            if (zc_abi_struct_x87_return(type)) return false; /* ST0 */
            if (c->opts.ext80_long_double && zc_abi_type_has_ld_member(type)) return true;
            if (zc_abi_sysv_unaligned_record(c, type)) return true;
        }
        ABIStructClassification cl = zero_cc_classify_return(c, type);
        return cl.count == 0 || cl.classes[0] == ABI_CLASS_MEMORY;
    }
    return false;
}

/* Sprint 967: a fixed 8-byte union with an ordinary integer member
 * cannot be a homogeneous VFP aggregate. Keep special shapes separate. */
static inline bool zc_a32_fixed_union8_sret(const ZeroCCCompiler *c, const ZeroCCType *type, bool variadic) {
    if (!c || c->tgt.isa != ISA_AARCH32 || zc_a32_base_pcs(c, variadic) || !type ||
        type->tag != TYPE_UNION || type->size != 8 || !type->members) return false;
    for (size_t i = 0; i < type->member_count; i++) {
        const ZeroCCStructMember *member = &type->members[i];
        ZeroCCType scalar = { .tag = member->tag };
        if (member->size && !member->is_bitfield && !member->is_half && !member->is_bf16 &&
            zero_cc_type_is_integer(&scalar)) return true;
    }
    return false;
}

/* Sprint 830: variadic AArch32 HFA return over one word is sret.
 * Sprint 834: variadic AArch32 floating _Complex return is sret too
 * (base PCS; fixed prototypes return _Complex float in s0/s1 and
 * _Complex double in d0/d1). */
static inline bool zero_cc_abi_type_uses_sret_var(const ZeroCCCompiler *c,
        const ZeroCCType *type, bool is_ms_abi, bool is_variadic) {
    if (zc_a32_fixed_union8_sret(c, type, is_variadic)) return true;
    if (is_variadic && type && type->size > 4 &&
        zc_a32_hfa_return(c, type, NULL, NULL)) return true;
    if (c && c->tgt.isa == ISA_AARCH32 && zc_a32_base_pcs(c, is_variadic) && type &&
        type->is_complex && type->base &&
        (type->base->tag == TYPE_FLOAT || type->base->tag == TYPE_DOUBLE))
        return true;
    return zero_cc_abi_type_uses_sret_fn(c, type, is_ms_abi);
}

static inline bool zero_cc_abi_vec256_in_ymm_cur(const ZeroCCCompiler *c, const ZeroCCType *type) {
    bool is_ms = false;
    if (c && c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        is_ms = c->syms.functions[c->lowering.current_func_idx].is_ms_abi;
    }
    return zero_cc_abi_vec256_in_ymm(c, type, is_ms);
}

static inline bool zero_cc_abi_vec512_in_zmm_cur(const ZeroCCCompiler *c, const ZeroCCType *type) {
    bool is_ms = false;
    if (c && c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        is_ms = c->syms.functions[c->lowering.current_func_idx].is_ms_abi;
    }
    return zero_cc_abi_vec512_in_zmm(c, type, is_ms);
}

static inline bool zero_cc_abi_type_uses_sret(const ZeroCCCompiler *c, const ZeroCCType *type) {
    bool is_ms = false;
    if (c && c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        is_ms = c->syms.functions[c->lowering.current_func_idx].is_ms_abi;
        return zero_cc_abi_type_uses_sret_var(c, type, is_ms,
            c->syms.functions[c->lowering.current_func_idx].is_variadic);
    }
    return zero_cc_abi_type_uses_sret_fn(c, type, is_ms);
}

/*
 * Check if an argument type is classified as MEMORY (e.g. >16B struct on System V).
 */
static inline bool zero_cc_abi_arg_is_memory(const ZeroCCCompiler *c, const ZeroCCType *type) {
    if (!type) return false;
    ABIStructClassification cl = zero_cc_classify_arg(c, type);
    return cl.count == 0 || cl.classes[0] == ABI_CLASS_MEMORY;
}

#endif /* ZERO_CC_ABI_CLASSIFY_H */
