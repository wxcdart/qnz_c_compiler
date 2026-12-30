/* 32-bit call ABI layer: where each argument and the return value live.
 *
 * Pure functions of a signature. No compiler state, no emission. The caller,
 * the callee parameter save, va_arg and inlined-call mapping are meant to ask
 * this layer for a position and never compute one themselves, so they agree by
 * construction. Targets: AAPCS32 with VFP arguments (aarch32 hard-float) and
 * the RISC-V ilp32 soft-float convention (riscv32).
 *
 * Sprint 462 adds the layer with no callers; later sprints move each consumer. */
#ifndef ZC_ABI32_H
#define ZC_ABI32_H

#include <stdint.h>

#define ABI32_MAX_ARGS 64

typedef enum {
    ABI32_ISA_AARCH32 = 0,
    ABI32_ISA_RISCV32 = 1
} Abi32Isa;

/* What the argument is, as the ABI sees it. */
typedef enum {
    ABI32_INT32 = 0,   /* char, short, int, pointer: one 4-byte word        */
    ABI32_INT64,       /* long long: two words, 8-byte aligned on the stack   */
    ABI32_FP32,        /* float                                              */
    ABI32_FP64,        /* double                                             */
    ABI32_WORDS        /* aggregate by value, size in words, align 4 or 8    */
} Abi32Class;

typedef struct {
    Abi32Class cls;
    uint32_t   size;   /* bytes; used for ABI32_WORDS, ignored otherwise     */
    uint32_t   align;  /* bytes, 4 or 8; used for ABI32_WORDS                */
} Abi32Arg;

/* Where it went. */
typedef enum {
    ABI32_LOC_CORE = 0,   /* core registers: first = index, nregs = count    */
    ABI32_LOC_VFP_S,      /* single VFP register s<first> (aarch32)          */
    ABI32_LOC_VFP_D,      /* double VFP register d<first> (aarch32)          */
    ABI32_LOC_STACK,      /* caller stack at byte offset 'offset'            */
    ABI32_LOC_SPLIT       /* nregs core registers from 'first', then the rest
                             on the stack from 'offset' (aggregates only)    */
} Abi32LocKind;

typedef struct {
    Abi32LocKind kind;
    int          first;   /* register index                                  */
    int          nregs;   /* core registers used                             */
    uint32_t     offset;  /* stack byte offset from the first stack argument */
} Abi32Loc;

typedef struct {
    Abi32Loc locs[ABI32_MAX_ARGS];
    uint32_t stack_bytes; /* total outgoing stack argument bytes, 8-aligned  */
    int      ncore_used;  /* core argument registers consumed                */
} Abi32Assign;

/* AArch32 explicit call-slot tags (groups may not be re-classified as
 * separate scalars). Single loads use backend register IDs 64 + lane. */
enum { ABI32_A32_FPSLOT_S0 = 32, ABI32_A32_FPSLOT_D0 = 48, ABI32_A32_FPSLOT_END = 56 };
static inline int abi32_a32_fpslot_reg(unsigned kind) {
    if (kind < ABI32_A32_FPSLOT_S0 || kind >= ABI32_A32_FPSLOT_END) return -1;
    if (kind < ABI32_A32_FPSLOT_D0) return 64 + (int)(kind - ABI32_A32_FPSLOT_S0);
    return (int)(kind - ABI32_A32_FPSLOT_D0);
}

/* Scalar pairs in an ordinary AArch32 variadic signature use the base
 * PCS for both the named prefix and the anonymous tail. This recipe
 * uses the core bank, never splits, and closes the core stream on spill.
 * The runtime va_list reader uses the same word counts and alignments. */
typedef struct {
    int words;
    int core_align_words;
    int stack_align_words;
} Abi32A32PairRule;

const Abi32A32PairRule *abi32_a32_base_pair_rule(Abi32Class cls);
const Abi32A32PairRule *abi32_a32_base_unit8_rule(void);

/* Take one fixed AArch32 integer pair. Both cursors count words; the
 * unused location is -1. A pair never splits across registers and stack. */
typedef struct {
    int gpr;
    int stack;
} Abi32A32Pair;

/* core_pad includes a skipped last core slot even if the pair spills.
 * A caller can preserve its existing dummy-word convention separately. */
Abi32A32Pair abi32_a32_take_base_pair(const Abi32A32PairRule *rule,
                                      int *gpr, int *stack, int *core_pad);

static inline Abi32A32Pair abi32_a32_take_i64_pair(int *gpr, int *stack) {
    int first = (*gpr + 1) & ~1;
    if (first + 1 < 4) {
        *gpr = first + 2;
        return (Abi32A32Pair){ .gpr = first, .stack = -1 };
    }
    *gpr = 4;
    first = (*stack + 1) & ~1;
    *stack = first + 2;
    return (Abi32A32Pair){ .gpr = -1, .stack = first };
}

