#ifndef ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H
#define ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H

#include "zero_cc/ir/lowering/abi_view.h"

/* Sprint 158 (external ABI interop): System V AMD64 class merge for the
 * 8-byte units of a 9-16 byte struct/union argument or return value.
 * Returns true when unit `u` (0 or 1, covering bytes [8u, 8u+8)) must
 * travel in an SSE register (XMM); false = INTEGER register (GPR).
 * Members are walked in declaration order: a unit is SSE when a
 * float/double member starts in it or straddles it (long double and
 * other >8B members are conservatively treated as integer units - the
 * x86-64 corner cases the interop corpus does not exercise).  All-int
 * structs stay GPR (the pre-Sprint-158 behavior); all-FP structs move
 * to the XMM pair (pre-158 they wrongly rode GPR chunks, which gcc
 * interop exposed in test/abi_interop/s03_struct16).  Per System V
 * AMD64 ABI §3.2.3, INTEGER dominates SSE: if any integer, pointer, or
 * non-zero bitfield member overlaps the eightbyte (including inside a
 * union), the eightbyte is INTEGER, not SSE.
 *
 * The walk over members is zero_cc/ir/lowering/abi_view.h; this header holds
 * the eightbyte rule, once, for both type representations. */
static inline bool zc_sysv_leaf_is_sse(void *ctx, ZcAbiLeafKind kind) {
    int *sse = (int *)ctx;
    *sse = kind == ZC_ABI_LEAF_FLOAT;
    return *sse != 0; /* One non-floating leaf makes the unit INTEGER. */
}

static inline bool zc_struct_unit_is_fp(const ZeroCCType *t, int u) {
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION)) return false;
    size_t lo = (size_t)u * 8;
    int sse = 0;
    zc_abi_view_zt(t, 0, lo, lo + 8, 0, zc_sysv_leaf_is_sse, &sse);
    return sse != 0;
}

/* Same rule for the semantic TypeInfo, the form call lowering usually holds. */
static inline bool zc_typeinfo_unit_is_fp(const TypeInfo *t, int u) {
    if (!t || (t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION)) return false;
    size_t lo = (size_t)u * 8;
    int sse = 0;
    zc_abi_view_ti(t, 0, lo, lo + 8, 0, zc_sysv_leaf_is_sse, &sse);
    return sse != 0;
}

/* Decoupled ABI query: check if an 8B unit of a struct/union is an FP/SSE class unit */
static inline bool zc_abi_unit_is_fp(ZeroCCCompiler *c, const TypeInfo *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_typeinfo_unit_is_fp(t, u);
}

static inline bool zc_abi_struct_unit_is_fp(ZeroCCCompiler *c, const ZeroCCType *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_struct_unit_is_fp(t, u);
}

/* Sprint 1282: a record of at most one eightbyte made only of float/double is
 * SSE class under System V x86-64: it is passed and returned in an XMM
 * register. Lowering keeps it as an integer word and converts at the call
 * boundary. */
static inline bool zc_sysv_sse8(const ZeroCCCompiler *c, const ZeroCCType *t, bool ms_abi) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi && t &&
           (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->size && t->size <= 8 &&
           !t->is_vla_struct && zc_struct_unit_is_fp(t, 0);
}

#endif /* ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H */
