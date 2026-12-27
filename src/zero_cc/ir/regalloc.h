#ifndef ZERO_CC_PARSER_REGALLOC_H
#define ZERO_CC_PARSER_REGALLOC_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"

#include "zero_cc/types/vregs.h"
#include "zero_cc/opt/opt_profile.h"

/* Forward declaration to avoid circular includes */
typedef struct ZeroCCCompiler ZeroCCCompiler;

/*
 * Linear-Scan Register Allocator
 *
 * Implements a simple linear-scan register allocation algorithm for x86-64.
 * Supports both general-purpose registers (GPR) and XMM registers for floats.
 *
 * Algorithm:
 * 1. Compute live intervals for each temporary
 * 2. Sort intervals by start position
 * 3. Allocate registers greedily, spilling when necessary
 */

/* Register classes */
typedef enum RegClass {
    REG_CLASS_GPR,    /* General-purpose registers: RAX, RCX, RDX, RBX, RSI, RDI, R8-R15 */
    REG_CLASS_XMM,    /* XMM registers for SSE: XMM0-XMM7 */
    REG_CLASS_VEC,    /* Vector registers (XMM/NEON/RVV): xmm0-xmm15/v0-v31 */
    REG_CLASS_GPR128, /* GNU __int128: a pair of GPRs (lo = assigned_reg, hi =
                        * assigned_reg_hi). 128-bit integer value model. */
    REG_CLASS_GPR64,  /* Sprint 170 (rv32 i64): a 64-bit integer in a pair of
                        * 32-bit GPRs (lo = assigned_reg, hi = assigned_reg_hi).
                        * rv32 only; spills to ONE 8-byte slot (two 4-byte words). */
    REG_CLASS_COUNT
} RegClass;

/* Available registers per class (System V AMD64 ABI) */
/* Note: rsp/rbp are reserved for stack, rdx is reserved for struct returns, rcx for shift counts (cl) */
static const char *gpr_registers[] __attribute__((unused)) = {
    "rax", "rbx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
};
/* GPR_COUNT: x86-64 uses 12, AArch64 uses 30 (x0-x28, x30), RISC-V uses 32 */
#define GPR_COUNT 32

static const char *xmm_registers[] __attribute__((unused)) = {
    "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"
};
#define XMM_COUNT 32

/* Vector register count macro (ISA-specific) */
#define VEC_COUNT(ra) (zero_cc_get_target_traits((ra)->target_isa)->regs.num_vec_regs)

/* Live interval for a temporary variable */
typedef struct LiveInterval {
    int temp_id;              /* Temporary variable identifier */
    size_t start;             /* Start position (instruction index) */
    size_t end;               /* End position (instruction index) */
    RegClass reg_class;       /* Required register class */
    int assigned_reg;         /* Assigned register index (-1 if spilled). For
                               * REG_CLASS_GPR128 this is the LOW half. */
    int assigned_reg_hi;      /* HIGH half for REG_CLASS_GPR128 (-1 otherwise) */
    int spill_slot;           /* Spill slot index (-1 if not spilled) */
    bool is_spilled;          /* Whether this interval is spilled */
    bool spans_call;          /* Whether this interval spans a function call */
    bool no_spill;            /* Sprint 135: inline-asm operand temp - the
                               * OP_ASM template references this value in a
                               * register at the asm site, so it can never be
                               * spilled (pressure failure instead) */
    bool vec_evex_only;       /* VEC temp touched exclusively by EVEX-encoded
                               * ops (live_range analysis): on x86-64 it may
                               * use the extended register file (16-31); any
                               * other temp is confined to registers 0-15,
                               * whose legacy SSE / VEX encodings top out
                               * at register 15. */
    uint32_t forbidden_mask;  /* Sprint 135: hardware GPRs the template clobbers
                               * - an asm operand must never be placed there */
    size_t spill_cost;        /* Spill cost (higher = more important to keep in reg) */
    int fixed_reg;            /* Pre-colored physical register (ABI parameter slot
                               * pre-coloring, Sprint 117); -1 = not pinned. */
    int hint_temp;            /* Sprint 561 (S-E): coalescing preference - this
                               * interval would like the register assigned to
                               * hint_temp (copy / two-address source or copy
                               * destination whose old value is dead), so the
                               * copy or the two-address move elides. -1 = none.
                               * A preference only: allocation falls back to
                               * the pool whenever the register is unavailable
                               * or unsafe (see regalloc_try_hint). */
    int hint_reg;             /* Sprint 561: preferred physical register (call
                               * argument slot / return register), -1 = none. */
} LiveInterval;

/* Register allocator state */
typedef struct RegAllocator {
    LiveInterval *intervals;      /* Array of live intervals */
    size_t interval_count;        /* Number of intervals */
    size_t interval_capacity;     /* Capacity of intervals array */

    /* ISA target (for ISA-specific register allocation) */
    ZeroCCISA target_isa;               /* Target ISA: ISA_X86_64, ISA_AARCH64, etc. */

    /* Active intervals (sorted by end position) */
    LiveInterval **active;
    size_t active_count;
    size_t active_capacity;

    /* Free registers per class */
    bool gpr_free[GPR_COUNT];
    bool xmm_free[XMM_COUNT];
    bool vec_free[32];  /* Vector registers (max 32 across all ISAs) */

    /* Spill slot allocation */
    int next_spill_slot;
    int next_vec_spill_slot;  /* Vector spill slots (16-byte aligned) */
    int32_t spill_base_offset; /* Base frame offset for spill slots */

    /* Instruction count for interval tracking */
    size_t instruction_count;

    /* Mask of callee-saved GPR allocator indices that were assigned.
     * Callee-saved indices in the pool: 1=rbx, 8=r12, 9=r13, 10=r14, 11=r15
     * Bit N is set if pool index N was assigned to some live interval. */
    uint32_t used_callee_saved_gpr_mask;
    uint32_t custom_callee_saved_gpr_mask;
    /* Saved by this function's prologue but not by the functions it calls:
     * rsi and rdi in an ms_abi function calling System V code. No value live
     * across a call may sit in one. */
    uint32_t call_clobbered_gpr_mask;
    uint32_t extra_reserved_vec_mask; /* Scratch reserved by private ops in this function only. */

    /* Cost-based allocation flag */
    bool use_cost_based;  /* If true, use spill cost priority instead of start position */
    bool spill_across_calls; /* True for has_setjmp functions: force spans_call intervals onto stack */

    /* Sprint 135: set by regalloc_allocate when an inline-asm operand temp
     * (no_spill) could not be kept in a register and no spillable victim
     * existed. The lowering reports a clean diagnostic afterwards. */
    bool asm_pressure_fail;

    /* O(1) lookup table from 16-bit temp_id to interval index (-1 if none) */
    int32_t temp_to_interval[65536];
    size_t fixed_interval_indices[256];
    size_t fixed_interval_count;
} RegAllocator;