/* Sprint 996: AArch32 composite (non-HFA aggregate) word placement,
 * shared by caller marshalling and callee parameter save. Pure: given
 * the core/stack word cursors, an 8-byte-aligned aggregate skips one
 * core register when the next is odd (dummy_core; the caller emits a
 * dummy word, the callee just skips) or even-aligns the stack cursor
 * once core registers are exhausted. Words then split core-then-stack
 * in argument order. Callers advance their own cursors from the
 * result (caller counts every word, callee stops at r3). */
static inline int abi32_a32_even_word(int pos) { return (pos + 1) & ~1; }

typedef struct {
    int dummy_core;   /* 1 when an odd core register is skipped        */
    int core_first;   /* first core register used (after any dummy)    */
    int core_words;   /* words placed in core registers                */
    int stack_first;  /* first stack word used                         */
} Abi32A32Words;

static inline Abi32A32Words abi32_a32_place_words(int gpr, int stack,
                                                  unsigned words,
                                                  int align8) {
    Abi32A32Words r;
    r.dummy_core = (align8 && gpr < 4 && (gpr & 1)) ? 1 : 0;
    r.core_first = gpr + r.dummy_core;
    if (align8 && r.core_first >= 4) stack = abi32_a32_even_word(stack);
    int room = 4 - r.core_first;
    if (room < 0) room = 0;
    r.core_words = (int)words < room ? (int)words : room;
    /* C.5: no split once an argument is on the stack (VFP overflow). */
    if (r.core_words > 0 && r.core_words < (int)words && stack > 0) {
        r.core_first = 4;
        r.core_words = 0;
        if (align8) stack = abi32_a32_even_word(stack);
    }
    r.stack_first = stack;
    return r;
}

/* Sprint 997: RISC-V32 rule rows (own rules, not AArch32 flags).
 * Named 64-bit pairs pack with no even rule and may split between a7
 * and the stack; variadic pairs take an even register pair or an
 * aligned stack pair, never split. FP args use fa0-fa7 (ilp32d).
 * Shared consumers (call.c/core.c/varargs.c) adopt these after
 * Joint 2; the backend descriptor already takes its counts here. */
enum { ABI32_RV32_CORE_REGS = 8, ABI32_RV32_FP_REGS = 8 };

/* Once FP registers fill, a named RV32 float takes one integer word.
 * Use the next available a-register, then the next stack word, with
 * no padding. cap is the caller's existing integer register limit. */
typedef struct {
    int gpr, stack;
} Abi32Rv32Word;

static inline Abi32Rv32Word abi32_rv32_take_named_word(int *gpr, int *stack, int cap) {
    if (*gpr < cap) return (Abi32Rv32Word){ .gpr = (*gpr)++, .stack = -1 };
    return (Abi32Rv32Word){ .gpr = -1, .stack = (*stack)++ };
}

typedef struct {
    int gpr;        /* first core register, or -1 when fully stacked */
    int gpr_words;  /* words in core registers (0, 1 split, or 2)    */
    int stack;      /* first stack word, or -1 when fully in regs    */
} Abi32Rv32Pair;

/* The unnamed pair is indivisible. If it does not fit after register
 * alignment, it goes to the aligned stack and closes the core stream.
 * va_arg emits that decision against runtime cursors using this same rule. */
typedef struct {
    int words, core_align_words, stack_align_words;
} Abi32Rv32UnnamedPairRule;

static inline Abi32Rv32UnnamedPairRule abi32_rv32_unnamed_pair_rule(void) {
    return (Abi32Rv32UnnamedPairRule){2, 2, 2};
}

/* Report the skipped register even when it is a7 and the pair spills.
 * Whether to materialize that hole is a caller emission choice. */
static inline Abi32Rv32Pair abi32_rv32_take_unnamed_pair(int *gpr, int *stack,
                                                          int *core_pad) {
    Abi32Rv32UnnamedPairRule rule = abi32_rv32_unnamed_pair_rule();
    int core_mask = rule.core_align_words - 1;
    int first = (*gpr + core_mask) & ~core_mask;
    if (core_pad) *core_pad = *gpr < ABI32_RV32_CORE_REGS ? first - *gpr : 0;
    if (first + rule.words <= ABI32_RV32_CORE_REGS) {
        *gpr = first + rule.words;
        return (Abi32Rv32Pair){ .gpr = first, .gpr_words = rule.words,
                                .stack = -1 };
    }
    *gpr = ABI32_RV32_CORE_REGS;
    int stack_mask = rule.stack_align_words - 1;
    first = (*stack + stack_mask) & ~stack_mask;
    *stack = first + rule.words;
    return (Abi32Rv32Pair){ .gpr = -1, .gpr_words = 0, .stack = first };
}

