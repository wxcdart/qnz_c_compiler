/* PASS: mem2reg (with mem2reg_join)   FILE: src/zero_cc/opt/opt_mem2reg.c
 * Promotes scalar stack slots to temps: (1) loop-carried slots (one load and
 * one store in the loop, an init store in the preheader) become register
 * copies, and (2) a straight-line walk forwards slot stores to later loads.
 * Runs at -O1; opt_pass_mem2reg then calls opt_promote_mem2reg_join.
 * REQUIRES:   static negative 8-byte-aligned frame offsets (slots 1..255);
 *             for the loop case, no other load or store of the slot between
 *             init and loop exit and no other store anywhere.
 * PRESERVES:  rewrites in place: stores become OP_MOV_REG, forwarded loads
 *             become OP_MOV_REG, a dead loop load becomes OP_NOP. No
 *             instruction is removed; the pass driver bumps cfg_version.
 * REFUSES:    functions with setjmp or a capture mirror; slots whose address
 *             is taken (LEA); after a VLA allocation all slots are dynamic.
 *             The forwarding walk drops every mapping at a jump-targeted
 *             label, a call, asm, return, jump, atomic, push/pop, LEA or any
 *             store that may alias a slot.
 * ASSUMES:    a slot not address-taken can only be changed by direct slot
 *             stores in this function.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff.
 */
#include "zero_cc/opt/opt_mem2reg.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/types/symbols.h"

/**
 * Local Memory-to-Register Promotion Pass (Safe Version)
 *
 * Exploits the SSA-like nature of ZeroCC temps with safety checks:
 * - Only promotes local scalar variables with STATIC stack offsets (not VLA)
 * - Tracks VLA via OP_VLA_ALLOC (all slots become dynamic after VLA)
 *
 * This enables mem2reg to work safely alongside VLA while still
 * providing optimization benefits for regular local variables.
 *
 * Algorithm:
 * 1. Track stack slot -> temp mappings for local variables
 * 2. Mark all slots as "dynamic" when OP_VLA_ALLOC is seen (conservative)
 * 3. Only promote if slot is valid and not dynamic
 * 4. Invalidate on function calls or control flow
 */

/**
 * Maximum stack slots to track (typical function has < 64 locals)
 */
#define MAX_STACK_SLOTS 256

/**
 * Mem2Reg state
 */
typedef struct {
    int slot_to_temp[MAX_STACK_SLOTS];    /* stack offset -> temp holding value */
    bool slot_valid[MAX_STACK_SLOTS];     /* is mapping valid (not invalidated) */
    /* Sparse mirror of slot_valid: the packed list of slots currently
     * valid, so invalidation scans walk live slots (typically <<256)
     * instead of the full MAX_STACK_SLOTS array (Sprint 179: on a
     * 1.2M-instruction TU like sqlite3.c the dense per-instruction scans
     * were ~300M wasted slot checks). Invariant: slot_valid[s] == true
     * iff s appears in valid_slots[0..valid_count). */
    int valid_slots[MAX_STACK_SLOTS];
    int valid_count;
    bool has_vla;                         /* has VLA been seen? */
    bool invalidation_pending;            /* need to invalidate all mappings */
    size_t instruction_count;             /* total instructions for bounds */
} Mem2RegState;

/* Invariant-preserving slot-list helpers (see Mem2RegState above). */
static void m2r_invalidate_all(Mem2RegState *st) {
    for (int i = 0; i < st->valid_count; i++)
        st->slot_valid[st->valid_slots[i]] = false;
    st->valid_count = 0;
}

/* Clear one specific slot's validity and remove it from the list. */
static void m2r_invalidate_slot(Mem2RegState *st, int s) {
    if (!st->slot_valid[s]) return;
    st->slot_valid[s] = false;
    for (int i = 0; i < st->valid_count; i++) {
        if (st->valid_slots[i] == s) {
            st->valid_slots[i] = st->valid_slots[--st->valid_count];
            break;
        }
    }
}

/* Track slot s as holding temp (appending to the list only on transition). */
static void m2r_track_slot(Mem2RegState *st, int s, int temp) {
    if (!st->slot_valid[s]) {
        st->slot_valid[s] = true;
        st->valid_slots[st->valid_count++] = s;
    }
    st->slot_to_temp[s] = temp;
}

