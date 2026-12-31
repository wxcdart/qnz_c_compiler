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
    *sse = kind != ZC_ABI_LEAF_OTHER;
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

/* Return placement (Joint 11 slice D): which halves of a 9-16 byte record
 * travel in SSE registers when it is returned. `sse` is false on targets that
 * do not split units by bank, and for every other size. Return and
 * call-result paths ask this and test neither the target nor the members. */
typedef struct {
    bool sse;       /* at least one unit is SSE */
    bool fp[2];
} ZcSysvUnits;

static inline ZcSysvUnits zc_sysv_record_units(const ZeroCCCompiler *c, const ZeroCCType *t) {
    ZcSysvUnits u = { false, { false, false } };
    if (!t || !zc_target_traits(c)->struct_units_split_fp || t->size <= 8 || t->size > 16) return u;
    /* A vector record is SSE+SSEUP: address-form like other SSE records, but
     * moved as one XMM register, never as two units (Sprint 1312). */
    bool vec = zc_abi_vector_record(t);
    u.fp[0] = vec || zc_struct_unit_is_fp(t, 0);
    u.fp[1] = vec || zc_struct_unit_is_fp(t, 1);
    u.sse = u.fp[0] || u.fp[1];
    return u;
}

/* The TypeInfo view carries no member list, so ask the registered record. */
static inline bool zc_abi_vector_record_ti(const ZeroCCCompiler *c, const TypeInfo *t) {
    if (!t || (t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION) ||
        !t->details.record.tag || t->details.record.size != 16) return false;
    return zc_abi_vector_record(zero_cc_find_struct((ZeroCCCompiler *)c, t->details.record.tag));
}

static inline ZcSysvUnits zc_sysv_record_units_ti(const ZeroCCCompiler *c, const TypeInfo *t) {
    ZcSysvUnits u = { false, { false, false } };
    if (!t || !zc_target_traits(c)->struct_units_split_fp) return u;
    size_t size = type_size(t);
    if (size <= 8 || size > 16) return u;
    bool vec = zc_abi_vector_record_ti(c, t);
    u.fp[0] = vec || zc_typeinfo_unit_is_fp(t, 0);
    u.fp[1] = vec || zc_typeinfo_unit_is_fp(t, 1);
    u.sse = u.fp[0] || u.fp[1];
    return u;
}

/* A 9-16 byte record whose second eightbyte is only padding (over-alignment):
 * that eightbyte is class NO_CLASS, so it takes no argument register. On the
 * stack the record still occupies both slots. Any leaf stops the walk. */
static inline bool zc_sysv_leaf_present(void *ctx, ZcAbiLeafKind kind) {
    (void)kind;
    *(bool *)ctx = true;
    return false;
}

static inline bool zc_sysv_tail_empty(const ZeroCCCompiler *c, const ZeroCCType *t, bool ms_abi) {
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || ms_abi || !t || t->is_vla_struct ||
        (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->size <= 8 || t->size > 16)
        return false;
    bool used = false;
    zc_abi_view_zt(t, 0, 8, 16, 0, zc_sysv_leaf_present, &used);
    return !used;
}

static inline bool zc_sysv_tail_empty_ti(const ZeroCCCompiler *c, const TypeInfo *t, bool ms_abi) {
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || ms_abi || !t ||
        (t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION)) return false;
    size_t size = type_size(t);
    if (size <= 8 || size > 16) return false;
    bool used = false;
    zc_abi_view_ti(t, 0, 8, 16, 0, zc_sysv_leaf_present, &used);
    return !used;
}

/* Argument placement (psABI 3.2.3): a 9-16 byte record is never split
 * between registers and the stack. When its two eightbytes do not both fit in
 * the registers left, the whole record goes to the stack and consumes none, so
 * a later argument can still take them. Caller, callee entry, va_start and
 * va_arg ask this. `fp0`/`fp1` are the units' classes, `gp_used`/`fp_used`
 * the argument registers already taken. */
static inline bool zc_sysv_record_needs_fit(const ZeroCCCompiler *c, size_t size, bool ms_abi) {
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi && size > 8 && size <= 16;
}

static inline bool zc_sysv_record_spills(bool fp0, bool fp1, bool tail_empty, int gp_used,
                                         int gp_regs, int fp_used, int fp_regs) {
    int need_fp = (fp0 ? 1 : 0) + (fp1 ? 1 : 0);
    int need_gp = (tail_empty ? 1 : 2) - need_fp;
    return (need_gp && gp_used + need_gp > gp_regs) || (need_fp && fp_used + need_fp > fp_regs);
}

/* The same rule for _Complex double, two SSE eightbytes: with one XMM register
 * left the whole value goes to the stack and the register stays free. `part` is
 * the byte size of each half. */
static inline bool zc_sysv_cx_spills(const ZeroCCCompiler *c, size_t part, bool ms_abi,
                                     int fp_used, int fp_regs) {
    if (c->tgt.isa == ISA_RISCV32 && part == 4 && fp_used == fp_regs - 1) return true;
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !ms_abi && part == 8 &&
           fp_used == fp_regs - 1;
}

/* Sprint 1495: a 16-byte integer complex is never split between the last
 * argument register and the stack (SysV x86-64, AAPCS64 C.13). Returns true
 * when it goes wholly to the stack; SysV leaves the register free. */
static inline bool zc_cx_int_pair_spills(const ZeroCCCompiler *c, size_t bytes, bool ms_abi,
                                         int gp_used, int gp_regs) {
    return bytes == 16 && gp_used == gp_regs - 1 &&
           (c->tgt.isa == ISA_AARCH64 || zc_sysv_record_needs_fit(c, bytes, ms_abi));
}

/* For such a parameter, moves *gp past the registers so both words go to the
 * stack. Returns the cursor to restore afterwards, or -1 if nothing moved. */
static inline int zc_cx_int_pair_reserve(const ZeroCCCompiler *c, size_t bytes, bool ms_abi,
                                         int *gp, int gp_regs) {
    if (!zc_cx_int_pair_spills(c, bytes, ms_abi, *gp, gp_regs)) return -1;
    int resume = c->tgt.isa == ISA_X86_64 ? *gp : gp_regs;
    *gp = gp_regs;
    return resume;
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
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || ms_abi || !t) return false;
    /* Sprint 1306: an 8-byte vector is SSE class too, except one of double. */
    if (t->tag == TYPE_USER_0)
        return t->size == 8 && !(t->base && t->base->tag == TYPE_DOUBLE);
    return (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->size && t->size <= 8 &&
           !t->is_vla_struct && zc_struct_unit_is_fp(t, 0);
}

#endif /* ZERO_CC_LOWERING_SYSV_EIGHTBYTE_H */