/* Destroy and free register allocator allocations */
static void regalloc_destroy(RegAllocator *ra) __attribute__((unused));
static void regalloc_destroy(RegAllocator *ra) {
    if (!ra) return;
    free(ra->intervals);
    free(ra->active);
    ra->intervals = NULL;
    ra->active = NULL;
    ra->interval_count = 0;
    ra->interval_capacity = 0;
    ra->active_count = 0;
    ra->active_capacity = 0;
}

/* Set target ISA and configure reserved registers */
static void regalloc_set_isa(RegAllocator *ra, ZeroCCISA isa) __attribute__((unused));
static void regalloc_set_isa(RegAllocator *ra, ZeroCCISA isa) {
    if (!ra) return;
    ra->target_isa = isa;
    const TargetTraits *traits = zero_cc_get_target_traits(isa);
    for (int i = 0; i < GPR_COUNT; i++) {
        ra->gpr_free[i] = (traits->regs.allocatable_gpr_mask & (1u << i)) != 0;
    }
    ra->used_callee_saved_gpr_mask |= traits->regs.initial_used_callee_saved_mask | ra->call_clobbered_gpr_mask;
    for (int i = 0; i < XMM_COUNT; i++) {
        bool is_avail = (i < traits->regs.num_fp_regs);
        if (i == traits->regs.fp_scratch_reg1 || i == traits->regs.fp_scratch_reg2) is_avail = false;
        if (traits->regs.reserved_fp_mask & (1u << i)) is_avail = false;
        ra->xmm_free[i] = is_avail;
    }
    for (int i = 0; i < 32; i++) {
        bool is_avail = (i < traits->regs.num_vec_regs);
        if (i == traits->regs.fp_scratch_reg1 || i == traits->regs.fp_scratch_reg2) is_avail = false;
        if (traits->regs.reserved_vec_mask & (1u << i)) is_avail = false;
        ra->vec_free[i] = is_avail;
    }
}

/* Initialize register allocator */
static void regalloc_init(RegAllocator *ra) __attribute__((unused));
static void regalloc_init(RegAllocator *ra) {
    if (!ra) return;
    regalloc_destroy(ra);
    ra->next_spill_slot = 0;
    ra->next_vec_spill_slot = 0;
    ra->instruction_count = 0;
    ra->used_callee_saved_gpr_mask = 0;
    ra->custom_callee_saved_gpr_mask = 0;
    ra->call_clobbered_gpr_mask = 0;
    ra->extra_reserved_vec_mask = 0;
    ra->use_cost_based = true;   /* Enable cost-based allocation for better loop performance */
    ra->spill_across_calls = false;
    ra->asm_pressure_fail = false;
    memset(ra->temp_to_interval, -1, sizeof(ra->temp_to_interval));
    ra->fixed_interval_count = 0;
    regalloc_set_isa(ra, ISA_X86_64);  /* Default to x86-64, caller can call regalloc_set_isa */
}

/* Add a new live interval */
static int regalloc_add_interval(RegAllocator *ra, int temp_id, size_t start, size_t end, RegClass reg_class) __attribute__((unused));
static int regalloc_add_interval(RegAllocator *ra, int temp_id, size_t start, size_t end, RegClass reg_class) {
    if (!ra) return -1;


    if (ra->interval_count >= ra->interval_capacity) {
        size_t new_cap = ra->interval_capacity ? ra->interval_capacity * 2 : 64;
        LiveInterval *new_intervals = realloc(ra->intervals, new_cap * sizeof(LiveInterval));
        if (!new_intervals) return -1;
        ra->intervals = new_intervals;
        ra->interval_capacity = new_cap;
    }

    LiveInterval *interval = &ra->intervals[ra->interval_count++];
    interval->temp_id = temp_id;
    interval->start = start;
    interval->end = end;
    interval->reg_class = reg_class;
    interval->assigned_reg = -1;
    interval->assigned_reg_hi = -1;
    interval->spill_slot = -1;
    interval->is_spilled = false;
    interval->no_spill = false;
    interval->vec_evex_only = false;
    interval->forbidden_mask = 0;
    interval->spans_call = false;
    interval->spill_cost = 1;  /* Default spill cost */
    interval->fixed_reg = -1;
    interval->hint_temp = -1;
    interval->hint_reg = -1;

    size_t idx = ra->interval_count - 1;
    if (temp_id >= 0 && temp_id < 65536) {
        if (ra->temp_to_interval[temp_id] < 0) {
            ra->temp_to_interval[temp_id] = (int32_t)idx;
        }
    }
    if ((temp_id == VREG_0 || temp_id == VREG_2) && ra->fixed_interval_count < 256) {
        ra->fixed_interval_indices[ra->fixed_interval_count++] = idx;
    }

    return (int)idx;
}

/* Mark an interval as spanning a function call */
static void regalloc_set_interval_spans_call(RegAllocator *ra, int interval_idx, bool spans_call) __attribute__((unused));
static void regalloc_set_interval_spans_call(RegAllocator *ra, int interval_idx, bool spans_call) {
    if (ra && interval_idx >= 0 && (size_t)interval_idx < ra->interval_count) {
        ra->intervals[interval_idx].spans_call = spans_call;
    }
}

/* Pre-color an interval to a fixed physical register (Sprint 117 parameter
 * pre-coloring: an ABI argument value arrives in its slot register at function
 * entry, so the parameter interval's natural home is the slot itself). The
 * interval is also registered in fixed_interval_indices so
 * regalloc_reg_conflicts_fixed keeps every other interval off that register
 * for the whole overlap window. */
static void regalloc_set_fixed_reg(RegAllocator *ra, int interval_idx, int reg) __attribute__((unused));
static void regalloc_set_fixed_reg(RegAllocator *ra, int interval_idx, int reg) {
    if (!ra || interval_idx < 0 || (size_t)interval_idx >= ra->interval_count) return;
    ra->intervals[interval_idx].fixed_reg = reg;
    if (ra->fixed_interval_count < 256) {
        ra->fixed_interval_indices[ra->fixed_interval_count++] = (size_t)interval_idx;
    }
}

/* Mark an interval non-spillable (inline-asm operand, Sprint 135) */
static void regalloc_set_no_spill(RegAllocator *ra, int interval_idx) __attribute__((unused));
static void regalloc_set_no_spill(RegAllocator *ra, int interval_idx) {
    if (!ra || interval_idx < 0 || (size_t)interval_idx >= ra->interval_count) return;
    ra->intervals[interval_idx].no_spill = true;
}

/* Forbid a set of hardware GPRs for an interval (inline-asm operand whose
 * OP_ASM clobbers those registers, Sprint 135). */
