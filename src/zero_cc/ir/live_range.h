#ifndef ZERO_CC_PARSER_LIVE_RANGE_H
#define ZERO_CC_PARSER_LIVE_RANGE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"

/* Forward declarations to avoid circular includes */
typedef struct RegAllocator RegAllocator;

/*
 * Live Range Analysis for Two-Pass Code Generation
 *
 * Computes live intervals for temporary variables from IR instructions.
 * Used by the linear-scan register allocator to assign physical registers.
 */

/* Track definition and use of temporaries */
typedef struct TempUse {
    size_t instr_index;     /* Instruction index where temp is used/defined */
    int temp_id;            /* Temporary variable ID */
    bool is_def;            /* true = definition, false = use */
} TempUse;

/* Live range analysis state */
typedef struct LiveRangeAnalyzer {
    TempUse *uses;              /* Array of temp uses/defs */
    size_t use_count;           /* Number of uses */
    size_t use_capacity;        /* Capacity of uses array */

    /* Live intervals per temp */
    size_t *temp_def_pos;       /* Definition position per temp */
    size_t *temp_live_end;      /* Last use position per temp */
    RegClass *temp_reg_class;   /* Register class per temp (GPR or XMM) */
    int *param_slot;            /* Sprint 117: ABI int-arg slot register for
                                 * OP_PARAM_LOAD temps (-1 = not a parameter) */
    bool *temp_evex_op;         /* Temp is touched by at least one EVEX-encoded op */
    bool *temp_mixed_op;        /* Temp is touched by at least one non-EVEX op */
    size_t temp_capacity;       /* Capacity of temp arrays */

    /* Sprint 155: compact def/use bounds for physical/ABI VREG_* tokens */
    size_t vreg_def_pos[VREG_COUNT];
    size_t vreg_live_end[VREG_COUNT];

    /* Clobber tracking per instruction */
    bool *rax_clobbered;        /* True if rax is clobbered at instruction i */
    bool *rdx_clobbered;        /* True if rdx is clobbered at instruction i */
    size_t clobber_capacity;    /* Capacity of clobber arrays */

    /* OP_CALL instruction positions */
    size_t *call_positions;     /* Indices of OP_CALL instructions */
    size_t call_count;          /* Number of calls */
    size_t call_capacity;       /* Capacity of call_positions array */
} LiveRangeAnalyzer;

/* Initialize live range analyzer */
static void live_range_init(LiveRangeAnalyzer *lra) __attribute__((unused));
static void live_range_init(LiveRangeAnalyzer *lra) {
    if (!lra) return;

    lra->uses = NULL;
    lra->use_count = 0;
    lra->use_capacity = 0;

    lra->temp_def_pos = NULL;
    lra->temp_live_end = NULL;
    lra->temp_reg_class = NULL;
    lra->param_slot = NULL;
    lra->temp_evex_op = NULL;
    lra->temp_mixed_op = NULL;
    lra->temp_capacity = 0;

    for (int v = 0; v < VREG_COUNT; v++) {
        lra->vreg_def_pos[v] = SIZE_MAX;
        lra->vreg_live_end[v] = 0;
    }

    lra->rax_clobbered = NULL;
    lra->rdx_clobbered = NULL;
    lra->clobber_capacity = 0;

    lra->call_positions = NULL;
    lra->call_count = 0;
    lra->call_capacity = 0;
}

/* Free live range analyzer */
static void live_range_free(LiveRangeAnalyzer *lra) __attribute__((unused));
static void live_range_free(LiveRangeAnalyzer *lra) {
    if (!lra) return;

    free(lra->uses);
    free(lra->temp_def_pos);
    free(lra->temp_live_end);
    free(lra->temp_reg_class);
    free(lra->param_slot);
    free(lra->temp_evex_op);
    free(lra->temp_mixed_op);
    free(lra->rax_clobbered);
    free(lra->rdx_clobbered);
    free(lra->call_positions);

    lra->uses = NULL;
    lra->temp_def_pos = NULL;
    lra->temp_live_end = NULL;
    lra->temp_reg_class = NULL;
    lra->temp_evex_op = NULL;
    lra->temp_mixed_op = NULL;
    lra->rax_clobbered = NULL;
    lra->rdx_clobbered = NULL;
    lra->call_positions = NULL;
    lra->call_count = 0;
    lra->call_capacity = 0;
}

/* Mark a register as clobbered at a given instruction */
static void live_range_mark_clobber(LiveRangeAnalyzer *lra, size_t instr_index, int reg_id) __attribute__((unused));
static void live_range_mark_clobber(LiveRangeAnalyzer *lra, size_t instr_index, int reg_id) {
    if (!lra) return;

    /* Expand clobber arrays if needed */
    if (instr_index >= lra->clobber_capacity) {
        size_t new_cap = lra->clobber_capacity ? lra->clobber_capacity * 2 : 128;
        while (new_cap <= instr_index) new_cap *= 2;

        bool *new_rax = realloc(lra->rax_clobbered, new_cap * sizeof(bool));
        bool *new_rdx = realloc(lra->rdx_clobbered, new_cap * sizeof(bool));
        if (!new_rax || !new_rdx) return;

        lra->rax_clobbered = new_rax;
        lra->rdx_clobbered = new_rdx;
        lra->clobber_capacity = new_cap;

        /* Initialize new entries to false */
        for (size_t i = lra->clobber_capacity / 2; i < new_cap; i++) {
            lra->rax_clobbered[i] = false;
            lra->rdx_clobbered[i] = false;
        }
    }

    /* Mark the register as clobbered */
    if (reg_id == 0) {  /* rax */
        lra->rax_clobbered[instr_index] = true;
    } else if (reg_id == 2) {  /* rdx */
        lra->rdx_clobbered[instr_index] = true;
    }
}

/* Add a temp use/def */
static void live_range_add_use(LiveRangeAnalyzer *lra, size_t instr_index, int temp_id, bool is_def) __attribute__((unused));
static void live_range_add_use(LiveRangeAnalyzer *lra, size_t instr_index, int temp_id, bool is_def) {
    /* C2b/Sprint 155: user temp ids live in [16, VREG_TAG_BIT); physical
     * VREG_* tokens carry VREG_TAG_BIT and use the compact vreg_* arrays. */
    if (!lra || temp_id < 0 || (uint32_t)temp_id == TEMP_NONE) return;

    /* Expand uses array if needed */
    if (lra->use_count >= lra->use_capacity) {
        size_t new_cap = lra->use_capacity ? lra->use_capacity * 2 : 64;
        TempUse *new_uses = realloc(lra->uses, new_cap * sizeof(TempUse));
        if (!new_uses) return;
        lra->uses = new_uses;
        lra->use_capacity = new_cap;
    }

    TempUse *use = &lra->uses[lra->use_count++];
    use->instr_index = instr_index;
    use->temp_id = temp_id;
    use->is_def = is_def;

    if (zc_temp_is_vreg((uint32_t)temp_id)) {
        int vidx = zc_vreg_index((uint32_t)temp_id);
        if (is_def && lra->vreg_def_pos[vidx] == SIZE_MAX) {
            lra->vreg_def_pos[vidx] = instr_index;
        }
        if (instr_index > lra->vreg_live_end[vidx]) {
            lra->vreg_live_end[vidx] = instr_index;
        }
        return;
    }

    /* Expand temp arrays if needed */
    if ((size_t)temp_id >= lra->temp_capacity) {
        size_t new_cap = lra->temp_capacity ? lra->temp_capacity * 2 : 256;
        size_t new_temp = (size_t)temp_id + 1;
        if (new_cap < new_temp) new_cap = new_temp;

        size_t *new_def_pos = realloc(lra->temp_def_pos, new_cap * sizeof(size_t));
        if (!new_def_pos) return;

        size_t *new_live_end = realloc(lra->temp_live_end, new_cap * sizeof(size_t));
        if (!new_live_end) {
            free(new_def_pos);
            return;
        }

        RegClass *new_reg_class = realloc(lra->temp_reg_class, new_cap * sizeof(RegClass));
        if (!new_reg_class) {
            free(new_def_pos);
            free(new_live_end);
            return;
        }

        int *new_param_slot = realloc(lra->param_slot, new_cap * sizeof(int));
        if (!new_param_slot) {
            free(new_def_pos);
            free(new_live_end);
            free(new_reg_class);
            return;
        }

        bool *new_evex_op = realloc(lra->temp_evex_op, new_cap * sizeof(bool));
        if (!new_evex_op) {
            free(new_def_pos);
            free(new_live_end);
            free(new_reg_class);
            free(new_param_slot);
            return;
        }

        bool *new_mixed_op = realloc(lra->temp_mixed_op, new_cap * sizeof(bool));
        if (!new_mixed_op) {
            free(new_def_pos);
            free(new_live_end);
            free(new_reg_class);
            free(new_param_slot);
            free(new_evex_op);
            return;
        }

        /* Initialize new entries */
        for (size_t i = lra->temp_capacity; i < new_cap; i++) {
            new_def_pos[i] = SIZE_MAX;  /* Undefined */
            new_live_end[i] = 0;
            new_reg_class[i] = REG_CLASS_GPR;  /* Default to GPR */
            new_param_slot[i] = -1;  /* Not a parameter */
            new_evex_op[i] = false;
            new_mixed_op[i] = false;
        }

        lra->temp_def_pos = new_def_pos;
        lra->temp_live_end = new_live_end;
        lra->temp_reg_class = new_reg_class;
        lra->param_slot = new_param_slot;
        lra->temp_evex_op = new_evex_op;
        lra->temp_mixed_op = new_mixed_op;
        lra->temp_capacity = new_cap;
    }

    /* Track definition position (first def) */
    if (is_def && lra->temp_def_pos[temp_id] == SIZE_MAX) {
        lra->temp_def_pos[temp_id] = instr_index;
    }

    /* Update live end (last use) */
    if (instr_index > lra->temp_live_end[temp_id]) {
        lra->temp_live_end[temp_id] = instr_index;
    }
}