/* Invalidate every slot currently holding temp t (t is being redefined). */
static void m2r_invalidate_temp(Mem2RegState *st, int t) {
    for (int i = 0; i < st->valid_count; ) {
        int s = st->valid_slots[i];
        if (st->slot_valid[s] && st->slot_to_temp[s] == t) {
            st->slot_valid[s] = false;
            st->valid_slots[i] = st->valid_slots[--st->valid_count];
            continue;  /* re-examine the swapped-in occupant */
        }
        i++;
    }
}

/**
 * Get stack slot index from frame offset
 * Frame offsets are typically negative multiples of 8
 */
static int slot_from_offset(int offset) {
    /* Stack offsets are negative multiples of 8 */
    if (offset >= 0 || (offset % 8) != 0) return -1;
    return (-offset) / 8;
}

/**
 * Check if instruction invalidates all slot mappings
 * Function calls, control flow, and block boundaries clobber / reset local slot tracking.
 */
static int instr_invalidates_slots(Instr *instr, const bool *label_targeted, int max_label) {
    /* Block boundaries: a pure fallthrough label (no jumps target it)
     * continues straight-line execution without invalidating slots. */
    if (instr->op == OP_LABEL) {
        if (label_targeted && (int)instr->label_idx <= max_label && !label_targeted[instr->label_idx]) {
            return 0;
        }
        return 1;
    }

    /* Address taken of a stack slot (via LEA) means it can be modified through pointer */
    if (instr->op == OP_LEA) return 1;

    /* Conditional branches (OP_JE, OP_JNE, OP_JL, OP_JLE, OP_JG, OP_JCOND):
     * The fallthrough path continues straight-line execution without touching memory.
     * The branch target block will be invalidated when its OP_LABEL is encountered. */
    /* Any store that can alias a tracked slot must invalidate all
     * mappings: the full MEM_WRITE composite (BASIC + the x87 80-bit ops +
     * the VL mask stores + the scatter/strided/SVE/RVV extended stores)
     * plus OP_STORE64 (store through a pointer). OP_MOV_MEM is deliberately
     * absent: it is the per-slot tracked store handled in the main loop. */
    return ir_op_has_flags(instr->op,
        IR_OPF_RET | IR_OPF_EPILOGUE | IR_OPF_CALL | IR_OPF_ASM |
        IR_OPF_JMP | IR_OPF_MEM_WRITE | IR_OPF_STORE64 | IR_OPF_ATOMIC |
        IR_OPF_PUSH_POP) ? 1 : 0;
}

/**
 * Check if instruction is a store to a stack slot
 */
static int instr_is_stack_store(Instr *instr) {
    return (instr->op == OP_MOV_MEM);
}

/**
 * Check if instruction is a load from a stack slot
 */
static int instr_is_stack_load(Instr *instr) {
    return (instr->op == OP_MOV && instr->temp_src1== TEMP_NONE);
}

/**
 * Get frame offset from instruction (imm64 holds the full-width value;
 * .imm is int16_t and truncates offsets beyond 32767 in large frames)
 */
static int get_frame_offset(Instr *instr) {
    return (int)instr->imm64;
}

/**
 * Promote loop-carried variables (induction variables and accumulators)
 * across loop boundaries directly into virtual registers.
 *
 * A slot s is eligible for a loop L = [hdr, back] when ALL of the hold:
 *  - the loop is safe (no calls, VLA, or indirect/atomic stores),
 *  - s has exactly one stack load and one stack store inside L,
 *  - there is a store to s in the straight-line preheader (the init),
 *  - no OTHER stack load of s exists between the init and the loop exit,
 *  - no OTHER stack store to s exists anywhere else in the function.
 *
 * The last two conditions guarantee that after the rewrite (init store and
 * in-loop store become register copies, in-loop load becomes a NOP) every
 * remaining load of s is a post-loop load, and that the register copy
 * mirrors the slot on every path from the init onward.  All post-loop
 * loads are then rewritten to read the register.  Without these checks a
 * post-loop load beyond the first label after the exit would keep reading
 * the now-dead stack slot (stale value) - the Sprint 35 Phase 0 regression
 * in test/jit/break_continue.c.
 */