static void regalloc_set_forbidden(RegAllocator *ra, int interval_idx, uint32_t mask) __attribute__((unused));
static void regalloc_set_forbidden(RegAllocator *ra, int interval_idx, uint32_t mask) {
    if (!ra || interval_idx < 0 || (size_t)interval_idx >= ra->interval_count) return;
    ra->intervals[interval_idx].forbidden_mask |= mask;
}

/* Record a coalescing preference (Sprint 561): first hint wins, so the
 * earliest copy / two-address site in the function decides. */
static void regalloc_set_hint_temp(RegAllocator *ra, int interval_idx, int hint_temp) __attribute__((unused));
static void regalloc_set_hint_temp(RegAllocator *ra, int interval_idx, int hint_temp) {
    if (!ra || interval_idx < 0 || (size_t)interval_idx >= ra->interval_count) return;
    if (ra->intervals[interval_idx].hint_temp < 0 &&
        ra->intervals[interval_idx].hint_reg < 0) {
        ra->intervals[interval_idx].hint_temp = hint_temp;
    }
}

static void regalloc_set_hint_reg(RegAllocator *ra, int interval_idx, int hint_reg) __attribute__((unused));
static void regalloc_set_hint_reg(RegAllocator *ra, int interval_idx, int hint_reg) {
    if (!ra || interval_idx < 0 || (size_t)interval_idx >= ra->interval_count) return;
    if (ra->intervals[interval_idx].hint_temp < 0 &&
        ra->intervals[interval_idx].hint_reg < 0) {
        ra->intervals[interval_idx].hint_reg = hint_reg;
    }
}

/* Comparison function for sorting intervals by start position */
static int compare_intervals_by_start(const void *a, const void *b) __attribute__((unused));
static int compare_intervals_by_start(const void *a, const void *b) {
    const LiveInterval *ia = *(const LiveInterval **)a;
    const LiveInterval *ib = *(const LiveInterval **)b;
    if (ia->start < ib->start) return -1;
    if (ia->start > ib->start) return 1;
    return 0;
}

/* Comparison function for sorting intervals by spill cost (descending) */
static int compare_intervals_by_cost(const void *a, const void *b) __attribute__((unused));
static int compare_intervals_by_cost(const void *a, const void *b) {
    const LiveInterval *ia = *(const LiveInterval **)a;
    const LiveInterval *ib = *(const LiveInterval **)b;

    /* Higher cost = higher priority (sort descending) */
    if (ia->spill_cost > ib->spill_cost) return -1;
    if (ia->spill_cost < ib->spill_cost) return 1;

    /* Tie-breaker: longer intervals get higher priority */
    size_t len_a = ia->end - ia->start;
    size_t len_b = ib->end - ib->start;
    if (len_a > len_b) return -1;
    if (len_a < len_b) return 1;

    return 0;
}

/* Expire old intervals (those that end before current position) */
static void expire_old_intervals(RegAllocator *ra, size_t current_pos) __attribute__((unused));
static void expire_old_intervals(RegAllocator *ra, size_t current_pos) {
    if (!ra) return;

    for (size_t i = 0; i < ra->active_count; ) {
        LiveInterval *active = ra->active[i];
        if (active->end < current_pos) {
            /* Free the register only if no other remaining active interval holds it */
            if (active->assigned_reg >= 0) {
                bool still_in_use = false;
                for (size_t j = 0; j < ra->active_count; j++) {
                    if (j != i && ra->active[j]->end >= current_pos &&
                        ra->active[j]->reg_class == active->reg_class &&
                        ra->active[j]->assigned_reg == active->assigned_reg) {
                        still_in_use = true;
                        break;
                    }
                }
                if (!still_in_use) {
                    if (active->reg_class == REG_CLASS_GPR) {
                        ra->gpr_free[active->assigned_reg] = true;
                    } else if (active->reg_class == REG_CLASS_GPR128 ||
                               active->reg_class == REG_CLASS_GPR64) {
                        ra->gpr_free[active->assigned_reg] = true;
                        if (active->assigned_reg_hi >= 0) {
                            ra->gpr_free[active->assigned_reg_hi] = true;
                        }
                    } else if (active->reg_class == REG_CLASS_XMM) {
                        ra->xmm_free[active->assigned_reg] = true;
                        if (zero_cc_get_target_traits(ra->target_isa)->regs.vec_aliases_xmm &&
                            active->assigned_reg < 32) {
                            ra->vec_free[active->assigned_reg] = true;
                        }
                    } else if (active->reg_class == REG_CLASS_VEC) {
                        ra->vec_free[active->assigned_reg] = true;
                        if (zero_cc_get_target_traits(ra->target_isa)->regs.vec_aliases_xmm &&
                            active->assigned_reg < XMM_COUNT) {
                            ra->xmm_free[active->assigned_reg] = true;
                        }
                    }
                }
            }
            /* Remove from active list */
            ra->active[i] = ra->active[ra->active_count - 1];
            ra->active_count--;
        } else {
            i++;
        }
    }
}

/* Check if a physical GPR is callee-saved for the target ISA */
static inline bool regalloc_is_callee_saved_gpr(const RegAllocator *ra, int phys_reg) {
    if (!ra || phys_reg < 0 || phys_reg >= GPR_COUNT) return false;
    uint32_t mask = ra->custom_callee_saved_gpr_mask ? ra->custom_callee_saved_gpr_mask
                                                     : zero_cc_get_target_traits(ra->target_isa)->regs.callee_saved_gpr_mask;
    return (mask & ~ra->call_clobbered_gpr_mask & (1u << phys_reg)) != 0;
}

/* A victim's pair may have come from the general pool. A call-live
 * replacement can inherit it only when both halves survive the call. */
static inline bool regalloc_pair_survives_call(const RegAllocator *ra, const LiveInterval *pair) {
    int lo = pair->assigned_reg;
    int hi = pair->assigned_reg_hi;
    if (lo < 0 || lo >= GPR_COUNT || hi < 0 || hi >= GPR_COUNT) return false;
    uint32_t mask = zero_cc_get_target_traits(ra->target_isa)->regs.pair_cs_mask;
    return (mask & (1u << lo)) != 0 && (mask & (1u << hi)) != 0;
}

/* Physical register an interval is pinned to: VREG_0/VREG_2 are the
 * pre-colored return registers; other intervals are pinned via fixed_reg
 * (ABI parameter slot pre-coloring). -1 = unpinned. */
static inline int regalloc_fixed_reg_of(const RegAllocator *ra, const LiveInterval *other) {
    if (other->temp_id == VREG_0) {
        return zero_cc_get_target_traits(ra->target_isa)->ret_gpr_lo;
    }
    if (other->temp_id == VREG_2) {
        return zero_cc_get_target_traits(ra->target_isa)->ret_gpr_hi;
    }
    return other->fixed_reg;
}