/* Compute live intervals from IR and add to register allocator */
static void live_range_compute(LiveRangeAnalyzer *lra, RegAllocator *ra, ZeroCCCompiler *c) __attribute__((unused));
static void live_range_compute(LiveRangeAnalyzer *lra, RegAllocator *ra, ZeroCCCompiler *c) {
    if (!lra || !ra) return;

    /* Detect loops to extend live intervals across backedges:
     * If a temp is defined before or within a loop and used within the loop,
     * its live interval must extend to at least the loop backedge (exit_idx)
     * so that its assigned physical register is preserved across loop iterations! */
    size_t instr_count = ir_get_count(c);
    int max_label = -1;
    for (size_t i = 0; i < instr_count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LABEL && (int)ins->label_idx > max_label) {
            max_label = (int)ins->label_idx;
        }
    }
    int *label_to_pos = NULL;
    if (max_label >= 0) {
        label_to_pos = (int *)malloc((max_label + 1) * sizeof(int));
        if (label_to_pos) {
            for (int i = 0; i <= max_label; i++) label_to_pos[i] = -1;
            for (size_t i = 0; i < instr_count; i++) {
                Instr *ins = ir_get(c, i);
                if (ins && ins->op == OP_LABEL) label_to_pos[ins->label_idx] = (int)i;
            }
        }
    }

    /* RISC-V flag liveness: RISC-V has no flags register. The backend
     * re-materializes a comparison predicate from the CMP/CMP_ZERO operand
     * registers at the consumer (OP_COND_SET / OP_JCOND), so those operand
     * intervals must extend from the flag producer to the consumer (or to
     * the next flag producer / control-flow break, whichever comes first).
     * On ISAs with real flags (x86-64, AArch64) the EFLAGS/NZCV state is
     * independent of register allocation, so no extension is needed. */
    if (ra->target_isa == ISA_RISCV64 || ra->target_isa == ISA_RISCV32) {
        size_t *flag_end = (size_t *)malloc(instr_count * sizeof(size_t));
        if (flag_end) {
            for (size_t i = 0; i < instr_count; i++) flag_end[i] = i;
            for (size_t i = 0; i < instr_count; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins) continue;
                bool is_flag_def = (ins->flags_out == REG_FLAGS || ins->op == OP_CMP ||
                                    ins->op == OP_CMP_ZERO || ins->op == OP_CMP64);
                if (!is_flag_def) continue;
                for (size_t j = i + 1; j < instr_count; j++) {
                    Instr *nxt = ir_get(c, j);
                    if (!nxt) break;
                    if (nxt->flags_in == REG_FLAGS || nxt->op == OP_COND_SET || nxt->op == OP_JCOND) {
                        flag_end[i] = j; break;
                    }
                    if (nxt->flags_out == REG_FLAGS || nxt->op == OP_CMP ||
                        nxt->op == OP_CMP_ZERO || nxt->op == OP_CMP64) {
                        flag_end[i] = j - 1; break;
                    }
                    if (nxt->op == OP_LABEL || nxt->op == OP_JMP || nxt->op == OP_JMP_LABEL ||
                        nxt->op == OP_JE || nxt->op == OP_JNE || nxt->op == OP_JL ||
                        nxt->op == OP_JLE || nxt->op == OP_JG ||
                        nxt->op == OP_CALL || nxt->op == OP_CALL_INDIRECT ||
                        nxt->op == OP_SETJMP || nxt->op == OP_LONGJMP ||
                        nxt->op == OP_RET || nxt->op == OP_EPILOGUE) {
                        flag_end[i] = j - 1; break;
                    }
                }
            }
            for (size_t i = 0; i < instr_count; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins) continue;
                bool is_flag_def = (ins->flags_out == REG_FLAGS || ins->op == OP_CMP ||
                                    ins->op == OP_CMP_ZERO || ins->op == OP_CMP64);
                if (!is_flag_def) continue;
                int operands[2] = { (int)ins->temp_src1, (int)ins->temp_src2 };
                for (int k = 0; k < 2; k++) {
                    int t = operands[k];
                    if (t == TEMP_NONE || (size_t)t >= lra->temp_capacity) continue;
                    if (lra->temp_def_pos[t] == SIZE_MAX) continue;
                    if (flag_end[i] > lra->temp_live_end[t]) lra->temp_live_end[t] = flag_end[i];
                }
            }
            free(flag_end);
        }
    }

    /* Pre-collect loop backedges (hdr -> backedge_pos) once before the
     * per-temp loop, avoiding an O(temps * instrs) scan over the IR buffer. */
    typedef struct {
        size_t hdr;
        size_t backedge;
    } LRABackedge;
    LRABackedge *backedges = NULL;
    size_t backedge_count = 0;
    size_t backedge_cap = 0;
    if (label_to_pos) {
        for (size_t i = 0; i < instr_count; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins) continue;
            if (ins->op == OP_JMP || ins->op == OP_JE || ins->op == OP_JNE ||
                ins->op == OP_JL || ins->op == OP_JLE || ins->op == OP_JG || ins->op == OP_JCOND) {
                int lbl = (int)ins->label_idx;
                if (lbl >= 0 && lbl <= max_label) {
                    int hdr = label_to_pos[lbl];
                    if (hdr >= 0 && (size_t)hdr < i) {
                        if (backedge_count >= backedge_cap) {
                            size_t ncap = backedge_cap ? backedge_cap * 2 : 32;
                            LRABackedge *narr = (LRABackedge *)realloc(backedges, ncap * sizeof(LRABackedge));
                            if (!narr) break;
                            backedges = narr;
                            backedge_cap = ncap;
                        }
                        backedges[backedge_count].hdr = (size_t)hdr;
                        backedges[backedge_count].backedge = i;
                        backedge_count++;
                    }
                }
            } else if (ins->op == OP_JMP_INDIRECT) {
                /* Indirect jump can jump back to any previous label in the function. */
                for (int lbl = 0; lbl <= max_label; lbl++) {
                    int hdr = label_to_pos[lbl];
                    if (hdr >= 0 && (size_t)hdr < i) {
                        if (backedge_count >= backedge_cap) {
                            size_t ncap = backedge_cap ? backedge_cap * 2 : 32;
                            LRABackedge *narr = (LRABackedge *)realloc(backedges, ncap * sizeof(LRABackedge));
                            if (!narr) break;
                            backedges = narr;
                            backedge_cap = ncap;
                        }
                        backedges[backedge_count].hdr = (size_t)hdr;
                        backedges[backedge_count].backedge = i;
                        backedge_count++;
                    }
                }
            }
        }
    }

    /* On x86-64, idiv/div and 128-bit multiply implicitly read/write RAX (phys 0)
     * and RDX (phys 2). Register intervals at [i, i] for VREG_0 and VREG_2 so that
     * the register allocator never assigns RAX or RDX to any temp that is live
     * across or used at an OP_DIV, OP_MOD, or OP_MUL128 (the 128-bit mul uses
     * rdx:rax as its working product, so a live 64-bit value in rax/rdx would be
     * silently clobbered -- Sprint 109 GPR128 spill fix).
     * NOTE: these fixed-interval registrations must run BEFORE the per-temp loop
     * below so the Sprint 117 parameter pre-coloring clash check can see them
     * (an x86 int param #3 lives in RDX = VREG_2's pre-colored register). */
    if (ra->target_isa == ISA_X86_64) {
        for (size_t i = 0; i < instr_count; i++) {
            Instr *ins = ir_get(c, i);
            if (ins && (ins->op == OP_DIV || ins->op == OP_MOD || ins->op == OP_MUL128)) {
                regalloc_add_interval(ra, VREG_0, i, i, REG_CLASS_GPR);
                regalloc_add_interval(ra, VREG_2, i, i, REG_CLASS_GPR);
            }
            /* Sprint 539: lock cmpxchg implicitly reads/writes RAX
             * (expected in, actual out). Without a fixed interval
             * the allocator may keep a temp live across the CAS in
             * RAX (e.g. the address temp of a compound-assignment
             * retry loop at -O2), and the retry dereferences the
             * actual value as a pointer. */
            if (ins && (ins->op == OP_ATOMIC_CMPXCHG ||
                        ins->op == OP_ATOMIC_CMPXCHG_BOOL)) {
                regalloc_add_interval(ra, VREG_0, i, i, REG_CLASS_GPR);
                if (ins->op == OP_ATOMIC_CMPXCHG && ins->imm == 16) {
                    /* Sprint 574: cmpxchg16b also fixes rcx:rbx and
                     * rdx (VREG_1/3/2 on x86-64; conservative elsewhere). */
                    regalloc_add_interval(ra, VREG_1, i, i, REG_CLASS_GPR);
                    regalloc_add_interval(ra, VREG_2, i, i, REG_CLASS_GPR);
                    regalloc_add_interval(ra, VREG_3, i, i, REG_CLASS_GPR);
                }
            }
        }
    }

    /* Protect return registers across post-call reads (Sprint 109 return fix):
     * A call returning a 128-bit value or 9-16B struct produces result halves in
     * VREG_0 and VREG_2 (rdx on x86, x1 on aarch64, a1 on riscv).  If the caller
     * reads them in subsequent instructions (e.g. lo = VREG_0; hi = VREG_2), the
     * allocator must not assign the high return register to `lo` or any other temp
     * live during the copy window, which would overwrite the high half before it
     * is read. */
    for (size_t i = 0; i < instr_count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && (ins->op == OP_CALL || ins->op == OP_SYSCALL || ins->op == OP_CLONE)) {
            size_t end0 = i, end2 = i;
            for (size_t k = i + 1; k < instr_count && k <= i + 6; k++) {
                Instr *nxt = ir_get(c, k);
                if (!nxt) break;
                if (nxt->op == OP_CALL || nxt->op == OP_SYSCALL || nxt->op == OP_CLONE) break;
                if (nxt->temp_src1 == VREG_0 || nxt->temp_src2 == VREG_0) end0 = k;
                if (nxt->temp_src1 == VREG_2 || nxt->temp_src2 == VREG_2) end2 = k;
            }
            if (end0 > i) regalloc_add_interval(ra, VREG_0, i, end0, REG_CLASS_GPR);
            if (end2 > i) regalloc_add_interval(ra, VREG_2, i, end2, REG_CLASS_GPR);
        }
    }

    /* Sprint 155: register fixed intervals for explicitly defined VREG_0/VREG_2
     * before the user-temp loop so Sprint 117 parameter pre-coloring clash
     * checks see them. */
    {
        const int tracked_vregs[2] = { VREG_0, VREG_2 };
        for (int vi = 0; vi < 2; vi++) {
            int vreg_id = tracked_vregs[vi];
            int vidx = zc_vreg_index((uint32_t)vreg_id);
            if (lra->vreg_def_pos[vidx] == SIZE_MAX) continue;
            size_t start = lra->vreg_def_pos[vidx];
            size_t end = lra->vreg_live_end[vidx];
            if (backedge_count > 0) {
                bool changed = true;
                while (changed) {
                    changed = false;
                    for (size_t b = 0; b < backedge_count; b++) {
                        size_t hdr = backedges[b].hdr;
                        size_t i = backedges[b].backedge;
                        if (start < hdr && end >= hdr && end < i) {
                            end = i;
                            changed = true;
                        }
                    }
                }
            }
            if (start <= end) {
                regalloc_add_interval(ra, vreg_id, start, end, REG_CLASS_GPR);
            }
        }
    }

    /* Classify each temp by the encodings of the ops that touch it: a temp
     * used or defined by any non-EVEX op is "mixed" and (on x86-64) stays
     * in the low vector register file; a temp touched only by EVEX-encoded
     * ops may use registers 16-31. Runs after the scan above so the temp
     * arrays are at full capacity. */
    for (size_t i = 0; i < instr_count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        bool evex = ir_opcode_is_evex_vec(ins->op);
        uint32_t slots[3] = {ins->temp_dest, ins->temp_src1, ins->temp_src2};
        for (int s = 0; s < 3; s++) {
            uint32_t t = slots[s];
            if (t == TEMP_NONE || !zc_temp_is_user(t)) continue;
            if ((size_t)t >= lra->temp_capacity) continue;
            if (evex) lra->temp_evex_op[t] = true;
            else lra->temp_mixed_op[t] = true;
        }
    }


    /* Sprint 561 (S-E): loop-depth weighted spill costs. Each def/use of a
     * temp costs 10^depth at its position (depth from the backedge ranges
     * above, capped at 4), so an interval touched inside loops outranks a
     * rarely-touched long-lived one when the allocator must steal a
     * register. Before this every interval had cost 1 and the tie-break
     * (furthest end) spilled the recycled scratch temp whose merged
     * interval spans the whole function - sieve's r16 went through memory
     * on every use while promoted locals with a handful of references
     * kept callee-saved registers. */
    size_t *temp_spill_cost = NULL;
    size_t *temp_last_use = NULL;
    size_t *temp_ext_end = NULL;  /* live end extended across backedges */
    size_t *temp_first_use = NULL;  /* first textual use (loop-carried check) */
    if (lra->temp_capacity > 0) {
        temp_spill_cost = (size_t *)calloc(lra->temp_capacity, sizeof(size_t));
        temp_last_use = (size_t *)malloc(lra->temp_capacity * sizeof(size_t));
        temp_first_use = (size_t *)malloc(lra->temp_capacity * sizeof(size_t));
        if (temp_last_use) {
            for (size_t t = 0; t < lra->temp_capacity; t++) temp_last_use[t] = SIZE_MAX;
        }
        if (temp_first_use) {
            for (size_t t = 0; t < lra->temp_capacity; t++) temp_first_use[t] = SIZE_MAX;
        }
        int *depth = NULL;
        if (instr_count > 0) depth = (int *)calloc(instr_count, sizeof(int));
        if (depth) {
            for (size_t b = 0; b < backedge_count; b++) {
                for (size_t pos = backedges[b].hdr; pos <= backedges[b].backedge; pos++) {
                    depth[pos]++;
                }
            }
        }
        static const size_t depth_weight[5] = {1, 10, 100, 1000, 10000};
        for (size_t u = 0; u < lra->use_count; u++) {
            const TempUse *use = &lra->uses[u];
            if (!zc_temp_is_user((uint32_t)use->temp_id)) continue;
            if ((size_t)use->temp_id >= lra->temp_capacity) continue;
            if (!use->is_def && temp_last_use &&
                (temp_last_use[use->temp_id] == SIZE_MAX ||
                 use->instr_index > temp_last_use[use->temp_id])) {
                temp_last_use[use->temp_id] = use->instr_index;
            }
            if (!use->is_def && temp_first_use &&
                use->instr_index < temp_first_use[use->temp_id]) {
                temp_first_use[use->temp_id] = use->instr_index;
            }
            if (temp_spill_cost) {
                int d = (depth && use->instr_index < instr_count)
                        ? depth[use->instr_index] : 0;
                if (d > 4) d = 4;
                temp_spill_cost[use->temp_id] += depth_weight[d];
            }
        }
        free(depth);
        /* Extended live end per temp, mirroring the per-temp interval
         * extension below: a value defined before a loop and used inside
         * it is live until the backedge, however early its last textual
         * use sits. Hint eligibility (Sprint 561) must use this, not the
         * textual last use, or a coalesced destination overwrites a
         * loop-carried source (scan's string pointer). */
        temp_ext_end = (size_t *)malloc(lra->temp_capacity * sizeof(size_t));
        if (temp_ext_end) {
            for (size_t t = 0; t < lra->temp_capacity; t++) {
                size_t start = lra->temp_def_pos[t];
                if (lra->param_slot && lra->param_slot[t] >= 0) start = 0;
                size_t end = lra->temp_live_end[t];
                if (start != SIZE_MAX && backedge_count > 0) {
                    bool changed = true;
                    while (changed) {
                        changed = false;
                        for (size_t b = 0; b < backedge_count; b++) {
                            if (start < backedges[b].hdr &&
                                end >= backedges[b].hdr &&
                                end < backedges[b].backedge) {
                                end = backedges[b].backedge;
                                changed = true;
                            }
                        }
                    }
                }
                temp_ext_end[t] = end;
            }
        }
    }

    /* Process each temp that was defined */
    for (size_t temp_id = 0; temp_id < lra->temp_capacity; temp_id++) {
        if (lra->temp_def_pos[temp_id] == SIZE_MAX) {
            continue;  /* Temp was never defined */
        }

        int param_slot = (lra->param_slot && lra->param_slot[temp_id] >= 0)
                         ? lra->param_slot[temp_id] : -1;
        size_t start = lra->temp_def_pos[temp_id];
        size_t end = lra->temp_live_end[temp_id];
        if (param_slot >= 0) {
            /* Sprint 117: the ABI argument value already sits in its slot
             * register at function entry — liveness starts there, not at the
             * OP_PARAM_LOAD bookkeeping instruction. */
            start = 0;
        }

        /* Extend end position across any loop that contains uses of this temp.
         * Multiple nested loops may require fixed-point propagation (e.g. a
         * constant hoisted before an outer loop that is only directly used inside
         * an inner loop: first extends to the inner backedge, which is inside the
         * outer loop, and then extends to the outer backedge). */
        if (backedge_count > 0) {
            bool changed = true;
            while (changed) {
                changed = false;
                for (size_t b = 0; b < backedge_count; b++) {
                    size_t hdr = backedges[b].hdr;
                    size_t i = backedges[b].backedge;
                    if (start < hdr && end >= hdr && end < i) {
                        end = i;
                        changed = true;
                    }
                }
            }
        }

        /* Skip if start > end (shouldn't happen, but be safe) */
        if (start > end) continue;

        /* Determine register class from the defining instruction's opcode */
        RegClass reg_class = lra->temp_reg_class[temp_id];

        /* Does the value live across a call? For parameters `start` is the
         * entry-extended position (a caller-saved slot is clobbered by any
         * call in the window). */
        bool spans_call = false;
        if (lra->call_count > 0) {
            for (size_t c = 0; c < lra->call_count; c++) {
                size_t call_pos = lra->call_positions[c];
                if (start < call_pos && end > call_pos) {
                    spans_call = true;
                    break;
                }
            }
        }

        /* Sprint 117 clash check: no other fixed interval (a VREG_0/VREG_2
         * return/scratch guard, or an earlier parameter's slot) may overlap
         * this parameter's window on the same register. If one does, the
         * value cannot be pre-colored to the slot for the whole window. */
        bool clash = false;
        if (param_slot >= 0) {
            for (size_t k = 0; k < ra->fixed_interval_count; k++) {
                const LiveInterval *other = &ra->intervals[ra->fixed_interval_indices[k]];
                if (other->reg_class != REG_CLASS_GPR) continue;
                if (regalloc_fixed_reg_of(ra, other) != param_slot) continue;
                if (!(end < other->start || start > other->end)) {
                    clash = true;
                    break;
                }
            }
        }

        /* Add interval to register allocator */
        int int_idx = regalloc_add_interval(ra, (int)temp_id, start, end, reg_class);

        if (int_idx >= 0 && reg_class == REG_CLASS_VEC &&
            lra->temp_evex_op[temp_id] && !lra->temp_mixed_op[temp_id]) {
            ra->intervals[int_idx].vec_evex_only = true;
        }

        if (int_idx >= 0 && spans_call) {
            regalloc_set_interval_spans_call(ra, int_idx, true);
        }

        if (int_idx >= 0 && temp_spill_cost && temp_spill_cost[temp_id] > 0) {
            ra->intervals[int_idx].spill_cost = temp_spill_cost[temp_id];
        }

        if (param_slot >= 0 && int_idx >= 0) {
            if ((ra->target_isa != ISA_X86_64 || param_slot != 1) && !spans_call && !clash) {
                /* Pre-color the whole interval to the ABI slot: no
                 * materialization move is needed, and the conflict check keeps
                 * every other interval off the slot during the live window. */
                regalloc_set_fixed_reg(ra, int_idx, param_slot);
            } else {
                /* The value sits in the ABI slot from entry until the
                 * OP_PARAM_LOAD moves it into the allocated register; reserve
                 * the slot for that window only. */
                int guard_idx = regalloc_add_interval(ra, (int)temp_id, 0,
                                                      lra->temp_def_pos[temp_id],
                                                      reg_class);
                if (guard_idx >= 0) {
                    regalloc_set_fixed_reg(ra, guard_idx, param_slot);
                }
            }
        }

        /* Sprint 135: inline-asm operand temps are no_spill (the template
         * references them at the OP_ASM site); a fixed-register constraint
         * (a/b/c/d/S/D) pre-colors the interval like an ABI parameter slot.
         * Registers the template clobbers are forbidden for the operand. */
        if (c && c->asm_st.operand_count > 0 && int_idx >= 0) {
            for (size_t k = 0; k < c->asm_st.operand_count; k++) {
                if (c->asm_st.operand_temps[k] != (int)temp_id) continue;
                regalloc_set_no_spill(ra, int_idx);
                if (c->asm_st.fixed_regs && c->asm_st.fixed_regs[k] >= 0) {
                    regalloc_set_fixed_reg(ra, int_idx, c->asm_st.fixed_regs[k]);
                }
                /* Sprint 154: the payload is in-stream - find this
                 * operand's OP_ASM anchor(s) and forbid their clobbered
                 * regs (same accumulation as the former side-table scan). */
                size_t n_ir = ir_get_count(c);
                for (size_t a = 0; a < n_ir; a++) {
                    const Instr *anchor = ir_get(c, a);
                    if (!anchor || anchor->op != OP_ASM) continue;
                    uint32_t mask = (uint32_t)(uint16_t)anchor->imm;
                    if (!mask) continue;
                    int op_count = (int)anchor->temp_dest;
                    for (int o = 0; o < op_count; o++) {
                        const Instr *arg = ir_get(c, a + 1 + (size_t)o);
                        if (!arg || arg->op != OP_ASM_ARG) break;
                        if (arg->temp_src1 != (uint32_t)temp_id) continue;
                        regalloc_set_forbidden(ra, int_idx, mask);
                    }
                }
                break;
            }
        }
    }


    /* Sprint 561 (S-E): coalescing preference hints. Recorded here, where
     * def/use positions are known; regalloc_try_hint validates the actual
     * register choice at allocation time. Sites:
     *  - copy dest = src where src dies at the copy and dest is born
     *    there: dest prefers src's register (copy elides);
     *  - copy dest = src where src dies at the copy and dest's old value
     *    is already dead when src is defined (the promoted-local update
     *    shape `t = x + 1; x = t`): src prefers dest's register, so the
     *    arithmetic writes x's register directly and the copy elides;
     *  - two-address ALU dest = src1 op src2 where src1 dies there and
     *    dest is born there: dest prefers src1's register (the emitter's
     *    mov dest,src1 elides; src2 is never hinted - the mov would
     *    overwrite it before the op reads it);
     *  - x86-64 -O2/-O3 scalar double multiply dest = src1 * src2 under
     *    the same death/birth proof (Sprint 638): dest prefers src1's
     *    register so the two-address mulsd's leading movsd elides.
     *    OP_FMUL is binary64 semantics (single-precision results compute
     *    double-width and round); other FP ops, vector ops, other
     *    targets and -O0/-O1 are untouched.
     * Call-argument ABI-slot hints are deliberately absent: emitters
     * move argument temps into place sequentially, so an argument temp
     * sitting in another argument's destination register is clobbered
     * before its own move (aarch32 varargs, ilp32 fuzz seed 1). Until
     * every backend sequentializes the argument parallel copy, no
     * temp is hinted into an argument register.
     *  - copy to/from the return register: prefers that register.
     * Every source hint also requires the source interval to end at the
     * site (backedge-extended live end == i): a later redefinition of
     * the recycled
     * source temp would write the shared register and clobber the
     * destination value. The reverse copy hint additionally requires a
     * single-definition source, whose whole interval is the segment the
     * dead-old-value proof covers. A temp used textually before its
     * first definition is loop-carried (the use observes the previous
     * iteration's value); such temps take no hint in either direction,
     * because the shared register is rewritten by the partner temp
     * between that use and the hint site in execution order.
     * First hint per interval wins (regalloc_set_hint_*). */
    if (temp_last_use && temp_ext_end && temp_first_use && lra->temp_capacity > 0) {
        size_t *last_def_before = (size_t *)malloc(lra->temp_capacity * sizeof(size_t));
        size_t *last_use_before = (size_t *)malloc(lra->temp_capacity * sizeof(size_t));
        if (last_def_before && last_use_before) {
            for (size_t t = 0; t < lra->temp_capacity; t++) {
                last_def_before[t] = SIZE_MAX;
                last_use_before[t] = SIZE_MAX;
            }
            const TargetTraits *traits = zero_cc_get_target_traits(ra->target_isa);
            size_t use_ptr = 0;
            for (size_t i = 0; i < instr_count; i++) {
                const Instr *ins = ir_get(c, i);
                if (ins) {
                    uint32_t d = ins->temp_dest;
                    uint32_t s1 = ins->temp_src1;
                    bool d_user = zc_temp_is_user(d) && (size_t)d < lra->temp_capacity;
                    bool s1_user = zc_temp_is_user(s1) && (size_t)s1 < lra->temp_capacity;
                    if (ins->op == OP_MOV_REG && d_user && s1_user && d != s1 &&
                        lra->temp_reg_class[d] == lra->temp_reg_class[s1] &&
                        temp_last_use[s1] == i &&
                        temp_ext_end[s1] == i) {
                        if (lra->temp_def_pos[d] == i &&
                            temp_first_use[d] >= i) {
                            regalloc_set_hint_temp(ra, ra->temp_to_interval[d], (int)s1);
                        } else if (last_def_before[s1] != SIZE_MAX &&
                                   lra->temp_def_pos[s1] == last_def_before[s1] &&
                                   temp_first_use[s1] >= lra->temp_def_pos[s1] &&
                                   (last_def_before[d] == SIZE_MAX ||
                                    last_def_before[d] <= last_def_before[s1]) &&
                                   (last_use_before[d] == SIZE_MAX ||
                                    last_use_before[d] <= last_def_before[s1])) {
                            regalloc_set_hint_temp(ra, ra->temp_to_interval[s1], (int)d);
                        }
                    } else if (ins->op == OP_MOV_REG && d_user &&
                               (s1 == (uint32_t)VREG_0 || s1 == (uint32_t)VREG_2) &&
                               lra->temp_def_pos[d] == i &&
                               temp_first_use[d] >= i &&
                               lra->temp_reg_class[d] == REG_CLASS_GPR) {
                        regalloc_set_hint_reg(ra, ra->temp_to_interval[d],
                            s1 == (uint32_t)VREG_0 ? traits->ret_gpr_lo
                                                   : traits->ret_gpr_hi);
                    } else if (ins->op == OP_MOV_REG && s1_user &&
                               (d == (uint32_t)VREG_0 || d == (uint32_t)VREG_2) &&
                               temp_last_use[s1] == i &&
                               temp_ext_end[s1] == i &&
                               temp_first_use[s1] >= lra->temp_def_pos[s1] &&
                               lra->temp_reg_class[s1] == REG_CLASS_GPR) {
                        regalloc_set_hint_reg(ra, ra->temp_to_interval[s1],
                            d == (uint32_t)VREG_0 ? traits->ret_gpr_lo
                                                  : traits->ret_gpr_hi);
                    } else if ((ins->op == OP_ADD || ins->op == OP_SUB ||
                                ins->op == OP_AND || ins->op == OP_OR ||
                                ins->op == OP_XOR || ins->op == OP_MUL ||
                                ins->op == OP_SHL || ins->op == OP_SHR ||
                                ins->op == OP_SAR) &&
                               d_user && s1_user && d != s1 &&
                               lra->temp_def_pos[d] == i &&
                               temp_first_use[d] >= i &&
                               temp_last_use[s1] == i &&
                               temp_ext_end[s1] == i &&
                               lra->temp_reg_class[d] == lra->temp_reg_class[s1]) {
                        regalloc_set_hint_temp(ra, ra->temp_to_interval[d], (int)s1);
                    } else if (ins->op == OP_FMUL &&
                               ra->target_isa == ISA_X86_64 &&
                               c && c->opts.opt_level >= OPT_LEVEL_O2 &&
                               d_user && s1_user && d != s1 &&
                               lra->temp_def_pos[d] == i &&
                               temp_first_use[d] >= i &&
                               temp_last_use[s1] == i &&
                               temp_ext_end[s1] == i &&
                               temp_first_use[s1] >= lra->temp_def_pos[s1] &&
                               lra->temp_reg_class[d] == REG_CLASS_XMM &&
                               lra->temp_reg_class[s1] == REG_CLASS_XMM) {
                        /* Sprint 638: scalar double multiply prefers the
                         * proven-dead first operand's register, so the
                         * x86-64 two-address mulsd's leading movsd
                         * elides. Same death/birth proof as the integer
                         * two-address site above; operand order is
                         * unchanged and src2 is never hinted. */
                        regalloc_set_hint_temp(ra, ra->temp_to_interval[d], (int)s1);
                    }
                }
                /* Advance def/use trackers past position i. */
                while (use_ptr < lra->use_count &&
                       lra->uses[use_ptr].instr_index <= i) {
                    const TempUse *use = &lra->uses[use_ptr++];
                    if (!zc_temp_is_user((uint32_t)use->temp_id)) continue;
                    if ((size_t)use->temp_id >= lra->temp_capacity) continue;
                    if (use->is_def) last_def_before[use->temp_id] = use->instr_index;
                    else last_use_before[use->temp_id] = use->instr_index;
                }
            }
        }
        free(last_def_before);
        free(last_use_before);
    }
    free(temp_spill_cost);
    free(temp_last_use);
    free(temp_ext_end);
    free(temp_first_use);

    if (backedges) free(backedges);
    if (label_to_pos) free(label_to_pos);
}