static void opt_promote_loop_carried(ZeroCCCompiler *c) {
    size_t count = ir_get_count(c);
    if (count == 0) return;

    /* 1. Track address-taken slots anywhere in the function, and the
     * highest slot with any stack load/store traffic (Sprint 36: bounds
     * the per-loop candidate scan; slots beyond it are never candidates). */
    bool slot_addr_taken[MAX_STACK_SLOTS];
    int max_slot_used = -1;
    memset(slot_addr_taken, 0, sizeof(slot_addr_taken));
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_LEA) {
            int slot = slot_from_offset(get_frame_offset(ins));
            if (slot >= 0 && slot < MAX_STACK_SLOTS) slot_addr_taken[slot] = true;
        }
        if (instr_is_stack_load(ins) || instr_is_stack_store(ins)) {
            int slot = slot_from_offset(get_frame_offset(ins));
            if (slot >= 0 && slot < MAX_STACK_SLOTS && slot > max_slot_used)
                max_slot_used = slot;
        }
    }
    if (max_slot_used < 0) return;  /* no stack traffic at all */

    /* 2. Detect natural loops via the CFG layer (Sprint 35 Phase 3).
     * As before, only UNCONDITIONAL (OP_JMP) backedges qualify: the
     * promotion rewrites the in-loop load/store pair, and a conditional
     * backedge (tail-tested loop) would let the exit path skip the store
     * while the load was NOP'd.  Entry-cleanness (no jump from outside
     * may target a label inside the loop) and the first-exit position
     * are derived from the CFG's pred/succ edges instead of a full
     * instruction pre-scan. */
    if (!c || !cfg_build(c)) return;
    ZeroCCCFG *cfg = &c->cfg_cache;

    for (int l = 0; l < cfg->loop_count; l++) {
        int h = cfg->loops[l].header;
        int u = cfg->loops[l].backedge_from;
        size_t hdr_idx = cfg->blocks[h].start;
        size_t back_idx = cfg->blocks[u].end - 1;

        Instr *be = ir_get(c, back_idx);
        if (!be || be->op != OP_JMP) continue;  /* unconditional backedge only */

        /* Verify loop safety: no calls, no VLA, no indirect stores */
        bool safe_loop = true;
        for (size_t k = hdr_idx; k <= back_idx; k++) {
            Instr *loop_ins = ir_get(c, k);
            if (!loop_ins) continue;
            if (loop_ins->op == OP_CALL || loop_ins->op == OP_CALL_INDIRECT ||
                loop_ins->op == OP_SYSCALL || loop_ins->op == OP_CLONE ||
                loop_ins->op == OP_VLA_ALLOC || loop_ins->op == OP_STORE_BYTE ||
                loop_ins->op == OP_STORE_16 ||
                loop_ins->op == OP_STORE_32 ||
                loop_ins->op == OP_STORE_64 ||
                loop_ins->op == OP_FSTORE ||
                loop_ins->op == OP_VSTORE || loop_ins->op == OP_VSTORESS ||
                loop_ins->op == OP_VSTORESD || loop_ins->op == OP_ATOMIC_XADD ||
                loop_ins->op == OP_ATOMIC_OR || loop_ins->op == OP_ATOMIC_AND ||
                loop_ins->op == OP_ATOMIC_XOR ||
                loop_ins->op == OP_ATOMIC_CMPXCHG ||
                loop_ins->op == OP_ATOMIC_CMPXCHG_BOOL ||
                loop_ins->op == OP_ATOMIC_XCHG ||
                loop_ins->op == OP_JMP_INDIRECT) {
                safe_loop = false;
                break;
            }
        }
        if (!safe_loop) continue;

        /* Entry cleanness via CFG predecessors: an explicit jump edge
         * (non-adjacent target, or an unconditional JMP to the next
         * block) from a block OUTSIDE [h..u] into any block of the loop
         * range would skip the preheader init, leaving the promoted
         * head_temp uninitialised on that path (well-defined C, e.g.
         * `x=10; ... goto h;`).  Disqualify the whole loop.  Fall-through
         * edges from the preheader are not jumps: allowed. */
        bool loop_entry_clean = true;
        for (int b = h; b <= u && loop_entry_clean; b++) {
            for (int p = 0; p < cfg->blocks[b].pred_count; p++) {
                int P = cfg->blocks[b].preds[p];
                if (P >= h && P <= u) continue;  /* internal edge */
                bool jump_edge = (P + 1 != b);
                if (!jump_edge) {
                    Instr *pt = ir_get(c, cfg->blocks[P].end - 1);
                    jump_edge = (pt && pt->op == OP_JMP);
                }
                if (jump_edge) {
                    loop_entry_clean = false;
                    break;
                }
            }
        }
        if (!loop_entry_clean) continue;

        /* Find the earliest exit target: any CFG successor of a loop block
         * whose start lies after the backedge (loop exits may be
         * conditional (loop condition) or unconditional (break)). */
        int first_exit = -1;
        for (int b = h; b <= u; b++) {
            for (int s = 0; s < cfg->blocks[b].succ_count; s++) {
                int S = cfg->blocks[b].succ[s];
                int tp = (int)cfg->blocks[S].start;
                if (tp > (int)back_idx && (first_exit < 0 || tp < first_exit)) {
                    first_exit = tp;
                }
            }
        }


        /* 4. Find candidate slots for loop promotion.
         * Sprint 36: ONE scan of the function accumulates per-slot stats
         * for ALL slots (the pre-Sprint-36 code rescanned the whole
         * function once per slot: O(loops x MAX_STACK_SLOTS x |IR|),
         * ~85% of total optimizer time on large functions). Only slots
         * that pass the candidate check get the follow-up scans. */
        int16_t st_loop_loads[MAX_STACK_SLOTS], st_loop_stores[MAX_STACK_SLOTS];
        int16_t st_other_stores[MAX_STACK_SLOTS], st_bad_loads[MAX_STACK_SLOTS];
        int st_load_idx[MAX_STACK_SLOTS], st_store_idx[MAX_STACK_SLOTS];
        memset(st_loop_loads, 0, sizeof(st_loop_loads));
        memset(st_loop_stores, 0, sizeof(st_loop_stores));
        memset(st_other_stores, 0, sizeof(st_other_stores));
        memset(st_bad_loads, 0, sizeof(st_bad_loads));
        for (int s = 0; s < MAX_STACK_SLOTS; s++) { st_load_idx[s] = -1; st_store_idx[s] = -1; }

        for (size_t k = 0; k < count; k++) {
            Instr *f_ins = ir_get(c, k);
            if (!f_ins) continue;
            bool is_load = instr_is_stack_load(f_ins);
            bool is_store = !is_load && instr_is_stack_store(f_ins);
            if (!is_load && !is_store) continue;
            int sl = slot_from_offset(get_frame_offset(f_ins));
            if (sl < 0 || sl > max_slot_used) continue;
            bool in_loop = (k >= (size_t)hdr_idx && k <= back_idx);
            if (is_load) {
                if (in_loop) {
                    st_loop_loads[sl]++;
                    if (st_load_idx[sl] < 0) st_load_idx[sl] = (int)k;
                } else if (first_exit >= 0 && (int)k > first_exit) {
                    /* post-loop load - will be forwarded */
                } else {
                    st_bad_loads[sl]++;  /* load before the loop or in a dead zone */
                }
            } else {
                if (in_loop) {
                    st_loop_stores[sl]++;
                    st_store_idx[sl] = (int)k;
                } else {
                    st_other_stores[sl]++;  /* may be the preheader init; checked below */
                }
            }
        }

        for (int s = 0; s <= max_slot_used; s++) {
            if (slot_addr_taken[s]) continue;

            int loop_loads = st_loop_loads[s];
            int loop_stores = st_loop_stores[s];
            int load_idx = st_load_idx[s];
            int store_idx = st_store_idx[s];
            int other_stores = st_other_stores[s];
            int bad_loads = st_bad_loads[s];

            /* Candidate: exactly 1 load and 1 store in loop, no other loads
             * before the exit, no stores outside the loop except the init. */
            if (loop_loads != 1 || loop_stores != 1 || bad_loads > 0 ||
                other_stores != 1) continue;
            if (load_idx < 0 || store_idx < 0) continue;

            Instr *load_ins = ir_get(c, load_idx);
            Instr *store_ins = ir_get(c, store_idx);
            if (!load_ins || !store_ins) continue;

            int head_temp = load_ins->temp_dest;
            int update_temp = store_ins->temp_src1;
            if (!zc_temp_is_user((uint32_t)head_temp) || !zc_temp_is_user((uint32_t)update_temp)) continue;

            /* Find the initialization store: the single out-of-loop store
             * found above.  It must lie before the loop header (a store to
             * the slot after the loop would leave head_temp uninitialised). */
            int init_store_idx = -1;
            for (int k = 0; k < (int)count; k++) {
                if (k >= (int)hdr_idx && (size_t)k <= back_idx) continue;
                Instr *pre_ins = ir_get(c, k);
                if (pre_ins && instr_is_stack_store(pre_ins) &&
                    slot_from_offset(get_frame_offset(pre_ins)) == s) {
                    init_store_idx = k;
                    break;
                }
            }
            if (init_store_idx < 0 || init_store_idx >= (int)hdr_idx) continue;
            if (first_exit < 0) continue; /* no reachable exit: nothing to forward */

            Instr *init_ins = ir_get(c, init_store_idx);
            int init_temp = init_ins->temp_src1;
            if (!zc_temp_is_user((uint32_t)init_temp)) continue;

            /* Verify that no other instruction defines head_temp, and that the
             * loop [hdr_idx..back_idx] is not nested inside an outer loop (for
             * an inner loop, promoting the slot into a register without
             * writing it back to the stack slot at first_exit leaves the slot
             * stale if the outer loop or a sibling loop reads it; and any
             * post-loop load inside the outer loop cannot be safely forwarded
             * across outer iterations). */
            bool head_temp_conflict = false;
            for (int l2 = 0; l2 < cfg->loop_count; l2++) {
                if (l2 == l) continue;
                size_t h2 = cfg->blocks[cfg->loops[l2].header].start;
                size_t u2 = cfg->blocks[cfg->loops[l2].backedge_from].end - 1;
                if (h2 <= hdr_idx && u2 >= back_idx && (h2 < hdr_idx || u2 > back_idx)) {
                    head_temp_conflict = true;
                    break;
                }
            }
            for (int k = init_store_idx + 1; k < (int)count && !head_temp_conflict; k++) {
                if (k == load_idx || k == store_idx) continue;
                Instr *chk = ir_get(c, k);
                if (chk && chk->temp_dest == (uint32_t)head_temp) {
                    head_temp_conflict = true;
                    break;
                }
            }
            if (head_temp_conflict) continue;

            /* Snapshot-use check: pre-promotion, head_temp is the immutable
             * value loaded from the slot at load_idx (V_{k-1} in iteration
             * k) - every use reads that snapshot, even uses textually after
             * the in-loop store (the store writes the slot, not the temp).
             * The promotion turns head_temp into the LIVE variable register
             * (the store becomes `MOV_REG head_temp, update_temp`), so a use
             * after store_idx in the same iteration would read V_k instead
             * of V_{k-1}, and a post-loop use would read V_n instead of the
             * final snapshot V_{n-1}.  C `*u1++` lowers exactly this way:
             * the dereference's ADDRESS operand is the snapshot temp, used
             * after the `u1 = u1+1` store (c-torture execute/builtins/
             * strncmp.c: `c1 = *u1++, c2 = *u2++` read the second character
             * at -O1).  Uses between load_idx and store_idx (and the store's
             * own update_temp src) still see V_{k-1}: safe. */
            bool head_temp_use_conflict = false;
            for (size_t k = (size_t)hdr_idx;
                 k <= (size_t)back_idx && !head_temp_use_conflict; k++) {
                if (k == (size_t)load_idx || k == (size_t)store_idx) continue;
                Instr *chk = ir_get(c, k);
                if (!chk) continue;
                if (chk->temp_src1 != (uint32_t)head_temp && chk->temp_src2 != (uint32_t)head_temp)
                    continue;
                if (k < (size_t)load_idx || k > (size_t)store_idx)
                    head_temp_use_conflict = true;
            }
            for (size_t k = (size_t)back_idx + 1;
                 k < count && !head_temp_use_conflict; k++) {
                Instr *chk = ir_get(c, k);
                if (!chk) continue;
                if (chk->temp_src1 == (uint32_t)head_temp || chk->temp_src2 == (uint32_t)head_temp)
                    head_temp_use_conflict = true;
            }
            if (head_temp_use_conflict) continue;

            /* Transformation:
             * 1. Change preheader store: init_temp -> head_temp
             * 2. Remove loop load: load_ins becomes OP_NOP
             * 3. Change loop store: store_ins becomes OP_MOV_REG head_temp, update_temp
             * 4. Forward post-loop loads of the slot to head_temp. */
            init_ins->op = OP_MOV_REG;
            init_ins->temp_dest = head_temp;
            init_ins->temp_src1 = init_temp;
            init_ins->temp_src2 = TEMP_NONE;
            init_ins->imm = 0;
            init_ins->imm64 = 0;

            load_ins->op = OP_NOP;
            load_ins->temp_dest = TEMP_NONE;
            load_ins->temp_src1 = TEMP_NONE;
            load_ins->temp_src2 = TEMP_NONE;

            store_ins->op = OP_MOV_REG;
            store_ins->temp_dest = head_temp;
            store_ins->temp_src1 = update_temp;
            store_ins->temp_src2 = TEMP_NONE;
            store_ins->imm = 0;
            store_ins->imm64 = 0;

            for (size_t p = first_exit; p < count; p++) {
                Instr *post_ins = ir_get(c, p);
                if (!post_ins) continue;
                if (post_ins->op == OP_RET || post_ins->op == OP_EPILOGUE) break;
                if (instr_is_stack_store(post_ins) &&
                    slot_from_offset(get_frame_offset(post_ins)) == s) {
                    break; /* slot re-synced: later loads must read memory */
                }
                if (instr_is_stack_load(post_ins)) {
                    if (slot_from_offset(get_frame_offset(post_ins)) == s) {
                        post_ins->op = OP_MOV_REG;
                        post_ins->temp_src1 = head_temp;
                        post_ins->temp_src2 = TEMP_NONE;
                        post_ins->imm = 0;
                        post_ins->imm64 = 0;
                    }
                }
            }
        }
    }

}