/* Check if a physical GPR conflicts with a pre-colored fixed interval
 * (VREG_0 / VREG_2 return registers, or an ABI parameter slot pinned via
 * regalloc_set_fixed_reg). The pinned register must not be handed to a
 * non-fixed interval whose live range overlaps the fixed interval's. */
static inline bool regalloc_reg_conflicts_fixed(const RegAllocator *ra, int phys_reg,
                                                const LiveInterval *interval) {
    if (!ra || !interval) return false;
    if (ra->fixed_interval_count < 256) {
        for (size_t k = 0; k < ra->fixed_interval_count; k++) {
            const LiveInterval *other = &ra->intervals[ra->fixed_interval_indices[k]];
            if (other->reg_class != REG_CLASS_GPR) continue;
            if (regalloc_fixed_reg_of(ra, other) != phys_reg) continue;
            if (!(interval->end < other->start || interval->start > other->end)) {
                return true;
            }
        }
        return false;
    }
    for (size_t i = 0; i < ra->interval_count; i++) {
        const LiveInterval *other = &ra->intervals[i];
        if (other->reg_class != REG_CLASS_GPR) continue;
        if (other->temp_id != VREG_0 && other->temp_id != VREG_2 && other->fixed_reg < 0) continue;
        if (regalloc_fixed_reg_of(ra, other) != phys_reg) continue;
        if (!(interval->end < other->start || interval->start > other->end)) {
            return true;
        }
    }
    return false;
}

/* Allocate a PAIR of GPRs for a REG_CLASS_GPR128 temp: `lo` is returned and
 * `hi` is stored on the interval. The two halves are distinct, free registers
 * drawn from `pool`; any in `cs_mask` are callee-saved (recorded in
 * used_callee_saved_gpr_mask so the prologue preserves the pair across calls).
 * Returns the low-half register, or -1 to spill. */
static int gpr128_alloc_pair(RegAllocator *ra, LiveInterval *interval,
                             const int *pool, size_t npool, uint32_t cs_mask) {
    int lo = -1, hi = -1;
    for (size_t i = 0; i < npool && lo < 0; i++) {
        int r = pool[i];
        if (r >= 0 && r < GPR_COUNT && ra->gpr_free[r] &&
            !regalloc_reg_conflicts_fixed(ra, r, interval)) {
            lo = r; ra->gpr_free[lo] = false;
            if ((cs_mask >> lo) & 1u) ra->used_callee_saved_gpr_mask |= (1u << lo);
        }
    }
    for (size_t i = 0; i < npool && hi < 0; i++) {
        int r = pool[i];
        if (r >= 0 && r != lo && r < GPR_COUNT && ra->gpr_free[r] &&
            !regalloc_reg_conflicts_fixed(ra, r, interval)) {
            hi = r; ra->gpr_free[hi] = false;
            if ((cs_mask >> hi) & 1u) ra->used_callee_saved_gpr_mask |= (1u << hi);
        }
    }
    if (lo >= 0 && hi >= 0) {
        interval->assigned_reg_hi = hi;
        return lo;
    }
    if (lo >= 0) ra->gpr_free[lo] = true;  /* release lo if no hi */
    return -1; /* spill */
}

/* Allocate a register for the given interval */
static int alloc_reg(RegAllocator *ra, LiveInterval *interval) __attribute__((unused));
static int alloc_reg(RegAllocator *ra, LiveInterval *interval) {
    if (!ra || !interval) return -1;

    const TargetTraits *traits = zero_cc_get_target_traits(ra->target_isa);
    const TargetRegDesc *regs = &traits->regs;

    /* Find a free register in the appropriate class */
    if (interval->reg_class == REG_CLASS_GPR) {
        if (interval->spans_call) {
            if (ra->spill_across_calls) {
                return -1;
            }
            uint32_t cs_mask = ra->custom_callee_saved_gpr_mask ? ra->custom_callee_saved_gpr_mask : regs->callee_saved_gpr_mask;
            cs_mask &= ~ra->call_clobbered_gpr_mask;
            /* x86-64 fixed asm operands can pin a callee-saved register
             * (e.g. =b). Reserve it across an overlapping call-live range
             * just as in the ordinary GPR pool and the spill-victim path. */
            for (int i = 0; i < GPR_COUNT; i++) {
                if ((cs_mask & (1u << i)) && ra->gpr_free[i] &&
                    !(ra->target_isa == ISA_X86_64 && regalloc_reg_conflicts_fixed(ra, i, interval))) {
                    ra->gpr_free[i] = false;
                    ra->used_callee_saved_gpr_mask |= (1u << i);
                    return i;
                }
            }
            /* Never assign a caller-saved GPR to an interval that spans a call; spill instead */
            return -1;
        }

        uint32_t cs_mask = ra->custom_callee_saved_gpr_mask ? ra->custom_callee_saved_gpr_mask : regs->callee_saved_gpr_mask;
        for (int pool_idx = 0; pool_idx < regs->alloc_pool_count; pool_idx++) {
            int phys_reg = regs->alloc_pool[pool_idx];
            if (regs->op_scratch_gpr >= 0 && phys_reg == regs->op_scratch_gpr) continue;
            if (interval->forbidden_mask && (interval->forbidden_mask & (1u << phys_reg))) continue;
            if (ra->gpr_free[phys_reg] && !regalloc_reg_conflicts_fixed(ra, phys_reg, interval)) {
                ra->gpr_free[phys_reg] = false;
                if (cs_mask & (1u << phys_reg)) {
                    ra->used_callee_saved_gpr_mask |= (1u << phys_reg);
                }
                return phys_reg;
            }
        }
    } else if (interval->reg_class == REG_CLASS_GPR128 || interval->reg_class == REG_CLASS_GPR64) {
        if (regs->pair_cs_pool && regs->pair_cs_pool_count > 0) {
            const int *pool = (interval->spans_call || !regs->pair_gp_pool)
                            ? regs->pair_cs_pool
                            : regs->pair_gp_pool;
            size_t npool = (interval->spans_call || !regs->pair_gp_pool)
                         ? (size_t)regs->pair_cs_pool_count
                         : (size_t)regs->pair_gp_pool_count;
            return gpr128_alloc_pair(ra, interval, pool, npool, regs->pair_cs_mask);
        }
        return -1;
    } else if (interval->reg_class == REG_CLASS_XMM) {
        /* The allocatable FP pool has no callee-saved registers. Spill an
         * FP interval that spans a call using the class-aware path (C8). */
        if (interval->spans_call) return -1;
        int num_fp = regs->num_fp_regs > 0 ? regs->num_fp_regs : 8;
        for (int i = 0; i < num_fp; i++) {
            if (i == regs->fp_scratch_reg1 || i == regs->fp_scratch_reg2) continue;
            if (ra->xmm_free[i] && !((regs->reserved_fp_mask | ra->extra_reserved_vec_mask) & (1u << i))) {
                ra->xmm_free[i] = false;
                /* x86/AArch64: VEC index i is the same physical
                 * register as xmm i - never double-allocate (C8). */
                if (regs->vec_aliases_xmm && i < 32) {
                    ra->vec_free[i] = false;
                }
                return i;
            }
        }
    } else if (interval->reg_class == REG_CLASS_VEC) {
        /* All vector registers are caller-saved across supported target ABIs */
        if (interval->spans_call) return -1;
        /* Vector register allocation (ISA-specific count) */
        int vec_count = VEC_COUNT(ra);
        /* x86-64: registers 16-31 exist only in EVEX encodings. A VEC temp
         * may take one only when every op that touches it is EVEX-encoded
         * (vec_evex_only, from live-range analysis); all other vector temps
         * stay in the low file that legacy SSE / VEX forms can name. */
        if (ra->target_isa == ISA_X86_64 && !interval->vec_evex_only && vec_count > 16)
            vec_count = 16;
        for (int i = 0; i < vec_count; i++) {
            if (!ra->vec_free[i]) continue;
            /* Reserve scratch registers defined in TargetRegDesc */
            if (i == regs->fp_scratch_reg1 || i == regs->fp_scratch_reg2) continue;
            if ((regs->reserved_vec_mask | ra->extra_reserved_vec_mask) & (1u << i)) continue;
            if (regs->vec_aliases_xmm) {
                /* x86/AArch64: vec i is the same physical register as xmm i (C8).
                 * The alias can only collide where the FP class can actually
                 * hold a register (i < num_fp_regs); above that, xmm_free is
                 * never set by FP allocation and must not block the extended
                 * vector file (x86-64 xmm16-31). */
                if (i < regs->num_fp_regs && !ra->xmm_free[i]) continue;
            }
            ra->vec_free[i] = false;
            if (regs->vec_aliases_xmm && i < XMM_COUNT) {
                ra->xmm_free[i] = false;
            }
            return i;
        }
    }

    return -1; /* No free register */
}