static inline Abi32Rv32Pair abi32_rv32_take_pair(int *gpr, int *stack,
                                                 int variadic) {
    if (variadic) return abi32_rv32_take_unnamed_pair(gpr, stack, 0);
    if (*gpr + 1 < ABI32_RV32_CORE_REGS) {
        Abi32Rv32Pair r = { .gpr = *gpr, .gpr_words = 2, .stack = -1 };
        *gpr += 2;
        return r;
    }
    if (*gpr < ABI32_RV32_CORE_REGS) {
        Abi32Rv32Pair r = { .gpr = *gpr, .gpr_words = 1,
                            .stack = *stack };
        *gpr = ABI32_RV32_CORE_REGS;
        *stack += 1;
        return r;
    }
    Abi32Rv32Pair r = { .gpr = -1, .gpr_words = 0, .stack = *stack };
    *stack += 2;
    return r;
}

/* Named scalar pairs start at any available GPR and may split at a7.
 * Align only a fully stacked pair. The general two-word rule above
 * deliberately does not add this padding to named aggregates. */
static inline Abi32Rv32Pair abi32_rv32_take_named_scalar_pair(int *gpr, int *stack) {
    if (*gpr >= ABI32_RV32_CORE_REGS) *stack = (*stack + 1) & ~1;
    return abi32_rv32_take_pair(gpr, stack, 0);
}

/* Reserve consecutive aligned S lanes, or return -1 and close VFP.
 * Start with used == 0. Stack positions are tracked independently. */
int abi32_a32_take_vfp(uint32_t *used, unsigned lanes, unsigned align);

/* Assign every argument. 'variadic' makes floating arguments travel as core
 * integers (FP32 as one word, FP64 as an INT64), as both ABIs require for the
 * variable part of a call; pass it per call, for all arguments, on aarch32.
 * 'sret' reserves the first core register for the hidden result pointer.
 * Returns 0, or -1 when n exceeds ABI32_MAX_ARGS. */
int abi32_assign(Abi32Isa isa, const Abi32Arg *args, int n, int variadic,
                 int sret, Abi32Assign *out);

typedef enum {
    ABI32_RET_VOID = 0,
    ABI32_RET_CORE,       /* r0/a0.., nwords core registers                  */
    ABI32_RET_FP,         /* FP lanes: a32 s/d (packed) or rv32 fa (separate)*/
    ABI32_RET_SRET        /* hidden pointer in the first core register       */
} Abi32RetKind;
/* Back-compat spelling for the a32 VFP case. */
#define ABI32_RET_VFP ABI32_RET_FP

/* Sprint 1024: return classes beyond the argument classes. */
typedef enum {
    ABI32_RCLS_VOID = 0,
    ABI32_RCLS_INT32,
    ABI32_RCLS_INT64,
    ABI32_RCLS_FP32,
    ABI32_RCLS_FP64,
    ABI32_RCLS_COMPLEX_FP32,
    ABI32_RCLS_COMPLEX_FP64,
    ABI32_RCLS_HFA,       /* homogeneous FP aggregate: elem_bytes x leaves   */
    ABI32_RCLS_WORDS,     /* other aggregate: size bytes                     */
    ABI32_RCLS_VECTOR     /* short vector: size bytes                        */
} Abi32RetClass;

typedef struct {
    Abi32Isa      isa;
    int           variadic;   /* callee is variadic (a32 base PCS)       */
    Abi32RetClass cls;
    uint32_t      size;       /* WORDS/VECTOR bytes                      */
    uint32_t      elem_bytes; /* HFA leaf size, 4 or 8                   */
    uint32_t      leaves;     /* HFA leaf count                          */
} Abi32RetIn;

typedef struct {
    Abi32RetKind kind;
    int          nwords;    /* core words for ABI32_RET_CORE             */
    int          fp_lanes;  /* FP lanes for ABI32_RET_FP                 */
    int          lane_bytes;/* bytes per FP lane                         */
    int          packed;    /* a32: s lanes packed two per d register    */
} Abi32Ret;

/* Where the return value lives, encoding current product/GCC
 * placement after Sprint 1022. One place to be wrong: return
 * consumers (ret_regs.h, call.c, complex_abi.c) ask here instead
 * of re-deriving per ISA. */
Abi32Ret abi32_ret(Abi32RetIn in);

#endif
