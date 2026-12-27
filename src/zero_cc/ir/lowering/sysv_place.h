#ifndef ZERO_CC_LOWERING_SYSV_PLACE_H
#define ZERO_CC_LOWERING_SYSV_PLACE_H

#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/ir/lowering/sysv_eightbyte.h"

/* How System V classifies a record passed by value (psABI 3.2.3), before any
 * register is counted: MEMORY class at 16 bytes or less (x87 or misaligned
 * members), the class of each eightbyte, and how many of them take a register.
 * The placement below, the call site and va_arg read this one answer. */
typedef struct { bool memory; bool fp[2]; int used; } ZcSysvClass;

static inline ZcSysvClass zc_sysv_record_class(const ZeroCCCompiler *c, const ZeroCCType *t,
                                               bool ms_abi) {
    int words = (int)((t->size + 7) / 8);
    ZcSysvClass k = { zc_abi_x87_record_arg(c, t), { false, false }, words };
    if (k.memory || words > 2) return k;
    for (int w = 0; w < words; w++) k.fp[w] = zc_struct_unit_is_fp(t, w);
    if (zc_sysv_tail_empty(c, t, ms_abi)) k.used = 1;
    return k;
}

/* The same answer for the TypeInfo the caller and va_arg hold. MEMORY comes
 * from the registered record; the unit classes apply to 9-16 byte records. */
static inline ZcSysvClass zc_sysv_record_class_ti(const ZeroCCCompiler *c, const TypeInfo *t,
                                                  bool ms_abi) {
    ZcSysvClass k = { false, { false, false }, 2 };
    if (t && (t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION) && t->details.record.tag)
        k.memory = zc_abi_x87_record_arg(c, zero_cc_find_struct((ZeroCCCompiler *)c,
                                                               t->details.record.tag));
    ZcSysvUnits units = zc_sysv_record_units_ti(c, t);
    k.fp[0] = units.fp[0];
    k.fp[1] = units.fp[1];
    if (zc_sysv_tail_empty_ti(c, t, ms_abi)) k.used = 1;
    return k;
}

/* x86-64 System V placement of a by-value record or 16-byte vector that a
 * stub both receives and passes on (psABI 3.2.3). Each eightbyte of a record
 * of at most 16 bytes goes to the bank its class names, or the whole record
 * goes to the stack; a larger record is always on the stack; a 16-byte vector
 * takes one XMM register or two 16-byte aligned stack words. Nested stubs call
 * this for their entry and final layouts; va_start calls it with `out` NULL to
 * advance the three counters past a named parameter. */
typedef struct { bool fp; int reg; int stk; } ZcSysvSlot; /* reg -1: stack */

static inline bool zc_sysv_is_vec128(const ZeroCCType *t) {
    return t->size == 16 && (zero_cc_type_is_vector(t) || zc_abi_vector_record(t));
}

/* Words the type occupies when a stub treats it by this rule, else 0. */
static inline int zc_sysv_value_words(const ZeroCCCompiler *c, bool ms_abi,
                                      const ZeroCCType *t) {
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || ms_abi) return 0;
    if (zc_sysv_is_vec128(t)) return 2;
    if ((t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->is_vla_struct || !t->size) return 0;
    return (int)((t->size + 7) / 8);
}

/* Returns the number of units written to `out`, -1 when the type keeps the
 * stub's generic handling, -2 when it does not fit in `cap`. */
static inline int zc_sysv_place_value(const ZeroCCCompiler *c, bool ms_abi,
                                      const ZeroCCType *t, int *gp, int *fp, int *stk,
                                      ZcSysvSlot *out, int cap) {
    int words = zc_sysv_value_words(c, ms_abi, t);
    if (!words) return -1;
    bool vec = zc_sysv_is_vec128(t);
    bool sse[2] = { false, false };
    int regs = 0; /* register units when the value fits */
    if (vec) {
        sse[0] = true;
        regs = *fp < 8 ? 1 : 0;
    } else if (words <= 2) {
        ZcSysvClass k = zc_sysv_record_class(c, t, ms_abi);
        sse[0] = k.fp[0];
        sse[1] = k.fp[1];
        int need_fp = sse[0] + sse[1], need_gp = k.used - need_fp;
        if (!k.memory && (!need_gp || *gp + need_gp <= 6) && (!need_fp || *fp + need_fp <= 8))
            regs = k.used;
    }
    if (regs) {
        if (!out) {
            for (int w = 0; w < regs; w++) (*(sse[w] ? fp : gp))++;
            return regs;
        }
        if (regs > cap) return -2;
        for (int w = 0; w < regs; w++) {
            out[w].fp = sse[w];
            out[w].reg = sse[w] ? (*fp)++ : (*gp)++;
            out[w].stk = -1;
        }
        return regs;
    }
    if (out && words > cap) return -2;
    int slots = t->align > 8 ? (int)(t->align / 8) : vec ? 2 : 1;
    *stk = (*stk + slots - 1) & ~(slots - 1);
    if (!out) {
        *stk += words;
        return words;
    }
    for (int w = 0; w < words; w++) {
        out[w].fp = false;
        out[w].reg = -1;
        out[w].stk = (*stk)++;
    }
    return words;
}

#endif /* ZERO_CC_LOWERING_SYSV_PLACE_H */