/* Spill an interval to memory */
static void spill_interval(RegAllocator *ra, LiveInterval *interval) __attribute__((unused));
static void spill_interval(RegAllocator *ra, LiveInterval *interval) {
    if (!ra || !interval) return;

    /* Vector spill slots are 16-byte aligned (reserve TWO 8-byte slots) */
    if (interval->reg_class == REG_CLASS_VEC) {
        /* Align to 16 bytes (two 8-byte slots) */
        if ((ra->next_spill_slot & 1) != 0) ra->next_spill_slot++;
        interval->spill_slot = ra->next_spill_slot;
        ra->next_spill_slot += 2;
    } else if (interval->reg_class == REG_CLASS_GPR128) {
        /* 128-bit integer: reserve TWO 8-byte GPR slots (16 bytes). The
         * backend loads/stores the (lo,hi) pair at offset (slot+1)*8. */
        interval->spill_slot = ra->next_spill_slot;
        ra->next_spill_slot += 2;
    } else if (interval->reg_class == REG_CLASS_GPR64) {
        /* Sprint 170 (rv32 i64): a 64-bit value fits ONE 8-byte slot (two
         * 4-byte words). The backend stores lo at slot*8 and hi at slot*8+4. */
        interval->spill_slot = ra->next_spill_slot++;
    } else {
        interval->spill_slot = ra->next_spill_slot++;
    }
    interval->is_spilled = true;
}


/* Sprint 561 (S-E): try the interval's coalescing preference before the
 * pool scan. Returns the register, or -1 to fall back to alloc_reg.
 *
 * The hint is only a preference; every safety rule alloc_reg enforces is
 * re-checked here: allocatable register, not a scratch, not forbidden by
 * an inline-asm clobber, no conflict with a pre-colored fixed interval,
 * and a call-spanning interval may only take a callee-saved GPR (never an
 * FP/vector register, which are caller-saved on every supported ABI).
 *
 * Holder rule: the register must be free, or held solely by the hint
 * interval itself. Sharing with the hint interval is the point of the
 * hint and is safe by construction of the recording sites in
 * live_range_compute (the source dies at the copy / two-address op, or
 * the destination's old value is dead before the source is defined).
 * expire_old_intervals never frees a register another active interval
 * still holds, so the shared register survives either interval expiring
 * first. Pair classes (GPR128/GPR64) take no hints. */
static int regalloc_try_hint(RegAllocator *ra, LiveInterval *interval) __attribute__((unused));
static int regalloc_try_hint(RegAllocator *ra, LiveInterval *interval) {
    if (!ra || !interval) return -1;
    if (interval->reg_class == REG_CLASS_GPR128 ||
        interval->reg_class == REG_CLASS_GPR64) return -1;
    if (interval->hint_temp < 0 && interval->hint_reg < 0) return -1;

    const TargetTraits *traits = zero_cc_get_target_traits(ra->target_isa);
    const TargetRegDesc *regs = &traits->regs;

    const LiveInterval *hint_iv = NULL;
    int reg = interval->hint_reg;
    if (reg < 0) {
        int ht = interval->hint_temp;
        if (ht < 0 || ht >= 65536) return -1;
        int32_t idx = ra->temp_to_interval[ht];
        if (idx < 0 || (size_t)idx >= ra->interval_count) return -1;
        hint_iv = &ra->intervals[idx];
        if (hint_iv->reg_class != interval->reg_class) return -1;
        if (hint_iv->is_spilled || hint_iv->assigned_reg < 0) return -1;
        reg = hint_iv->assigned_reg;
    }

    if (interval->reg_class == REG_CLASS_GPR) {
        if (reg < 0 || reg >= GPR_COUNT) return -1;
        if (!(regs->allocatable_gpr_mask & (1u << reg))) return -1;
        if (regs->op_scratch_gpr >= 0 && reg == regs->op_scratch_gpr) return -1;
        if (interval->forbidden_mask & (1u << reg)) return -1;
        if (regalloc_reg_conflicts_fixed(ra, reg, interval)) return -1;
        if (interval->spans_call) {
            if (ra->spill_across_calls) return -1;
            if (!regalloc_is_callee_saved_gpr(ra, reg)) return -1;
        }
    } else if (interval->reg_class == REG_CLASS_XMM) {
        if (interval->spans_call) return -1;
        int num_fp = regs->num_fp_regs > 0 ? regs->num_fp_regs : 8;
        if (reg < 0 || reg >= num_fp) return -1;
        if ((regs->reserved_fp_mask | ra->extra_reserved_vec_mask) & (1u << reg)) return -1;
        if (reg == regs->fp_scratch_reg1 || reg == regs->fp_scratch_reg2) return -1;
    } else if (interval->reg_class == REG_CLASS_VEC) {
        if (interval->spans_call) return -1;
        int vec_count = VEC_COUNT(ra);
        if (ra->target_isa == ISA_X86_64 && !interval->vec_evex_only && vec_count > 16)
            vec_count = 16;
        if (reg < 0 || reg >= vec_count) return -1;
        if (reg == regs->fp_scratch_reg1 || reg == regs->fp_scratch_reg2) return -1;
        if ((regs->reserved_vec_mask | ra->extra_reserved_vec_mask) & (1u << reg)) return -1;
    } else {
        return -1;
    }

    /* Holder rule (see header comment). */
    for (size_t j = 0; j < ra->active_count; j++) {
        const LiveInterval *active = ra->active[j];
        if (active == interval || active == hint_iv) continue;
        if (active->is_spilled || active->assigned_reg < 0) continue;
        bool same_class = active->reg_class == interval->reg_class;
        bool alias = regs->vec_aliases_xmm &&
            ((active->reg_class == REG_CLASS_XMM && interval->reg_class == REG_CLASS_VEC) ||
             (active->reg_class == REG_CLASS_VEC && interval->reg_class == REG_CLASS_XMM));
        if (!same_class && !alias) continue;
        if (active->assigned_reg == reg || active->assigned_reg_hi == reg) return -1;
    }

    if (interval->reg_class == REG_CLASS_GPR) {
        ra->gpr_free[reg] = false;
        if (regalloc_is_callee_saved_gpr(ra, reg)) {
            ra->used_callee_saved_gpr_mask |= (1u << reg);
        }
    } else if (interval->reg_class == REG_CLASS_XMM) {
        ra->xmm_free[reg] = false;
        if (regs->vec_aliases_xmm && reg < 32) ra->vec_free[reg] = false;
    } else {
        ra->vec_free[reg] = false;
        if (regs->vec_aliases_xmm && reg < XMM_COUNT) ra->xmm_free[reg] = false;
    }
    return reg;
}