/* Record a call position in the analyzer */
static void live_range_record_call(LiveRangeAnalyzer *lra, size_t instr_index) __attribute__((unused));
static void live_range_record_call(LiveRangeAnalyzer *lra, size_t instr_index) {
    if (!lra) return;
    if (lra->call_count >= lra->call_capacity) {
        size_t new_cap = lra->call_capacity ? lra->call_capacity * 2 : 16;
        size_t *new_arr = realloc(lra->call_positions, new_cap * sizeof(size_t));
        if (!new_arr) return;
        lra->call_positions = new_arr;
        lra->call_capacity = new_cap;
    }
    lra->call_positions[lra->call_count++] = instr_index;
}

/* Scan IR and record temp uses/defs */
static void live_range_scan_ir(LiveRangeAnalyzer *lra, const Instr *instrs, size_t instr_count, ZeroCCCompiler *c) __attribute__((unused));
static void live_range_scan_ir(LiveRangeAnalyzer *lra, const Instr *instrs, size_t instr_count, ZeroCCCompiler *c) {
    if (!lra || !instrs) return;

    for (size_t i = 0; i < instr_count; i++) {
        const Instr *instr = &instrs[i];

        /* Skip labels, dead/nop instructions, prologue, and unconditional jumps */
        if (instr->op == OP_LABEL || instr->op == OP_JMP || instr->op == OP_DEAD || instr->op == OP_NOP ||
            instr->op == OP_PARAM_SAVE_INT || instr->op == OP_PARAM_SAVE_FP || instr->op == OP_VARIADIC_SPILL) {
            continue;
        }

        /* OP_CALL packs argument temps in temp_src1, temp_src2, and imm (temp_dest is arg_count);
         * the complete list (5+ args) lives in the IR call-args side table.
         * OP_SYSCALL uses the identical packing - it clobbers a subset of what
         * a call clobers, so it is recorded as a call position (spans_call
         * barrier) with the same side-table argument liveness. */
        /* OP_CALL_ARG pseudo-instructions are part of the preceding OP_CALL/
         * OP_SYSCALL/OP_CLONE; they are skipped here and handled when that
         * call instruction is processed. OP_ASM_ARG/OP_ASM_LABEL are the
         * same for OP_ASM (Sprint 154). */
        if (instr->op == OP_CALL_ARG || instr->op == OP_CALL_FPSLOT ||
            instr->op == OP_CALL_RANGE || instr->op == OP_ASM_ARG ||
            instr->op == OP_ASM_LABEL) {
            continue;
        }

        if (instr->op == OP_SETJMP) {
            /* OP_SETJMP is a returns_twice boundary: any temp live across it
             * must be treated as call-spanning so it is never placed in a
             * caller-saved register clobbered before longjmp resumes here. */
            live_range_record_call(lra, i);
        }

        if (instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
            instr->op == OP_UDIV64 || instr->op == OP_UMOD64) {
            /* Sprint 173: the rv32 backend lowers these to a libgcc __*di3
             * call, which clobbers every caller-saved register - treat the
             * op as a call for interval/spill purposes (the GPR64 operand
             * pairs themselves sit in the callee-saved pool and survive). */
            live_range_record_call(lra, i);
        }

        if (c && c->tgt.isa == ISA_AARCH32 &&
            (instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
             instr->op == OP_SAR64)) {
            /* Sprint 448: the aarch32 backend lowers 64-bit shifts to a
             * zc_shl64/zc_shr64/zc_sar64 helper call returning the pair in
             * r0:r1, clobbering every caller-saved register. Without this
             * barrier the lvalue address temp of `w |= w << 8` could sit
             * in r1 across the call and the store through the clobbered
             * address faulted (zero_rt memset, n >= 8). Other targets
             * emit shifts inline, so the barrier is aarch32-only. */
            live_range_record_call(lra, i);
        }
        if (c && c->tgt.isa == ISA_X86_64 && !c->jit.mode &&
            instr->op == OP_TLS_LEA && c->opts.tls_model == 3) {
            /* Joint 10 Stage 3b (Sprint 1515): General-Dynamic TLS lowers to
             * `call __tls_get_addr@PLT` (ZC_TLS_MODEL_GLOBAL_DYNAMIC == 3). */
            live_range_record_call(lra, i);
        }

        if (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) {
            live_range_record_call(lra, i);
            int arg_count = (int)instr->temp_dest;
            /* Sprint 151c: args 0/1 in temp_src1/temp_src2 with is_fp in
             * cond/width; args 2+ in OP_CALL_ARG pseudo-instructions. */
            if (arg_count > 0 && instr->temp_src1 != TEMP_NONE) {
                live_range_add_use(lra, i, instr->temp_src1, false);
            }
            if (arg_count > 1 && instr->temp_src2 != TEMP_NONE) {
                live_range_add_use(lra, i, instr->temp_src2, false);
            }
            for (int a = 2; a < arg_count; a++) {
                size_t ca_idx = i + 1 + (a - 2);
                if (ca_idx >= (size_t)instr_count) break;
                const Instr *ca_instr = &instrs[ca_idx];
                if (ca_instr->op != OP_CALL_ARG) break;
                live_range_add_use(lra, i, ca_instr->temp_src1, false);
            }
            continue;
        }

        /* OP_ASM (Sprint 135; payload in-stream since Sprint 154): an
         * output r / in-out operand is DEFINED by the asm; an input r
         * operand and every m address temp is USED. An in-out temp is both
         * (same position, like an in-place op) so its pre-asm value (the
         * lvalue load the lowering emits) stays live in the operand
         * register across the template.  Operands live in the OP_ASM_ARG
         * run following the anchor (one per operand, template order). */
        if (instr->op == OP_ASM) {
            int op_count = (int)instr->temp_dest;
            for (int o = 0; o < op_count; o++) {
                size_t ai = i + 1 + (size_t)o;
                if (ai >= instr_count) break;
                const Instr *arg = &instrs[ai];
                if (arg->op != OP_ASM_ARG) break;
                uint32_t t = arg->temp_src1;
                if (t == TEMP_NONE) continue;
                int kind = (int)arg->cond;
                if (kind == ZC_ASM_OP_OUT_R || kind == ZC_ASM_OP_INOUT_R) {
                    live_range_add_use(lra, i, t, true);
                }
                if (kind == ZC_ASM_OP_IN_R || kind == ZC_ASM_OP_INOUT_R ||
                    kind == ZC_ASM_OP_OUT_M || kind == ZC_ASM_OP_IN_M) {
                    live_range_add_use(lra, i, t, false);
                }
            }
            continue;
        }

        /* OP_OVF_TRAP, OP_ASAN_CHECK, OP_RVV_VSSE, OP_RVV_VSUXEI, and OP_V128_SCATTER only READ their operands (temp_dest is a value,
         * not a definition). Carry all present temps as uses. */
        if (instr->op == OP_OVF_TRAP || instr->op == OP_ASAN_CHECK || instr->op == OP_RVV_VSSE || instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
            if (instr->temp_dest != TEMP_NONE) {
                live_range_add_use(lra, i, instr->temp_dest, false);
                if (zc_temp_is_user(instr->temp_dest) && (size_t)instr->temp_dest < lra->temp_capacity) {
                    if (instr->op == OP_RVV_VSSE || instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
                        lra->temp_reg_class[instr->temp_dest] = REG_CLASS_VEC;
                    }
                }
            }
            if (instr->temp_src1 != TEMP_NONE) {
                live_range_add_use(lra, i, instr->temp_src1, false);
                if (zc_temp_is_user(instr->temp_src1) && (size_t)instr->temp_src1 < lra->temp_capacity) {
                    if (instr->op == OP_RVV_VSSE || instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
                        lra->temp_reg_class[instr->temp_src1] = REG_CLASS_GPR;
                    }
                }
            }
            if (instr->temp_src2 != TEMP_NONE) {
                live_range_add_use(lra, i, instr->temp_src2, false);
                if (zc_temp_is_user(instr->temp_src2) && (size_t)instr->temp_src2 < lra->temp_capacity) {
                    if (instr->op == OP_RVV_VSSE) {
                        lra->temp_reg_class[instr->temp_src2] = REG_CLASS_GPR;
                    } else if (instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
                        lra->temp_reg_class[instr->temp_src2] = REG_CLASS_VEC;
                    }
                }
            }
            continue;
        }

        /* Record destination temp (definition) */
        if (instr->temp_dest != TEMP_NONE) {
            live_range_add_use(lra, i, instr->temp_dest, true);
            /* Set register class based on the defining instruction's opcode */
            if (zc_temp_is_user(instr->temp_dest) && (size_t)instr->temp_dest < lra->temp_capacity) {
                if (instr->op == OP_CVTTSD2SI) {
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_GPR;
                } else if (instr->op == OP_PARAM_LOAD) {
                    lra->temp_reg_class[instr->temp_dest] = instr->cond ? REG_CLASS_XMM : REG_CLASS_GPR;
                    if (instr->cond == 0) {
                        /* Sprint 117: record the ABI int-arg slot so the
                         * per-temp loop can pre-color the parameter interval
                         * to it (the value is live in that register from
                         * function entry). FP params keep the old behavior. */
                        const ISACallingConvention *conv = BE(c)->conv;
                        int ai = (int)instr->imm;
                        lra->param_slot[instr->temp_dest] =
                            (conv && ai >= 0 && ai < conv->int_arg_reg_count)
                            ? conv->int_arg_regs[ai] : -1;
                    }
                } else if (instr->op == OP_KMOVW_FROM_K1 || instr->op == OP_KMOVW_FROM_K ||
                           instr->op == OP_KORTESTW || instr->op == OP_V512_CMP_MASK ||
                           instr->op == OP_V128_CMP_MASK || instr->op == OP_V256_CMP_MASK ||
                           instr->op == OP_RVV_VSETVLI || instr->op == OP_RVV_VMV_X_S ||
                           instr->op == OP_SVE_CNT) {
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_GPR;
                } else if (instr->op == OP_RVV_VFMV_F_S) {
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_XMM;
                } else if (instr->op == OP_V128_HADD || instr->op == OP_V128_HMIN || instr->op == OP_V128_HMAX ||
                           instr->op == OP_SVE_ADDV || instr->op == OP_SVE_SMINV || instr->op == OP_SVE_SMAXV ||
                           instr->op == OP_SVE_FMINV || instr->op == OP_SVE_FMAXV ||
                           instr->op == OP_SVE_UMAXV || instr->op == OP_SVE_UMINV) {
                    lra->temp_reg_class[instr->temp_dest] = instr->imm64 ? REG_CLASS_XMM : REG_CLASS_GPR;
                } else if (ir_opcode_is_float(instr->op)) {
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_XMM;
                } else if (ir_opcode_is_simd(instr->op)) {
                    /* SIMD instructions produce vector register results */
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_VEC;
                } else if (instr->op == OP_ADD128 || instr->op == OP_SUB128 || instr->op == OP_MUL128 ||
                    instr->op == OP_AND128 || instr->op == OP_OR128 || instr->op == OP_XOR128 ||
                    instr->op == OP_NOT128 || instr->op == OP_NEG128 || instr->op == OP_SHL128 ||
                    instr->op == OP_SHR128 || instr->op == OP_SAR128 || instr->op == OP_MOV128 ||
                    instr->op == OP_LOAD128 || instr->op == OP_VOLATILE_LOAD128 || instr->op == OP_ZEXT64_128 || instr->op == OP_SEXT64_128 ||
                    instr->op == OP_MOV128_IMM || instr->op == OP_MK128 ||
                    (instr->op == OP_ATOMIC_CMPXCHG && instr->imm == 16)) {
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_GPR128;
                } else if (instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
                    instr->op == OP_MUL64 || instr->op == OP_AND64 ||
                    instr->op == OP_OR64 || instr->op == OP_XOR64 ||
                    instr->op == OP_NOT64 || instr->op == OP_NEG64 ||
                    instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
                    instr->op == OP_SAR64 || instr->op == OP_MOV64 ||
                    instr->op == OP_LOAD64 || instr->op == OP_ZEXT32_64 ||
                    instr->op == OP_SEXT32_64 || instr->op == OP_MOV64_IMM ||
                    instr->op == OP_MK64 ||
                    instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
                    instr->op == OP_UDIV64 || instr->op == OP_UMOD64) {
                    /* Sprint 170: rv32 64-bit pair result. */
                    lra->temp_reg_class[instr->temp_dest] = REG_CLASS_GPR64;
                }
            }
        }

        /* Record source temps (uses) */
        if (instr->temp_src1 != TEMP_NONE) {
            live_range_add_use(lra, i, instr->temp_src1, false);
            if (zc_temp_is_user(instr->temp_src1) && (size_t)instr->temp_src1 < lra->temp_capacity) {
                if (instr->op == OP_CVTSI2SD || instr->op == OP_VCVT_SI2SS || instr->op == OP_VCVT_SI2SD ||
                    instr->op == OP_VLOAD || instr->op == OP_V256_LOAD || instr->op == OP_V512_LOAD ||
                    instr->op == OP_AARCH64_LD1_F64X2 || instr->op == OP_AARCH64_ST1_F64X2 ||
                    instr->op == OP_V512_MASK_LOAD ||
                    instr->op == OP_V128_MASK_LOAD || instr->op == OP_V256_MASK_LOAD ||
                    instr->op == OP_V128_LOAD_STRIDED || instr->op == OP_V128_STORE_STRIDED ||
                    instr->op == OP_V128_LOAD_WIDEN || instr->op == OP_V128_STORE_NARROW ||
                    instr->op == OP_V128_GATHER || instr->op == OP_V128_SCATTER ||
                    instr->op == OP_V512_GATHERDPS || instr->op == OP_V512_SCATTERDPS ||
                    instr->op == OP_V512_PGATHERDD || instr->op == OP_V512_PSCATTERDD ||
                    instr->op == OP_V512_GATHERQPD || instr->op == OP_V512_SCATTERQPD ||
                    instr->op == OP_V512_PGATHERQQ || instr->op == OP_V512_PSCATTERQQ ||
                    instr->op == OP_V512_BROADCASTSS || instr->op == OP_V512_BROADCASTSD ||
                    instr->op == OP_VSTORE || instr->op == OP_V256_STORE || instr->op == OP_V512_STORE ||
                    instr->op == OP_V512_MASK_STORE ||
                    instr->op == OP_V128_MASK_STORE || instr->op == OP_V256_MASK_STORE ||
                    instr->op == OP_KMOVW_TO_K1 ||
                    instr->op == OP_KMOVW_TO_K ||
                    instr->op == OP_SVE_LD1 || instr->op == OP_SVE_ST1 ||
                    instr->op == OP_SVE_LD1_WIDEN || instr->op == OP_SVE_ST1_NARROW ||
                    instr->op == OP_SVE_PSTORE || instr->op == OP_SVE_PLOAD ||
                    instr->op == OP_RVV_VLE || instr->op == OP_RVV_VSE ||
                    instr->op == OP_RVV_VLE_WIDEN || instr->op == OP_RVV_VSE_NARROW ||
                    instr->op == OP_RVV_VLSE || instr->op == OP_RVV_VLUXEI ||
                    instr->op == OP_RVV_VSETVLI || instr->op == OP_RVV_VMV_V_X ||
                    (instr->op == OP_SVE_DUP && !instr->imm64) ||
                    instr->op == OP_VLOADSS || instr->op == OP_VLOADSD ||
                    instr->op == OP_VSTORESS || instr->op == OP_VSTORESD ||
                    instr->op == OP_VLOADSS_RAW || instr->op == OP_VSTORESS_RAW) {
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_GPR;
                } else if (instr->op == OP_RVV_VFMV_V_F ||
                           (instr->op == OP_SVE_DUP && instr->imm64)) {
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_XMM;
                } else if (instr->op == OP_CVTTSD2SI || instr->op == OP_FSTORE || instr->op == OP_FMOV ||
                    instr->op == OP_CVTSS2SD || instr->op == OP_CVTSD2SS ||
                    instr->op == OP_VCVT_SS2SI || instr->op == OP_VCVT_SD2SI ||
                    instr->op == OP_VADDSS || instr->op == OP_VSUBSS || instr->op == OP_VMULSS || instr->op == OP_VDIVSS ||
                    instr->op == OP_VADDSD || instr->op == OP_VSUBSD || instr->op == OP_VMULSD || instr->op == OP_VDIVSD ||
                    instr->op == OP_VMOVSS || instr->op == OP_VMOVSD || instr->op == OP_VCMPSS || instr->op == OP_VCMPSD) {
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_XMM;
                } else if (ir_opcode_is_simd(instr->op) || instr->op == OP_V512_CMP_MASK ||
                           instr->op == OP_V128_CMP_MASK || instr->op == OP_V256_CMP_MASK) {
                    /* SIMD instructions consume vector registers for sources */
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_VEC;
                } else if (instr->op == OP_ADD128 || instr->op == OP_SUB128 || instr->op == OP_MUL128 ||
                    instr->op == OP_AND128 || instr->op == OP_OR128 || instr->op == OP_XOR128 ||
                    instr->op == OP_NOT128 || instr->op == OP_NEG128 || instr->op == OP_SHL128 ||
                    instr->op == OP_SHR128 || instr->op == OP_SAR128 || instr->op == OP_CMP128 ||
                    instr->op == OP_MOV128 || instr->op == OP_STORE128 || instr->op == OP_TRUNC128_64 ||
                    instr->op == OP_LO128 || instr->op == OP_HI128) {
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_GPR128;
                } else if (instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
                    instr->op == OP_MUL64 || instr->op == OP_AND64 ||
                    instr->op == OP_OR64 || instr->op == OP_XOR64 ||
                    instr->op == OP_NOT64 || instr->op == OP_NEG64 ||
                    instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
                    instr->op == OP_SAR64 || instr->op == OP_CMP64 ||
                    instr->op == OP_MOV64 || instr->op == OP_STORE64 ||
                    instr->op == OP_TRUNC64_32 || instr->op == OP_HI64 ||
                    instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
                    instr->op == OP_UDIV64 || instr->op == OP_UMOD64) {
                    lra->temp_reg_class[instr->temp_src1] = REG_CLASS_GPR64;
                }
            }
        }
        if (instr->temp_src2 != TEMP_NONE) {
            live_range_add_use(lra, i, instr->temp_src2, false);
            if (zc_temp_is_user(instr->temp_src2) && (size_t)instr->temp_src2 < lra->temp_capacity) {
                if (instr->op == OP_FSTORE ||
                    instr->op == OP_V512_ADDPS_BCAST || instr->op == OP_V512_SUBPS_BCAST ||
                    instr->op == OP_V512_MULPS_BCAST || instr->op == OP_V512_DIVPS_BCAST ||
                    instr->op == OP_V512_ADDPD_BCAST || instr->op == OP_V512_SUBPD_BCAST ||
                    instr->op == OP_V512_MULPD_BCAST || instr->op == OP_V512_DIVPD_BCAST ||
                    instr->op == OP_V128_ADDPS_BCAST || instr->op == OP_V128_SUBPS_BCAST ||
                    instr->op == OP_V128_MULPS_BCAST || instr->op == OP_V128_DIVPS_BCAST ||
                    instr->op == OP_V128_ADDPD_BCAST || instr->op == OP_V128_SUBPD_BCAST ||
                    instr->op == OP_V128_MULPD_BCAST || instr->op == OP_V128_DIVPD_BCAST ||
                    instr->op == OP_V256_ADDPS_BCAST || instr->op == OP_V256_SUBPS_BCAST ||
                    instr->op == OP_V256_MULPS_BCAST || instr->op == OP_V256_DIVPS_BCAST ||
                    instr->op == OP_V256_ADDPD_BCAST || instr->op == OP_V256_SUBPD_BCAST ||
                    instr->op == OP_V256_MULPD_BCAST || instr->op == OP_V256_DIVPD_BCAST) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_GPR; /* base pointer */
                } else if (instr->op == OP_RVV_VLSE) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_GPR; /* stride */
                } else if (instr->op == OP_VSTORE || instr->op == OP_V256_STORE || instr->op == OP_V512_STORE || instr->op == OP_V512_MASK_STORE || instr->op == OP_V128_MASK_STORE || instr->op == OP_V256_MASK_STORE || instr->op == OP_SVE_ST1 || instr->op == OP_SVE_ST1_NARROW || instr->op == OP_RVV_VSE || instr->op == OP_RVV_VSE_NARROW || instr->op == OP_V128_STORE_STRIDED || instr->op == OP_V128_STORE_NARROW || instr->op == OP_V128_GATHER || instr->op == OP_V128_SCATTER ||
                           instr->op == OP_V512_GATHERDPS || instr->op == OP_V512_SCATTERDPS ||
                           instr->op == OP_V512_PGATHERDD || instr->op == OP_V512_PSCATTERDD ||
                           instr->op == OP_V512_GATHERQPD || instr->op == OP_V512_SCATTERQPD ||
                           instr->op == OP_V512_PGATHERQQ || instr->op == OP_V512_PSCATTERQQ) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_VEC; /* vector value to store or vector index */
                } else if (instr->op == OP_VSTORESS || instr->op == OP_VSTORESD || instr->op == OP_VSTORESS_RAW) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_XMM; /* scalar float/double value to store */
                } else if (instr->op == OP_FADD || instr->op == OP_FSUB || instr->op == OP_FMUL || instr->op == OP_FDIV ||
                           instr->op == OP_VADDSS || instr->op == OP_VSUBSS || instr->op == OP_VMULSS || instr->op == OP_VDIVSS ||
                           instr->op == OP_VADDSD || instr->op == OP_VSUBSD || instr->op == OP_VMULSD || instr->op == OP_VDIVSD ||
                           instr->op == OP_VCMPSS || instr->op == OP_VCMPSD) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_XMM;
                } else if (ir_opcode_is_simd(instr->op) || instr->op == OP_V512_CMP_MASK ||
                           instr->op == OP_V128_CMP_MASK || instr->op == OP_V256_CMP_MASK) {
                    /* SIMD instructions consume vector registers for sources */
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_VEC;
                } else if (instr->op == OP_ADD128 || instr->op == OP_SUB128 || instr->op == OP_MUL128 ||
                    instr->op == OP_AND128 || instr->op == OP_OR128 || instr->op == OP_XOR128 ||
                    instr->op == OP_CMP128) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_GPR128;
                } else if (instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
                    instr->op == OP_MUL64 || instr->op == OP_AND64 ||
                    instr->op == OP_OR64 || instr->op == OP_XOR64 ||
                    instr->op == OP_CMP64 ||
                    instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
                    instr->op == OP_UDIV64 || instr->op == OP_UMOD64) {
                    lra->temp_reg_class[instr->temp_src2] = REG_CLASS_GPR64;
                }
            }
        }

        /* DIV/MOD clobbers rax and rdx - extend live ranges of VREG_0 and VREG_2
         * VREG_0 is assigned to rax, VREG_2 to rdx.
         * Extending their live ranges to the DIV instruction reserves
         * these registers for the DIV and prevents other temps from using them.
         * Also mark rax and rdx as clobbered so the register allocator knows
         * not to assign other temps to these registers during DIV. */
        if (instr->op == OP_DIV || instr->op == OP_MOD || instr->op == OP_MUL128) {
            /* Extend rax (VREG_0) live range to DIV instruction */
            live_range_add_use(lra, i, VREG_0, false);
            /* Extend rdx (VREG_2) live range to DIV instruction */
            live_range_add_use(lra, i, VREG_2, false);
            /* Mark rax and rdx as clobbered at instruction i */
            live_range_mark_clobber(lra, i, 0);  /* rax clobbered */
            live_range_mark_clobber(lra, i, 2);  /* rdx clobbered */
        }

        if (instr->op == OP_ATOMIC_CMPXCHG || instr->op == OP_ATOMIC_CMPXCHG_BOOL) {
            uint32_t exp_t = (uint32_t)instr->imm64;
            if (exp_t != TEMP_NONE) {
                live_range_add_use(lra, i, (int)exp_t, false);
            }
            live_range_add_use(lra, i, VREG_0, false);
            live_range_mark_clobber(lra, i, 0);
            if (instr->op == OP_ATOMIC_CMPXCHG && instr->imm == 16) {
                live_range_add_use(lra, i, VREG_1, false);
                live_range_add_use(lra, i, VREG_2, false);
                live_range_add_use(lra, i, VREG_3, false);
                live_range_mark_clobber(lra, i, 1);
                live_range_mark_clobber(lra, i, 2);
                live_range_mark_clobber(lra, i, 3);
            }
        }

        if (instr->op == OP_V128_SELECT) {
            uint32_t mask_t = (uint32_t)instr->imm64;
            if (mask_t != TEMP_NONE) {
                live_range_add_use(lra, i, (int)mask_t, false);
                if (zc_temp_is_user(mask_t) && (size_t)mask_t < lra->temp_capacity) {
                    lra->temp_reg_class[mask_t] = REG_CLASS_VEC;
                }
            }
        }
    }
}

/* Get register name for a register index and class */
static const char *live_range_get_reg_name(RegClass reg_class, int reg_index) __attribute__((unused));
static const char *live_range_get_reg_name(RegClass reg_class, int reg_index) {
    static const char *gpr_names[] = {"rax", "rcx", "rdx", "rbx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
    static const char *xmm_names[] = {"xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"};

    if (reg_class == REG_CLASS_GPR && reg_index >= 0 && reg_index < 14) {
        return gpr_names[reg_index];
    } else if (reg_class == REG_CLASS_XMM && reg_index >= 0 && reg_index < 8) {
        return xmm_names[reg_index];
    }
    return "spilled";
}

#endif /* ZERO_CC_PARSER_LIVE_RANGE_H */