/**
 * Local Memory-to-Register Promotion pass (safe version)
 *
 * This pass exploits the SSA-like property that expression temps are
 * immutable. When we see a store followed by a load from the same
 * stack location, we can forward the temp directly.
 *
 * SAFETY CHECKS:
 * - Skip all slots if VLA has been seen (conservative)
 * - Only promote simple scalar variables
 */
void opt_promote_mem2reg(ZeroCCCompiler *c) {
    /* setjmp/longjmp functions must keep their automatics in stack slots:
     * OP_LONGJMP restores SP/FP and the automatics must be intact for the
     * second return from OP_SETJMP. mem2reg would promote them to registers,
     * breaking the longjmp resume. Skip the whole pass for such functions.
     * Phase 3a: nested functions with by-reference captures are the same
     * story - the capture mirror locals are read/written by explicit
     * slot-addressed mirror-in/out IR, so they (and, conservatively, all
     * automatics) must stay in stack slots. */
    if (c->lowering.has_setjmp || c->lowering.has_capture_mirror) return;

    /* First promote loop-carried variables across loop boundaries */
    opt_promote_loop_carried(c);

    Mem2RegState state;
    memset(&state, 0, sizeof(state));

    state.instruction_count = ir_get_count(c);
    state.has_vla = false;  /* No VLA yet */

    /* Initialize slot tracking */
    for (int i = 0; i < MAX_STACK_SLOTS; i++) {
        state.slot_to_temp[i] = (int)TEMP_NONE;
        state.slot_valid[i] = false;
    }

    size_t count = ir_get_count(c);

    /* Pre-pass: scan for max label index and record all jump targets */
    int max_label = -1;
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_LABEL && (int)ins->label_idx > max_label) {
            max_label = (int)ins->label_idx;
        }
    }

    bool *label_targeted = NULL;
    if (max_label >= 0) {
        label_targeted = (bool *)calloc(max_label + 1, sizeof(bool));
        if (label_targeted) {
            bool has_indirect = false;
            for (size_t i = 0; i < count; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins) continue;
                if (ins->op == OP_JMP_INDIRECT) {
                    has_indirect = true;
                }
                if (ins->op == OP_JMP || ins->op == OP_JE || ins->op == OP_JNE ||
                    ins->op == OP_JL || ins->op == OP_JLE || ins->op == OP_JG ||
                    ins->op == OP_JCOND || ins->op == OP_JMP_LABEL ||
                    ins->op == OP_LEA_LABEL) {
                    if ((int)ins->label_idx <= max_label) {
                        label_targeted[ins->label_idx] = true;
                    }
                }
            }
            if (has_indirect) {
                for (int l = 0; l <= max_label; l++) {
                    label_targeted[l] = true;
                }
            }
        }
    }

    for (size_t i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        /* Check for VLA allocation - disable all promotion after this */
        if (instr->op == OP_VLA_ALLOC) {
            state.has_vla = true;
            m2r_invalidate_all(&state);
            continue;
        }

        /* Skip if VLA has been seen - all slots are potentially dynamic */
        if (state.has_vla) {
            continue;
        }

        /* Check for invalidation points (control flow, calls, stores through pointers, etc.) */
        if (instr_invalidates_slots(instr, label_targeted, max_label)) {
            m2r_invalidate_all(&state);
            continue;
        }

        /* Invalidate any slot holding a temp that is redefined as a destination */
        if (instr->temp_dest != TEMP_NONE) {
            m2r_invalidate_temp(&state, (int)instr->temp_dest);
        }

        /* Handle stack stores: OP_MOV_MEM [fp+offset], reg */
        if (instr_is_stack_store(instr)) {
            int offset = get_frame_offset(instr);
            int slot = slot_from_offset(offset);

            if (slot >= 0 && slot < MAX_STACK_SLOTS) {
                if (zc_temp_is_user(instr->temp_src1)) {
                    /* Track that this slot now holds the virtual source temp */
                    m2r_track_slot(&state, slot, (int)instr->temp_src1);
                } else {
                    m2r_invalidate_slot(&state, slot);
                }
            } else if (offset < 0) {
                /* Non-8-byte store to stack (e.g. struct member at unaligned offset):
                 * Invalidate any overlapping 8-byte slots so stale 64-bit values aren't forwarded! */
                int s1 = (-offset) / 8;
                int s2 = (-offset + 7) / 8;
                if (s1 >= 0 && s1 < MAX_STACK_SLOTS) m2r_invalidate_slot(&state, s1);
                if (s2 >= 0 && s2 < MAX_STACK_SLOTS) m2r_invalidate_slot(&state, s2);
            }
        }

        /* Handle stack loads: OP_LOAD reg, [fp+offset] */
        else if (instr_is_stack_load(instr)) {
            int offset = get_frame_offset(instr);
            int slot = slot_from_offset(offset);

            if (slot >= 0 && slot < MAX_STACK_SLOTS) {
                if (state.slot_valid[slot]) {
                    int known_temp = state.slot_to_temp[slot];
                    /* Check if the known temp is still valid (not overwritten) */
                    if ((uint32_t)known_temp != TEMP_NONE) {
                        /* Replace load with MOV from known temp */
                        instr->op = OP_MOV_REG;
                        instr->temp_src1 = known_temp;
                        instr->temp_src2= TEMP_NONE;
                        instr->imm = 0;
                        instr->imm64 = 0;
                        instr->label_idx = 0;
                        instr->cond = 0;
                        instr->flags_out = 0xFF;
                        instr->flags_in = 0xFF;
                    }
                } else if (zc_temp_is_user(instr->temp_dest)) {
                    /* Slot wasn't tracked, but this load puts its value into temp_dest.
                     * Any subsequent load from this slot can reuse temp_dest! */
                    m2r_track_slot(&state, slot, (int)instr->temp_dest);
                }
            }
        }
    }

    if (label_targeted) free(label_targeted);
}