/* Sprint 561: true when another active interval holds the same register
 * as `active` (a coalesced hint pair). Stealing such a register would
 * leave the partner interval assigned to a register the thief now owns,
 * so spill selection must skip shared-register victims. */
static bool regalloc_reg_shared_active(RegAllocator *ra, const LiveInterval *active) {
    const TargetRegDesc *regs = &zero_cc_get_target_traits(ra->target_isa)->regs;
    for (size_t j = 0; j < ra->active_count; j++) {
        const LiveInterval *other = ra->active[j];
        if (other == active || other->is_spilled || other->assigned_reg < 0) continue;
        bool same_class = other->reg_class == active->reg_class;
        bool alias = regs->vec_aliases_xmm &&
            ((other->reg_class == REG_CLASS_XMM && active->reg_class == REG_CLASS_VEC) ||
             (other->reg_class == REG_CLASS_VEC && active->reg_class == REG_CLASS_XMM));
        if (!same_class && !alias) continue;
        if (other->assigned_reg == active->assigned_reg ||
            other->assigned_reg_hi == active->assigned_reg) return true;
    }
    return false;
}

/* Perform linear-scan register allocation */
static void regalloc_allocate(RegAllocator *ra) __attribute__((unused));
static void regalloc_allocate(RegAllocator *ra) {
    if (!ra || ra->interval_count == 0) {
        return;
    }

    /* Profile: count total intervals */
    for (size_t i = 0; i < ra->interval_count; i++) {
        opt_profile_count_regalloc_interval();
    }

    /* Always sort by start position for correct expiration handling */
    /* Cost-based decisions are made during spill selection, not initial ordering */
    LiveInterval **sorted = malloc(ra->interval_count * sizeof(LiveInterval *));
    if (!sorted) return;

    for (size_t i = 0; i < ra->interval_count; i++) {
        sorted[i] = &ra->intervals[i];
    }

    qsort(sorted, ra->interval_count, sizeof(LiveInterval *), compare_intervals_by_start);

    /* Allocate active array */
    ra->active = malloc(ra->interval_count * sizeof(LiveInterval *));
    if (!ra->active) {
        free(sorted);
        return;
    }
    ra->active_capacity = ra->interval_count;

    /* Process each interval */
    for (size_t i = 0; i < ra->interval_count; i++) {
        LiveInterval *current = sorted[i];

        /* Expire old intervals */
        expire_old_intervals(ra, current->start);

        /* Try to allocate a register (VREG_0 is pre-colored to return register) */
        int reg;
        if (current->temp_id == VREG_0) {
            reg = zero_cc_get_target_traits(ra->target_isa)->ret_gpr_lo;
            ra->gpr_free[reg] = false;
        } else if (current->temp_id == VREG_2) {
            reg = zero_cc_get_target_traits(ra->target_isa)->ret_gpr_hi;
            ra->gpr_free[reg] = false;
        } else if (current->fixed_reg >= 0) {
            /* ABI parameter slot pre-coloring (Sprint 117): the argument value
             * arrives in that register at function entry, so the interval's
             * natural home is the slot itself — no materialization move is
             * needed, and no other interval can hold the slot during the
             * parameter's live range (conflict check). The LRA clash check
             * guarantees no other fixed interval overlaps on this register;
             * if the slot is somehow held, fall back to a normal register —
             * the OP_PARAM_LOAD emission then moves the value in. */
            reg = current->fixed_reg;
            if (current->no_spill && current->forbidden_mask &&
                (current->forbidden_mask & (1u << reg))) {
                /* Sprint 135: a fixed-register asm operand (a/b/d/S/D) whose
                 * register the template itself clobbers is unsatisfiable. */
                ra->asm_pressure_fail = true;
                reg = -1;
            } else if (!ra->gpr_free[reg]) {
                if (current->no_spill) {
                    ra->asm_pressure_fail = true;
                    reg = -1;
                } else {
                    reg = alloc_reg(ra, current);
                }
            }
        } else {
            /* Sprint 561: coalescing preference first, pool scan as
             * fallback (regalloc_try_hint re-checks every safety rule). */
            reg = regalloc_try_hint(ra, current);
            if (reg < 0) reg = alloc_reg(ra, current);
        }

        if (reg >= 0) {
            /* Successfully allocated a register */
            current->assigned_reg = reg;

            /* Add to active list */
            ra->active[ra->active_count++] = current;

            /* Keep active list sorted by end position */
            for (size_t j = ra->active_count - 1; j > 0; j--) {
                if (ra->active[j]->end < ra->active[j-1]->end) {
                    LiveInterval *tmp = ra->active[j];
                    ra->active[j] = ra->active[j-1];
                    ra->active[j-1] = tmp;
                } else {
                    break;
                }
            }
        } else {
            /* No free register - need to spill */
            LiveInterval *spill;

            if (ra->use_cost_based) {
                /* Cost-based spill decision: spill the interval with lowest cost */
                /* Compare current with all active intervals of the SAME register class */
                spill = current;

                for (size_t j = 0; j < ra->active_count; j++) {
                    LiveInterval *active = ra->active[j];
                    if (active->reg_class != current->reg_class) continue;
                    /* Pre-colored return value intervals cannot be spilled/stolen */
                    if (active->temp_id == VREG_0 || active->temp_id == VREG_2) continue;
                    /* Already-spilled intervals hold no register to hand over */
                    if (active->is_spilled) continue;
                    /* Sprint 135: inline-asm operand intervals never spill */
                    if (active->no_spill) continue;
                    /* Sprint 561: never steal a coalesced shared register */
                    if (regalloc_reg_shared_active(ra, active)) continue;
                    if (regalloc_reg_conflicts_fixed(ra, active->assigned_reg, current)) continue;
                    if (current->spans_call && current->reg_class == REG_CLASS_GPR &&
                        !regalloc_is_callee_saved_gpr(ra, active->assigned_reg)) {
                        continue;
                    }
                    if (current->spans_call &&
                        (current->reg_class == REG_CLASS_GPR128 || current->reg_class == REG_CLASS_GPR64) &&
                        !regalloc_pair_survives_call(ra, active)) {
                        continue;
                    }
                    /* All FP/SIMD registers are caller-saved: an interval
                     * spanning a call must spill, never steal (C8). Same for
                     * has_setjmp functions where call-spanning GPRs must stay
                     * on the stack across longjmp. */
                    if (current->spans_call &&
                        (ra->spill_across_calls || current->reg_class == REG_CLASS_XMM || current->reg_class == REG_CLASS_VEC)) {
                        continue;
                    }

                    /* Spill if active has lower cost than current spill candidate */
                    if (active->spill_cost < spill->spill_cost) {
                        spill = active;
                    } else if (active->spill_cost == spill->spill_cost) {
                        /* Tie-breaker: spill the one with furthest end point */
                        if (active->end > spill->end) {
                            spill = active;
                        }
                    }
                }
            } else {
                /* Classic linear-scan: spill the interval with furthest end point of same class */
                spill = current;
                for (size_t j = 0; j < ra->active_count; j++) {
                    LiveInterval *active = ra->active[j];
                    if (active->reg_class != current->reg_class) continue;
                    /* Pre-colored return value intervals cannot be spilled/stolen */
                    if (active->temp_id == VREG_0 || active->temp_id == VREG_2) continue;
                    /* Already-spilled intervals hold no register to hand over */
                    if (active->is_spilled) continue;
                    /* Sprint 135: inline-asm operand intervals never spill */
                    if (active->no_spill) continue;
                    /* Sprint 561: never steal a coalesced shared register */
                    if (regalloc_reg_shared_active(ra, active)) continue;
                    if (regalloc_reg_conflicts_fixed(ra, active->assigned_reg, current)) continue;
                    if (current->spans_call && current->reg_class == REG_CLASS_GPR &&
                        !regalloc_is_callee_saved_gpr(ra, active->assigned_reg)) {
                        continue;
                    }
                    if (current->spans_call &&
                        (current->reg_class == REG_CLASS_GPR128 || current->reg_class == REG_CLASS_GPR64) &&
                        !regalloc_pair_survives_call(ra, active)) {
                        continue;
                    }
                    /* All FP/SIMD registers are caller-saved: an interval
                     * spanning a call must spill, never steal (C8). Same for
                     * has_setjmp functions where call-spanning GPRs must stay
                     * on the stack across longjmp. */
                    if (current->spans_call &&
                        (ra->spill_across_calls || current->reg_class == REG_CLASS_XMM || current->reg_class == REG_CLASS_VEC)) {
                        continue;
                    }
                    if (active->end > spill->end) {
                        spill = active;
                    }
                }
            }

            if (spill->no_spill) {
                ra->asm_pressure_fail = true;
            }

            if (spill == current || spill->assigned_reg < 0) {
                /* Spill current interval (also when the "stolen" interval
                 * holds no register - stealing -1 leaves a dangling temp) */
                opt_profile_count_regalloc_spill(ra->use_cost_based);
                spill_interval(ra, current);
            } else {
                /* Spill the active interval and give its register to current */
                opt_profile_count_regalloc_spill(ra->use_cost_based);
                spill_interval(ra, spill);
                current->assigned_reg = spill->assigned_reg;
                if ((current->reg_class == REG_CLASS_GPR128 &&
                     spill->reg_class == REG_CLASS_GPR128) ||
                    (current->reg_class == REG_CLASS_GPR64 &&
                     spill->reg_class == REG_CLASS_GPR64)) {
                    /* Hand over the FULL (lo,hi) pair: the 128-bit / 64-bit
                     * value model needs both halves, and the spilled interval
                     * must release its claim on the hi register so its expiry
                     * (which only releases when assigned_reg >= 0) and any
                     * later lookup cannot treat it as still owned. (Sprint 109
                     * GPR128 steal fix: a stolen-lo-only interval left hi = -1,
                     * and the MC emitter then received register -1 for the
                     * high half, miscompiling under register pressure. The
                     * GPR64 (rv32 i64) case is the same bug class: a stolen-lo
                     * 64-bit pair left hi = -1, so the dispatch passed -1 as
                     * the high-half register - masked to t6 (31) in raw MC and
                     * named "a0" in the text path - silently clobbering the
                     * result/call-arg register.) */
                    current->assigned_reg_hi = spill->assigned_reg_hi;
                    spill->assigned_reg_hi = -1;
                }
                if (current->reg_class == REG_CLASS_GPR &&
                    regalloc_is_callee_saved_gpr(ra, current->assigned_reg)) {
                    ra->used_callee_saved_gpr_mask |= (1u << current->assigned_reg);
                }
                spill->assigned_reg = -1;

                /* Remove spilled interval from active list */
                for (size_t j = 0; j < ra->active_count; j++) {
                    if (ra->active[j] == spill) {
                        ra->active[j] = ra->active[ra->active_count - 1];
                        ra->active_count--;
                        break;
                    }
                }

                /* Add current to active list */
                ra->active[ra->active_count++] = current;
            }
        }
    }

    free(sorted);
}

/* Spill costs are computed in live_range_compute (Sprint 561): loop-depth
 * weighted def/use counts per temp. The former helpers here detected loops
 * through a NULL compiler pointer, so every interval kept cost 1 and the
 * cost-based spill choice degenerated to furthest-end - which spilled the
 * recycled scratch temp live across the whole function (sieve r16) ahead
 * of rarely-used promoted locals. */

/* =========================================================================
 * Callee-Saved Register Preservation
 * ========================================================================= */

/* Get the physical register assigned to a temp ID */
static int regalloc_get_reg_for_temp(RegAllocator *ra, int temp_id) __attribute__((unused));
static int regalloc_get_reg_for_temp(RegAllocator *ra, int temp_id) {
    const TargetTraits *traits = zero_cc_get_target_traits(ra ? ra->target_isa : ISA_X86_64);
    int def_ret_reg = traits->ret_gpr_lo;
    if (!ra || (uint32_t)temp_id == TEMP_NONE) return def_ret_reg;

    /* VREG_0 (rax / x0 / a0 / r0) and VREG_F0 (xmm0 / v0 / fa0 / d0) are fixed return registers */
    if (temp_id == VREG_0 || temp_id == VREG_F0) {
        return def_ret_reg;
    }

    if (temp_id == VREG_1 || temp_id == VREG_F1) {
        return traits->regs.vreg1_hw_reg;
    }

    /* VREG_2 (rdx / x1 / a1 / r1) is a fixed register for 9-16 byte struct returns */
    if (temp_id == VREG_2) {
        return traits->ret_gpr_hi;
    }

    if (temp_id == VREG_A32_R2 && ra->target_isa == ISA_AARCH32) return 2;

    if (zc_temp_is_vreg((uint32_t)temp_id)) {
        return zc_vreg_hw_num((uint32_t)temp_id);
    }

    if (temp_id >= 0 && temp_id < 65536) {
        int32_t idx = ra->temp_to_interval[temp_id];
        if (idx >= 0 && (size_t)idx < ra->interval_count) {
            if (ra->intervals[idx].is_spilled || ra->intervals[idx].assigned_reg < 0) {
                return def_ret_reg;  /* Spilled - use default */
            }
            return ra->intervals[idx].assigned_reg;
        }
        return def_ret_reg;
    }
    return def_ret_reg;  /* Not found - use default */
}

/* Get the HIGH-half physical register for a REG_CLASS_GPR128 / REG_CLASS_GPR64
 * temp (the low half is what regalloc_get_reg_for_temp returns). Returns -1
 * for non-pair temps or spilled pair temps (the caller must handle the
 * spilled case). */
static int regalloc_get_reg_hi_for_temp(RegAllocator *ra, int temp_id) __attribute__((unused));
static int regalloc_get_reg_hi_for_temp(RegAllocator *ra, int temp_id) {
    if (!ra || (uint32_t)temp_id == TEMP_NONE) return -1;
    if (temp_id >= 0 && temp_id < 65536) {
        int32_t idx = ra->temp_to_interval[temp_id];
        if (idx >= 0 && (size_t)idx < ra->interval_count) {
            LiveInterval *iv = &ra->intervals[idx];
            if ((iv->reg_class == REG_CLASS_GPR128 ||
                 iv->reg_class == REG_CLASS_GPR64) && !iv->is_spilled &&
                iv->assigned_reg >= 0 && iv->assigned_reg_hi >= 0) {
                return iv->assigned_reg_hi;
            }
        }
    }
    return -1;
}

/* Check if a temporary is spilled, returning its spill slot (or -1 if not spilled) */
static int regalloc_get_spill_slot_for_temp(RegAllocator *ra, int temp_id) __attribute__((unused));
static int regalloc_get_spill_slot_for_temp(RegAllocator *ra, int temp_id) {
    if (!ra || (uint32_t)temp_id == TEMP_NONE || zc_temp_is_vreg((uint32_t)temp_id)) return -1;
    if (temp_id >= 0 && temp_id < 65536) {
        int32_t idx = ra->temp_to_interval[temp_id];
        if (idx >= 0 && (size_t)idx < ra->interval_count) {
            if (ra->intervals[idx].is_spilled || ra->intervals[idx].assigned_reg < 0) {
                return ra->intervals[idx].spill_slot;
            }
            return -1;
        }
    }
    return -1;
}

/* Get register class for a temporary variable */
static RegClass regalloc_get_class_for_temp(RegAllocator *ra, int temp_id) __attribute__((unused));
static RegClass regalloc_get_class_for_temp(RegAllocator *ra, int temp_id) {
    if (!ra || (uint32_t)temp_id == TEMP_NONE) return REG_CLASS_GPR;
    if (zc_temp_is_fp_vreg((uint32_t)temp_id)) return REG_CLASS_XMM;
    if (zc_temp_is_vreg((uint32_t)temp_id)) return REG_CLASS_GPR;
    if (temp_id >= 0 && temp_id < 65536) {
        int32_t idx = ra->temp_to_interval[temp_id];
        if (idx >= 0 && (size_t)idx < ra->interval_count) {
            return ra->intervals[idx].reg_class;
        }
    }
    return REG_CLASS_GPR;
}

/* Get the number of intervals (for debugging) */
static size_t regalloc_get_interval_count(RegAllocator *ra) __attribute__((unused));
static size_t regalloc_get_interval_count(RegAllocator *ra) {
    return ra ? ra->interval_count : 0;
}

/* Get vector register name for a given ISA and register index */
static const char *regalloc_get_vec_reg_name(ZeroCCISA isa, int reg_idx) __attribute__((unused));
static const char *regalloc_get_vec_reg_name(ZeroCCISA isa, int reg_idx) {
    if (reg_idx < 0) return "none";
    const TargetTraits *traits = zero_cc_get_target_traits(isa);
    if (!traits->regs.vec_reg_names || reg_idx >= traits->regs.num_vec_regs) {
        return "invalid";
    }
    return traits->regs.vec_reg_names[reg_idx];
}

/* Get the number of vector registers for a given ISA */
static int regalloc_get_vec_reg_count(ZeroCCISA isa) __attribute__((unused));
static int regalloc_get_vec_reg_count(ZeroCCISA isa) {
    return zero_cc_get_target_traits(isa)->regs.num_vec_regs;
}

/* =========================================================================
 * Callee-Saved Register Preservation
 *
 * AMD64 System V ABI callee-saved GPRs: rbx, r12, r13, r14, r15.
 * In the allocator pool these are indices: 1=rbx, 8=r12, 9=r13, 10=r14, 11=r15.
 * Their VREG (physical encoding) values via idx_to_vreg[]:
 *   idx 1  → vreg 3  (rbx)
 *   idx 8  → vreg 12 (r12)
 *   idx 9  → vreg 13 (r13)
 *   idx 10 → vreg 14 (r14)
 *   idx 11 → vreg 15 (r15)
 *
 * We reserve fixed frame slots for these at the top of the frame:
 *   rbx  → [rbp - 8]
 *   r12  → [rbp - 16]
 *   r13  → [rbp - 24]
 *   r14  → [rbp - 32]
 *   r15  → [rbp - 40]
 *
 * The caller must start loc.stack_frame at CALLEE_SAVE_FRAME_RESERVE (48)
 * to ensure locals do not overlap with these reserved slots.
 * ========================================================================= */

/* Number of bytes reserved at the top of every frame for callee-save slots. */
#define CALLEE_SAVE_FRAME_RESERVE 48

#endif /* ZERO_CC_PARSER_REGALLOC_H */
