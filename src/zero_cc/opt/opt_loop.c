/* PASS: licm, strength_reduction, branch_simplify   FILE: src/zero_cc/opt/opt_loop.c
 * Loop analysis state plus four entry points.
 *   licm (-O2): hoists loop-invariant instructions to the preheader by
 *     rebuilding the IR in a new arena, then runs opt_licm_store_hoist
 *     (invariant stores kept in a register, committed in loop exits).
 *   strength_reduction (-O3): opt_strength_reduction here is a placeholder
 *     that changes nothing; the real work is opt_ivsr (opt_ivsr.c).
 *   branch_simplify (-O3): marks a jump to the label that immediately follows
 *     it as OP_DEAD (skipping dead entries); does not compact.
 *   loop_analysis: placeholder, empty.
 * REQUIRES:   loop detection (detect_loops over the cached CFG); for store
 *             hoisting cfg_build() succeeds and at most 16 candidates.
 * PRESERVES:  licm rebuild bumps c->ir.cfg_version. Instructions with side
 *             effects (calls, stores, jumps, labels, asm, traps, prologue and
 *             epilogue ops, physical-register dests) are never moved.
 * REFUSES:    functions with setjmp (licm, store hoist); any loop that has a
 *             call, indirect call, syscall, clone or inline asm (hoisting
 *             would stretch live ranges across calls and asm may touch any
 *             memory); store hoisting also refuses loops with RET, EPILOGUE,
 *             SETJMP or LONGJMP, loops shorter than 4 instructions, and any
 *             loop where another in-loop memory access may alias the stored
 *             object (direct slot load/store, another pointer, global, array
 *             element, struct field, narrower width) without a pointer-origin
 *             disjointness proof (Sprint 1408,
 *             test/jit/alias_local_store_hoist_test.c).
 * ASSUMES:    invariants are computed to a fixpoint capped at 10 iterations.
 *             Address materialization (MOV_GLOBAL/LEA_RIP/LEA, Sprint 1399)
 *             hoists under a fresh renamed dest: lowering reuses scratch
 *             temps for global addresses, so the original dest is usually
 *             defined before and used outside the loop, which the plain
 *             hoist guard (Sprint 563) rightly refuses. Renaming rewrites
 *             only in-body uses after the definition; any use after the
 *             loop, before the definition in the body, or in the loop span
 *             but outside the body refuses the hoist.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff.
 */
#include "zero_cc/opt/opt_loop.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emitter.h"

/**
 * Loop analysis and optimization implementation
 */

#define MAX_LOOPS 256
#define MAX_LOOP_BODY 1024

/**
 * Initialize loop analysis state
 */
void loop_analysis_init(LoopAnalysisState *state) {
    state->loops = malloc(sizeof(LoopInfo) * MAX_LOOPS);
    state->loop_count = 0;
    state->capacity = MAX_LOOPS;
    state->dominators = NULL;
    state->post_dominators = NULL;
    state->ir_count = 0;

    for (int i = 0; i < MAX_LOOPS; i++) {
        state->loops[i].body_indices = NULL;
        state->loops[i].is_invariant = NULL;
        state->loops[i].body_count = 0;
        state->loops[i].capacity = 0;
    }
}

/**
 * Free loop analysis resources
 */
void loop_analysis_free(LoopAnalysisState *state) {
    /* Per-loop work tables (detect_loops): indexed by instruction/byte,
     * grown per loop - released here, not by the caller. */
    for (int i = 0; i < state->loop_count; i++) {
        free(state->loops[i].body_indices);
        free(state->loops[i].is_invariant);
        state->loops[i].body_indices = NULL;
        state->loops[i].is_invariant = NULL;
    }
    free(state->loops);
    /* dominators / post_dominators are NON-OWNING views into the cached
     * CFG (Sprint 149) - released with the CFG cache, not here. */
    state->loops = NULL;
    state->dominators = NULL;
    state->post_dominators = NULL;
    state->loop_count = 0;
}

/**
 * Fill the dominator scaffolding (Sprint 149): non-owning views into the
 * cached CFG's idom / post-idom arrays.  Cheap once computed (cached on
 * the snapshot); called from detect_loops so LICM's state carries the
 * data for the loop-unroll and dominance-based LICM work that follows.
 */
bool loop_analyze(ZeroCCCompiler *c, LoopAnalysisState *state) {
    if (!c || !state) return false;
    const int *idom = cfg_idom(c);
    const int *pidom = cfg_post_idom(c);
    if (!idom || !pidom) return false;
    state->dominators = (int *)idom;
    state->post_dominators = (int *)pidom;
    return true;
}

static void detect_loops(ZeroCCCompiler *c, LoopAnalysisState *state);

/**
 * Public loop detection (Sprint 150): the same CFG back-edge natural-loop
 * model LICM uses, exposed so other loop passes (loop unrolling) share it
 * instead of re-scanning.
 */
void loop_detect(ZeroCCCompiler *c, LoopAnalysisState *state) {
    detect_loops(c, state);
}

/**
 * Loop detection via the CFG layer (Sprint 35 Phase 3).
 * Each CFG back-edge (an edge u->v with blocks[v].start <= blocks[u].start)
 * defines a natural loop: header = blocks[v].start, body = the instruction
 * range [blocks[v].start .. blocks[u].end)  (the back-edge jump is the last
 * instruction of its block, so this is the same set the legacy
 * instruction-index scan [target_idx .. i] produced).
 */
static void detect_loops(ZeroCCCompiler *c, LoopAnalysisState *state) {
    int count = (int)ir_get_count(c);
    state->ir_count = count;
    state->loop_count = 0;

    if (!c || !cfg_build(c)) return;
    ZeroCCCFG *cfg = &c->ir.cfg;

    /* Dominator scaffolding (Sprint 149): best-effort - a dataflow OOM
     * leaves the views NULL without disturbing loop detection. */
    loop_analyze(c, state);

    int nloops = cfg->loop_count;
    if (nloops > MAX_LOOPS) nloops = MAX_LOOPS;

    for (int l = 0; l < nloops; l++) {
        int h = cfg->loops[l].header;
        int u = cfg->loops[l].backedge_from;
        if (h < 0 || h >= cfg->block_count || u < 0 || u >= cfg->block_count) continue;
        bool seen_hdr = false;
        for (int l2 = 0; l2 < l; l2++) {
            if (cfg->loops[l2].header == h) { seen_hdr = true; break; }
        }
        if (seen_hdr) continue;
        for (int l2 = l + 1; l2 < nloops; l2++) {
            if (cfg->loops[l2].header == h &&
                cfg->loops[l2].backedge_from >= 0 &&
                cfg->loops[l2].backedge_from < cfg->block_count &&
                cfg->loops[l2].backedge_from > u) {
                u = cfg->loops[l2].backedge_from;
            }
        }

        /* Verify loop entry cleanness: any predecessor from outside [h..u]
         * into a non-header block strictly inside (h..u], or an explicit jump
         * from outside [h..u] into h that bypasses a straight-line preheader,
         * makes hoisting unsafe (instructions hoisted before h would be
         * bypassed on side-entry paths). */
        bool entry_clean = true;
        bool side = false;
        Instr *hl = ir_get(c, cfg->blocks[h].start);
        int hdr_label = (hl && hl->op == OP_LABEL) ? (int)hl->label_idx : -1;
        for (int b = h; b <= u && entry_clean; b++) {
            for (int p = 0; p < cfg->blocks[b].pred_count; p++) {
                int P = cfg->blocks[b].preds[p];
                if (P >= h && P <= u) continue;
                if (b != h) {
                    entry_clean = false;
                    break;
                }
                /* Header entered from outside. Hoisted code is emitted just
                 * before the header label, so it runs on the straight-line
                 * entry from the block above. A jump to the header from
                 * outside the loop (Sprint 412, c-torture pr30984) skips it:
                 * Sprint 414 keeps the hoist and gives such jumps a
                 * preheader label in front of the hoisted code (side). Any
                 * other kind of outside edge is refused. */
                Instr *pl = ir_get(c, cfg->blocks[P].end - 1);
                if (!pl) { entry_clean = false; break; }
                bool jumps_to_h = hdr_label >= 0 && pl->label_idx == (uint16_t)hdr_label &&
                                  (pl->op == OP_JMP || ir_op_has_flags((Opcode)pl->op, IR_OPF_CBRANCH));
                bool falls_in = P == h - 1 && pl->op != OP_JMP && pl->op != OP_JMP_INDIRECT && pl->op != OP_RET;
                if (!jumps_to_h && !falls_in) { entry_clean = false; break; }
                if (jumps_to_h) side = true;
            }
        }
        if (entry_clean && side) {
            /* Only plain jumps may name the header label. Anything else that
             * carries it (address of label, asm goto, a user label that a
             * static table or nonlocal goto can name) cannot be retargeted. */
            for (int u2 = 0; u2 < c->label_patcher.user_label_count; u2++)
                if (c->label_patcher.user_labels[u2].ir_label == hdr_label) { entry_clean = false; break; }
            for (size_t j = 0; entry_clean && j < (size_t)ir_get_count(c); j++) {
                Instr *x = ir_get(c, j);
                if (!x || x->op == OP_LABEL || x->op == OP_JMP || ir_op_has_flags((Opcode)x->op, IR_OPF_CBRANCH)) continue;
                if (x->op == OP_LEA_LABEL || x->op == OP_ASM_LABEL || x->op == OP_JMP_LABEL) {
                    if ((int)x->label_idx == hdr_label) entry_clean = false;
                }
            }
        }
        if (!entry_clean) continue;

        LoopInfo *loop = &state->loops[state->loop_count];
        loop->side_entry = side;
        loop->header_idx = (int)cfg->blocks[h].start;
        loop->exit_idx = (int)cfg->blocks[u].end - 1;
        loop->preheader_idx = -1;
        loop->body_count = 0;
        /* is_invariant is indexed by INSTRUCTION index (opt_licm does
         * `invariant[idx]`), so it must be sized by the IR size, not by the
         * body length (pre-existing OOB for IRs > MAX_LOOP_BODY
         * instructions, exposed by the large synthetic function in Sprint
         * 35 Phase 4). body_indices is grown as needed. */
        loop->capacity = count + 1;
        loop->body_indices = malloc(sizeof(int) * MAX_LOOP_BODY);
        loop->is_invariant = calloc((size_t)count + 1, sizeof(bool));

        if (loop->body_indices && loop->is_invariant) {
            int body_cap = MAX_LOOP_BODY;
            bool grow_failed = false;
            for (int j = (int)cfg->blocks[h].start; j < (int)cfg->blocks[u].end; j++) {
                if (loop->body_count >= body_cap) {
                    int nc = body_cap * 2;
                    int *nb = (int *)realloc(loop->body_indices, sizeof(int) * (size_t)nc);
                    if (!nb) { grow_failed = true; break; }
                    loop->body_indices = nb;
                    body_cap = nc;
                }
                loop->body_indices[loop->body_count++] = j;
            }
            if (grow_failed) {
                free(loop->body_indices);
                free(loop->is_invariant);
                loop->body_indices = NULL;
                loop->is_invariant = NULL;
                continue;
            }
            state->loop_count++;
        } else {
            free(loop->body_indices);
            free(loop->is_invariant);
            loop->body_indices = NULL;
            loop->is_invariant = NULL;
        }
    }
}

static bool stack_slot_is_invariant_in_loop(ZeroCCCompiler *c, int offset, int *loop_body, int body_count) {
    int ir_count = (int)ir_get_count(c);
    /* If the address of this stack slot is taken anywhere in the function, it can be modified through pointers */
    for (int i = 0; i < ir_count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LEA && (int)ins->imm64 == offset) {
            return false;
        }
    }
    /* Sprint 1400: only a direct store to this offset can modify the
     * slot. An indirect store cannot target it in a defined program:
     * the LEA scan above refused every address-taken slot, so no
     * pointer in the function names this frame slot. (Calls and asm
     * already exclude the whole loop from LICM.) */
    for (int i = 0; i < body_count; i++) {
        Instr *ins = ir_get(c, loop_body[i]);
        if (ins && ins->op == OP_MOV_MEM && (int)ins->imm64 == offset)
            return false;
    }
    return true;
}

/**
 * Check if an instruction is loop-invariant
 * An instruction is invariant if:
 * 1. It is a pure computational operation (or read-only stack load)
 * 2. Every source operand is either defined outside the loop body or marked invariant.
 * 3. Every source operand defined outside the loop body is defined BEFORE the
 *    loop header (hoisting must not create a use-before-def for sources
 *    defined after the backedge, e.g. via gotos into the loop).
 */
/* In-place conversion: dest is also the source (temp_src1 == temp_dest).
 * Rename-hoist must treat it as a use of the old dest, not a redefinition
 * (Sprint 1400: SEXT32 of a hoisted slot load). */
static bool licm_inplace_op(int op) {
    return op == OP_SEXT8 || op == OP_SEXT16 || op == OP_SEXT32 ||
           op == OP_ZEXT8 || op == OP_ZEXT16 || op == OP_ZEXT32 ||
           op == OP_NOT || op == OP_LNOT ||
           op == OP_CVTTSD2SI || op == OP_CVTSI2SD;
}

static bool instr_is_invariant(ZeroCCCompiler *c, Instr *instr, bool *invariant_map, int *loop_body, int body_count, int header_idx) {
    if (!instr) return false;

    /* Only hoist pure, deterministic operations that define a destination temp */
    if (instr->temp_dest== TEMP_NONE) return false;

    switch (instr->op) {
        case OP_MOV_IMM:
        case OP_MOV_REG:
        case OP_ADD_IMM:
        case OP_SUB_IMM:
        case OP_ADD:
        case OP_SUB:
        case OP_MUL:
        case OP_AND:
        case OP_OR:
        case OP_XOR:
        case OP_NOT:
        case OP_LNOT:
        case OP_SHL:
        case OP_SHR:
        case OP_SAR:
        case OP_SEXT8:
        case OP_SEXT16:
        case OP_SEXT32:
        case OP_ZEXT8:
        case OP_ZEXT16:
        case OP_ZEXT32:
        case OP_CVTTSD2SI:
        case OP_CVTSI2SD:
        case OP_MOV_GLOBAL:
        case OP_LEA_RIP:
        case OP_LEA:
            break;
        case OP_MOV:
            /* Stack load: invariant if the stack slot is never modified in the loop and never address-taken,
             * and the destination temp is only defined once in the loop. */
            if (instr->temp_src1 == TEMP_NONE) {
                /* Compile-time bound: the slot check scans the whole
                 * function and body per candidate; huge bodies (scatter
                 * corpus, >2048 instrs) made LICM quadratic. */
                if (body_count > 1024)
                    return false;
                if (!stack_slot_is_invariant_in_loop(c, (int)instr->imm64, loop_body, body_count))
                    return false;
                break;
            }
            return false;
        default:
            return false;
    }

    /* Sprint 1400: invariant stack-slot loads join address
     * materialization as rename-hoist candidates (parameter slots on
     * non-x86 targets reload every iteration otherwise). */
    bool rename_hoist = instr->op == OP_MOV_GLOBAL || instr->op == OP_LEA_RIP ||
                        instr->op == OP_LEA ||
                        (instr->op == OP_MOV && instr->temp_src1 == TEMP_NONE);

    /* The destination temp must not be modified elsewhere in the loop
     * (must have a single definition), unless it rename-hoists: the
     * guard below then refuses in-body uses after a redefinition. */
    int def_dest_count = 0;
    for (int i = 0; i < body_count; i++) {
        Instr *other = ir_get(c, loop_body[i]);
        if (other && other->temp_dest == instr->temp_dest) {
            def_dest_count++;
        }
    }
    if (def_dest_count > 1 && !rename_hoist) return false;

    /* Sprint 1399: address materialization hoists under a renamed fresh
     * dest (see the rename pass in opt_licm), so the Sprint 563 guard
     * below does not apply; instead refuse when a use of the original
     * dest could observe the in-loop definition after renaming: a use
     * after the loop span, a use in the span but outside the body, or
     * an in-body use before the definition (first iteration reads the
     * pre-loop value). Uses before the header keep the original dest. */
    if (rename_hoist) {
        if (c->ir.next_temp_id >= 60000) return false;
        int def_idx = -1;
        for (int i = 0; i < body_count; i++)
            if (ir_get(c, loop_body[i]) == instr) def_idx = loop_body[i];
        if (def_idx < 0) return false;
        /* A self-updating redefinition of the scratch dest in the body
         * (ADD r, r, 16) carries value into the next iteration's uses;
         * renaming the hoisted def would strand that update on the old
         * temp. In-place conversions are exempt: they read the hoisted
         * value and rewrite the old dest each iteration. */
        for (int i = 0; i < body_count; i++) {
            Instr *x = ir_get(c, loop_body[i]);
            if (!x || x == instr || x->temp_dest != instr->temp_dest)
                continue;
            if ((x->temp_src1 == instr->temp_dest ||
                 x->temp_src2 == instr->temp_dest) &&
                !(licm_inplace_op(x->op) && x->temp_src1 == x->temp_dest))
                return false;
        }
        int body_hi = body_count ? loop_body[body_count - 1] : header_idx;
        int fc = (int)ir_get_count(c);
        /* A use after the loop is safe only when a redefinition of the
         * dest in the same straight-line segment dominates it (labels
         * and branches reset the segment). */
        bool redefined = false;
        for (int i = body_hi + 1; i < fc; i++) {
            Instr *x = ir_get(c, i);
            if (!x || x->op == OP_NOP || x->op == OP_DEAD) continue;
            if (x->op == OP_LABEL || x->op == OP_JMP ||
                ir_op_has_flags((Opcode)x->op, IR_OPF_CBRANCH | IR_OPF_CALL))
                redefined = false;
            if ((x->temp_src1 == instr->temp_dest ||
                 x->temp_src2 == instr->temp_dest ||
                 (licm_inplace_op(x->op) && x->temp_src1 == x->temp_dest &&
                  x->temp_dest == instr->temp_dest)) && !redefined)
                return false;
            if (x->temp_dest == instr->temp_dest) redefined = true;
        }
        for (int i = 0; i < fc; i++) {
            Instr *x = ir_get(c, i);
            if (!x || x->op == OP_NOP || x->op == OP_DEAD) continue;
            if (x->temp_src1 != instr->temp_dest &&
                x->temp_src2 != instr->temp_dest &&
                !(licm_inplace_op(x->op) && x->temp_src1 == x->temp_dest &&
                  x->temp_dest == instr->temp_dest)) continue;
            if (i > body_hi) continue;
            if (i > header_idx && i < def_idx) return false;
            if (i > header_idx && i <= body_hi) {
                bool in_body = false;
                for (int b = 0; b < body_count; b++)
                    if (loop_body[b] == i) { in_body = true; break; }
                if (!in_body) return false;
            }
        }
    } else
    /* Sprint 563: hoisting executes the definition on the zero-trip
     * path too.  If the dest temp also has a definition before the
     * loop and is used outside the body, that use observes the
     * pre-loop value when the loop never runs (a promoted local
     * assigned only inside the loop); hoisting would overwrite it.
     * The shape was masked while a SEXT32 on the copy source kept
     * the copy non-invariant; extension elision exposed it. */
    {
        int body_lo = body_count ? loop_body[0] : header_idx;
        int body_hi = body_count ? loop_body[body_count - 1] : header_idx;
        bool defined_before = false, used_outside = false;
        int fc = (int)ir_get_count(c);
        for (int i = 0; i < fc; i++) {
            Instr *x = ir_get(c, i);
            if (!x || x->op == OP_NOP || x->op == OP_DEAD) continue;
            if (i < header_idx && x->temp_dest == instr->temp_dest &&
                x->op != OP_CALL && x->op != OP_CALL_INDIRECT &&
                x->op != OP_SYSCALL && x->op != OP_CLONE && x->op != OP_ASM)
                defined_before = true;
            if ((i < body_lo || i > body_hi) &&
                (x->temp_src1 == instr->temp_dest ||
                 x->temp_src2 == instr->temp_dest))
                used_outside = true;
        }
        if (defined_before && used_outside) return false;
    }

    /* In-place self-reference (src == dest, e.g. SEXT32 r, r) reads the
     * pre-loop value of dest.  Hoisting it is sound ONLY for idempotent
     * pure conversions of a value that is constant across the loop (the
     * dest single-definition check above already guarantees no other
     * in-body definition).  In-place BINARY arithmetic (e.g. ADD r, r, 1)
     * is self-referential and loop-dependent: it must NOT be exempted -
     * the source checks below reject it correctly, because its only
     * in-body definition is itself, which is not marked invariant. */
    int opc = (int)instr->op;
    bool is_conversion =
        (opc == OP_SEXT8 || opc == OP_SEXT16 || opc == OP_SEXT32 ||
         opc == OP_ZEXT8 || opc == OP_ZEXT16 || opc == OP_ZEXT32 ||
         opc == OP_NOT || opc == OP_LNOT ||
         opc == OP_CVTTSD2SI || opc == OP_CVTSI2SD);
    bool self_ref_exempt = is_conversion && instr->temp_src1 == instr->temp_dest;
    bool self_ref_exempt2 = is_conversion && instr->temp_src2 == instr->temp_dest;

    /* Verify src1: every definition in the loop must be invariant, and a
     * definition outside the loop must lie before the header. */
    if (instr->temp_src1 != TEMP_NONE && !self_ref_exempt) {
        int def_pos = -1;
        for (int i = 0; i < body_count; i++) {
            Instr *def = ir_get(c, loop_body[i]);
            if (def && def->temp_dest == instr->temp_src1) {
                if (!invariant_map[loop_body[i]]) return false;
                if (def_pos < 0) def_pos = loop_body[i];
            }
        }
        if (def_pos < 0) {
            int fc = (int)ir_get_count(c);
            for (int i = 0; i < fc; i++) {
                Instr *def = ir_get(c, i);
                if (def && def->temp_dest == instr->temp_src1) { def_pos = i; break; }
            }
            if (def_pos < 0 || def_pos >= header_idx) return false;
        }
    }

    /* Verify src2: every definition in the loop must be invariant, and a
     * definition outside the loop must lie before the header. */
    if (instr->temp_src2 != TEMP_NONE && !self_ref_exempt2) {
        int def_pos = -1;
        for (int i = 0; i < body_count; i++) {
            Instr *def = ir_get(c, loop_body[i]);
            if (def && def->temp_dest == instr->temp_src2) {
                if (!invariant_map[loop_body[i]]) return false;
                if (def_pos < 0) def_pos = loop_body[i];
            }
        }
        if (def_pos < 0) {
            int fc = (int)ir_get_count(c);
            for (int i = 0; i < fc; i++) {
                Instr *def = ir_get(c, i);
                if (def && def->temp_dest == instr->temp_src2) { def_pos = i; break; }
            }
            if (def_pos < 0 || def_pos >= header_idx) return false;
        }
    }

    return true;
}

/**
 * Check if instruction has side effects that prevent moving
 */
static bool instr_has_moving_side_effects(Instr *instr) {
    if (!instr) return true;
    if (instr->temp_dest != TEMP_NONE && !zc_temp_is_user(instr->temp_dest)) return true;

    return ir_op_has_flags(instr->op,
        IR_OPF_CALL | IR_OPF_RET |
        IR_OPF_MEM_WRITE_BASIC | IR_OPF_X87_MEM | IR_OPF_VL_MASK_STORE |
        IR_OPF_KWRITE | IR_OPF_VLA | IR_OPF_ATOMIC | IR_OPF_MFENCE |
        IR_OPF_TRAP | IR_OPF_ASM | IR_OPF_LABEL | IR_OPF_JMP | IR_OPF_CBRANCH |
        IR_OPF_SETJMP | IR_OPF_PROLOGUE | IR_OPF_EPILOGUE |
        IR_OPF_CALLEE_SAVE | IR_OPF_PARAM_SAVE | IR_OPF_PARAM_LOAD);
}

/**
 * Loop-invariant code motion (LICM)
 * Hoists loop-invariant instructions to the loop preheader using a safe Two-Pass Rebuild.
 */
void opt_licm(ZeroCCCompiler *c) {
    if (c && c->lowering.has_setjmp) return;
    LoopAnalysisState state;
    loop_analysis_init(&state);

    /* Detect loops */
    detect_loops(c, &state);

    if (state.loop_count == 0) {
        loop_analysis_free(&state);
        return;
    }

    /* Profile: count loops detected */
    opt_profile_count_licm_loop();

    int ir_count = (int)ir_get_count(c);
    bool *global_hoist = calloc(ir_count, sizeof(bool));
    if (!global_hoist) {
        loop_analysis_free(&state);
        return;
    }

    /* Array to track which loop header receives hoisted instructions */
    /* hoist_at_header[header_idx] will store a linked/dynamic list or we can map per loop */
    int total_hoisted = 0;

    /* Analyze each loop and mark invariants */
    for (int l = 0; l < state.loop_count; l++) {
        LoopInfo *loop = &state.loops[l];

        /* If the loop contains function calls, hoisting loop-invariant constants/computations
         * out of the loop into the preheader extends their live ranges across all calls inside
         * the loop. If there are insufficient callee-saved registers (only 5 on x86-64),
         * caller-saved registers will be assigned and clobbered by the calls!
         * Therefore, do not hoist out of loops containing calls. */
        bool loop_has_call = false;
        bool loop_has_asm = false;
        for (int i = 0; i < loop->body_count; i++) {
            Instr *ins = ir_get(c, loop->body_indices[i]);
            if (ins && (ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT ||
                          ins->op == OP_SYSCALL || ins->op == OP_CLONE)) {
                loop_has_call = true;
                break;
            }
            /* Sprint 135: an inline asm in the loop may read/write any
             * memory (its template is opaque), so stack-slot loads in the
             * loop are not invariant - same conservative skip as calls. */
            if (ins && ins->op == OP_ASM) {
                loop_has_asm = true;
                break;
            }
        }
        if (loop_has_call || loop_has_asm) {
            continue;
        }

        /* Compute invariants for this loop */
        bool *invariant = loop->is_invariant;
        memset(invariant, 0, sizeof(bool) * loop->capacity);

        /* Iteratively compute invariants (fixed point) */
        bool changed = true;
        int iterations = 0;
        while (changed && iterations < 10) {
            changed = false;
            iterations++;

            for (int i = 0; i < loop->body_count; i++) {
                int idx = loop->body_indices[i];
                if (invariant[idx]) continue;

                Instr *instr = ir_get(c, idx);
                if (!instr) continue;

                if (instr_is_invariant(c, instr, invariant, loop->body_indices, loop->body_count, loop->header_idx)) {
                    if (!instr_has_moving_side_effects(instr)) {
                        invariant[idx] = true;
                        changed = true;
                    }
                }
            }
        }

        /* Mark hoisted instructions */
        for (int i = 0; i < loop->body_count; i++) {
            int idx = loop->body_indices[i];
            if (invariant[idx]) {
                opt_profile_count_licm_invariant();
                if (!global_hoist[idx]) {
                    global_hoist[idx] = true;
                    total_hoisted++;
                }
            }
        }
    }

    if (total_hoisted == 0) {
        free(global_hoist);
        loop_analysis_free(&state);
        opt_licm_store_hoist(c);
        return;
    }

    /* Sprint 1399: rename the dest of each hoisted address
     * materialization to a fresh temp and rewrite its in-body uses,
     * innermost loops first so a nested use binds to the inner hoist.
     * The guards in instr_is_invariant have already refused every use
     * that could observe the original dest after the loop. */
    {
        bool *renamed = calloc(ir_count, sizeof(bool));
        if (renamed) {
            for (int pass = 0; pass < state.loop_count; pass++) {
                int best = -1;
                for (int l = 0; l < state.loop_count; l++) {
                    LoopInfo *lp = &state.loops[l];
                    bool pending = false;
                    for (int b = 0; b < lp->body_count; b++) {
                        int idx = lp->body_indices[b];
                        Instr *ins = ir_get(c, idx);
                        if (lp->is_invariant[idx] && !renamed[idx] && ins &&
                            (ins->op == OP_MOV_GLOBAL || ins->op == OP_LEA_RIP ||
                             ins->op == OP_LEA ||
                             (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE)))
                            pending = true;
                    }
                    if (pending && (best < 0 ||
                        lp->body_count < state.loops[best].body_count))
                        best = l;
                }
                if (best < 0) break;
                LoopInfo *lp = &state.loops[best];
                for (int b = 0; b < lp->body_count; b++) {
                    int idx = lp->body_indices[b];
                    Instr *ins = ir_get(c, idx);
                    if (!lp->is_invariant[idx] || renamed[idx] || !ins ||
                        (ins->op != OP_MOV_GLOBAL && ins->op != OP_LEA_RIP &&
                         ins->op != OP_LEA &&
                         !(ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE)))
                        continue;
                    uint32_t fresh = (uint32_t)zc_alloc_temp(c);
                    uint32_t old = ins->temp_dest;
                    /* Rewrite only uses this definition reaches: stop
                     * at the next in-body redefinition of the scratch
                     * dest (Sprint 1400; later uses read that def). */
                    int cutoff = lp->body_count;
                    for (int u = 0; u < lp->body_count; u++) {
                        if (lp->body_indices[u] <= idx) continue;
                        Instr *x = ir_get(c, lp->body_indices[u]);
                        if (x && x->temp_dest == old) { cutoff = u; break; }
                    }
                    /* An in-place conversion at the cutoff reads the
                     * hoisted value (src rewritten) but keeps writing
                     * the old dest, so later uses still read the
                     * converted value and are not rewritten. */
                    int rewrite_end = cutoff;
                    if (cutoff < lp->body_count) {
                        Instr *x = ir_get(c, lp->body_indices[cutoff]);
                        if (x && licm_inplace_op(x->op) &&
                            x->temp_src1 == x->temp_dest)
                            rewrite_end = cutoff + 1;
                    }
                    for (int u = 0; u < rewrite_end; u++) {
                        Instr *use = ir_get(c, lp->body_indices[u]);
                        if (!use || use == ins) continue;
                        if (use->temp_src1 == old) use->temp_src1 = fresh;
                        if (use->temp_src2 == old) use->temp_src2 = fresh;
                    }
                    ins->temp_dest = fresh;
                    renamed[idx] = true;
                }
            }
            free(renamed);
        }
    }

    /* =========================================================================
     * PASS 2: Two-Pass Rebuild into new IRArena
     * ========================================================================= */
    /* Sprint 414: a header that outside jumps enter gets a preheader label in
     * front of its hoisted code; those jumps are retargeted to it. */
    int *pre_label = malloc(ir_count * sizeof(int));
    if (!pre_label) {
        free(global_hoist);
        loop_analysis_free(&state);
        return;
    }
    for (int i = 0; i < ir_count; i++) pre_label[i] = -1;
    for (int l = 0; l < state.loop_count; l++) {
        LoopInfo *lp = &state.loops[l];
        if (!lp->side_entry || pre_label[lp->header_idx] >= 0) continue;
        bool any = false;
        int last = lp->exit_idx;
        for (int l2 = 0; l2 < state.loop_count; l2++) {
            LoopInfo *q = &state.loops[l2];
            if (q->header_idx != lp->header_idx) continue;
            if (q->exit_idx > last) last = q->exit_idx;
            for (int b = 0; b < q->body_count; b++)
                if (q->is_invariant[q->body_indices[b]]) any = true;
        }
        Instr *hl2 = ir_get(c, lp->header_idx);
        if (!any || !hl2 || hl2->op != OP_LABEL || (int)c->ir.next_label >= 60000) continue;
        int pre = (int)c->ir.next_label++;
        uint16_t old = hl2->label_idx;
        for (int j = 0; j < ir_count; j++) {
            if (j >= lp->header_idx && j <= last) continue;
            Instr *x = ir_get(c, j);
            if (x && x->label_idx == old && (x->op == OP_JMP || ir_op_has_flags((Opcode)x->op, IR_OPF_CBRANCH)))
                x->label_idx = (uint16_t)pre;
        }
        pre_label[lp->header_idx] = pre;
    }

    IRArena new_arena;
    if (!ir_arena_init(&new_arena, ir_count + total_hoisted + state.loop_count + 16)) {
        free(pre_label);
        free(global_hoist);
        loop_analysis_free(&state);
        return;
    }

    /* Array to map old instruction indices to new instruction indices */
    int *old_to_new = malloc(ir_count * sizeof(int));
    if (!old_to_new) {
        ir_arena_free(&new_arena);
        free(pre_label);
        free(global_hoist);
        loop_analysis_free(&state);
        return;
    }
    for (int i = 0; i < ir_count; i++) old_to_new[i] = -1;

    /* For each loop header, collect instructions to hoist before it.
     * Multiple natural loops can share one header (multiple backedges into
     * the same label, e.g. `continue` plus the main backedge).  The union of
     * ALL such loops' invariants must be emitted at the header: an invariant
     * marked for hoisting by any of them is NOP'd in place, so failing to
     * emit it here loses the definition (Sprint 35 Phase 0 regression:
     * `MOV_IMM r51, 1` in test/jit/break_continue.c was NOP'd but never
     * hoisted, leaving r51 undefined). */
    bool *emitted_at_header = calloc(ir_count, sizeof(bool));
    for (int i = 0; i < ir_count; i++) {
        if (pre_label[i] >= 0) {
            Instr lab = { .op = OP_LABEL, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE,
                          .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF,
                          .label_idx = (uint16_t)pre_label[i] };
            ir_arena_emit(&new_arena, lab);
        }
        /* Emit all invariant instructions belonging to any loop whose
         * header is at i, deduplicated across loops. */
        for (int l = 0; l < state.loop_count; l++) {
            LoopInfo *loop = &state.loops[l];
            if (loop->header_idx != i) continue;
            for (int b = 0; b < loop->body_count; b++) {
                int b_idx = loop->body_indices[b];
                if (loop->is_invariant[b_idx] && !emitted_at_header[b_idx]) {
                    Instr *inv_instr = ir_get(c, b_idx);
                    if (inv_instr) {
                        ir_arena_emit(&new_arena, *inv_instr);
                        emitted_at_header[b_idx] = true;
                        opt_profile_count_licm_moved();
                    }
                }
            }
        }

        /* Emit current instruction or OP_NOP if it was hoisted */
        Instr *orig_instr = ir_get(c, i);
        if (!orig_instr) continue;

        if (global_hoist[i]) {
            /* Replace original in-loop instruction with OP_NOP */
            Instr nop_instr = {
                .op = OP_NOP,
                .temp_dest= TEMP_NONE,
                .temp_src1= TEMP_NONE,
                .temp_src2= TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = 0,
                .imm64 = 0,
                .label_idx = 0
            };
            old_to_new[i] = (int)new_arena.count;
            ir_arena_emit(&new_arena, nop_instr);
        } else {
            old_to_new[i] = (int)new_arena.count;
            ir_arena_emit(&new_arena, *orig_instr);
        }
    }

    /* Sprint 154: the OP_ASM payload travels with its anchor in the
     * buffer - nothing to remap. */
    if (c) {
        /* Replace compiler's ir_arena buffer with new_arena */
        ir_arena_free(&c->ir.arena);
        c->ir.arena = new_arena;
    } else {
        ir_arena_free(&new_arena);
    }

    free(old_to_new);
    free(pre_label);
    free(emitted_at_header);
    free(global_hoist);
    loop_analysis_free(&state);
    opt_licm_store_hoist(c);
}

typedef struct {
    uint32_t addr_temp;
    int32_t addr_slot;     /* stack slot if addr is loaded from [fp+slot], else 0 */
    uint32_t accum_temp;
    Opcode store_op;
    Opcode load_op;
    int addr_def_idx;      /* index of in-loop def of addr_temp, or -1 if outside */
    int header_idx;
    int exit_labels[8];
    int exit_positions[8];
    int exit_count;
    int start_idx;
    int end_idx;
} InvariantStoreCand;

static bool is_same_addr(ZeroCCCompiler *c, int from_idx, int start_idx, uint32_t t, uint32_t target_addr, int32_t target_slot) {
    if (t == target_addr) return true;
    /* Sprint 1400: trace register copies even when the address temp was
     * defined outside the loop (LICM-hoisted slot load); previously the
     * in-loop slot load gave target_slot and copies traced through it. */
    for (int k = from_idx - 1; k >= 0 && k >= from_idx - 64; k--) {
        Instr *ins = ir_get(c, k);
        if (!ins) continue;
        if (ins->temp_dest == t) {
            if (target_slot < 0 && ins->op == OP_MOV &&
                ins->temp_src1 == TEMP_NONE && ins->imm == target_slot) {
                return true;
            }
            if (ins->op == OP_MOV_REG) {
                return is_same_addr(c, k, start_idx, ins->temp_src1, target_addr, target_slot);
            }
            return false;
        }
    }
    return false;
}

static bool check_addr_invariant(ZeroCCCompiler *c, int start, int end, uint32_t addr, int *out_def_idx, int32_t *out_slot) {
    *out_def_idx = -1;
    *out_slot = 0;
    int def_count = 0;
    int def_idx = -1;

    for (int i = start; i <= end; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->temp_dest == addr) {
            def_count++;
            def_idx = i;
        }
    }

    if (def_count == 0) {
        return true;
    }

    if (def_count == 1) {
        Instr *d = ir_get(c, def_idx);
        if (d && d->op == OP_MOV && d->temp_src1 == TEMP_NONE && d->imm < 0) {
            int32_t slot = d->imm;
            bool slot_written = false;
            for (int i = start; i <= end; i++) {
                Instr *ins = ir_get(c, i);
                if (ins && ins->op == OP_MOV_MEM && ins->imm == slot) {
                    slot_written = true;
                    break;
                }
            }
            if (!slot_written) {
                *out_def_idx = def_idx;
                *out_slot = slot;
                return true;
            }
        }
        if (d && d->op == OP_LEA && d->imm < 0) {
            *out_def_idx = def_idx;
            *out_slot = d->imm;
            return true;
        }
    }

    return false;
}

/* Sprint 1408: origin of a pointer temp, for store-hoist alias refusal.
 * Delaying the candidate store to the loop exits is only sound when no
 * other in-loop access can observe or overwrite the stored object.
 * Loads through the candidate address itself are rewritten to the
 * accumulator; every other memory access must be proven disjoint.
 * Origin is object identity, not exact address: pointer arithmetic
 * (indexing) keeps the base object's origin, since a defined access
 * through it stays inside that object. */
typedef struct {
    int kind;            /* 0 unknown, 1 frame object, 2 global object */
    int32_t frame_off;   /* LEA offset of the base object */
    const char *global;  /* symbol name for kind 2 */
} LicmPtrOrigin;

static LicmPtrOrigin licm_ptr_origin(ZeroCCCompiler *c, uint32_t temp, int before_idx, int depth) {
    LicmPtrOrigin unknown = {0, 0, NULL};
    if (temp == TEMP_NONE || depth > 16) return unknown;
    int def_idx = -1;
    for (int k = before_idx - 1; k >= 0; k--) {
        Instr *ins = ir_get(c, k);
        if (ins && ins->temp_dest == temp && ins->op != OP_NOP && ins->op != OP_DEAD) {
            def_idx = k;
            break;
        }
    }
    if (def_idx < 0) return unknown;
    Instr *d = ir_get(c, def_idx);
    switch (d->op) {
        case OP_LEA: {
            LicmPtrOrigin o = {1, (int32_t)d->imm64, NULL};
            return o;
        }
        case OP_MOV_GLOBAL:
        case OP_LEA_RIP: {
            LicmPtrOrigin o = {2, 0, (const char *)(intptr_t)d->imm64};
            return o;
        }
        case OP_MOV_REG:
        case OP_SEXT32:
        case OP_ZEXT32:
            return licm_ptr_origin(c, d->temp_src1, def_idx, depth + 1);
        case OP_ADD:
        case OP_SUB: {
            LicmPtrOrigin o = licm_ptr_origin(c, d->temp_src1, def_idx, depth + 1);
            if (o.kind != 0) return o;
            return licm_ptr_origin(c, d->temp_src2, def_idx, depth + 1);
        }
        case OP_MOV: {
            /* Pointer loaded from a frame slot: trace the last store to
             * that slot before the load. */
            if (d->temp_src1 != TEMP_NONE) return unknown;
            for (int k = def_idx - 1; k >= 0; k--) {
                Instr *ins = ir_get(c, k);
                if (ins && ins->op == OP_MOV_MEM && ins->imm == d->imm)
                    return licm_ptr_origin(c, ins->temp_src1, k, depth + 1);
            }
            return unknown;
        }
        default:
            return unknown;
    }
}

static bool licm_origins_disjoint(LicmPtrOrigin a, LicmPtrOrigin b) {
    if (a.kind == 1 && b.kind == 1) {
        int32_t diff = a.frame_off - b.frame_off;
        if (diff < 0) diff = -diff;
        return diff >= 8;
    }
    if ((a.kind == 1 && b.kind == 2) || (a.kind == 2 && b.kind == 1))
        return true;
    if (a.kind == 2 && b.kind == 2 && a.global && b.global)
        return strcmp(a.global, b.global) != 0;
    return false;
}

/* True when a direct frame-slot access at slot_off may touch the
 * candidate store's object. A slot whose address is never taken cannot
 * be named by an unknown pointer in a defined program (the same
 * assumption stack_slot_is_invariant_in_loop makes). */
static bool licm_slot_may_alias(ZeroCCCompiler *c, LicmPtrOrigin cand, int32_t slot_off) {
    if (cand.kind == 1) {
        int32_t diff = cand.frame_off - slot_off;
        if (diff < 0) diff = -diff;
        return diff < 8;
    }
    if (cand.kind == 2) return false;
    int fc = (int)ir_get_count(c);
    for (int i = 0; i < fc; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LEA && (int32_t)ins->imm64 == slot_off)
            return true;
    }
    return false;
}

/**
 * Loop-invariant store hoisting / Scalar Replacement of Aggregates (SROA)
 * Hoists invariant memory writes outside loop bodies by loading into a register
 * accumulator in the preheader and committing the final store in loop exit blocks.
 */
void opt_licm_store_hoist(ZeroCCCompiler *c) {
    if (!c || c->lowering.has_setjmp) return;
    if (!cfg_build(c)) return;

    ZeroCCCFG *cfg = &c->ir.cfg;
    if (cfg->loop_count == 0) return;

    size_t count = ir_get_count(c);
    InvariantStoreCand cands[16];
    int cand_count = 0;

    for (int l = 0; l < cfg->loop_count && cand_count < 16; l++) {
        int h = cfg->loops[l].header;
        int u = cfg->loops[l].backedge_from;
        if (h < 0 || h >= cfg->block_count || u < 0 || u >= cfg->block_count) continue;

        int start = (int)cfg->blocks[h].start;
        int end = (int)cfg->blocks[u].end - 1;
        if (end - start < 3) continue;

        /* Delaying stores across an atomic RMW or fence needs an alias and
         * memory-order proof. In particular, CAS failure writes back the
         * observed value for the next retry, including in a nested loop. */
        bool safe = true;
        for (int i = start; i <= end; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins) continue;
            if (ir_op_has_flags(ins->op, IR_OPF_CALL | IR_OPF_ASM | IR_OPF_RET |
                                IR_OPF_EPILOGUE | IR_OPF_SETJMP | IR_OPF_ATOMIC |
                                IR_OPF_MFENCE)) {
                safe = false;
                break;
            }
        }
        if (!safe) continue;

        /* Find all pointer stores in the loop */
        int store_count = 0;
        int first_store_idx = -1;
        Opcode store_op = OP_NOP;
        uint32_t cand_addr = TEMP_NONE;

        for (int i = start; i <= end; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins) continue;
            if (ins->op == OP_STORE_32 || ins->op == OP_STORE_64 ||
                ins->op == OP_STORE_16 || ins->op == OP_STORE_BYTE) {
                if (cand_addr == TEMP_NONE) {
                    cand_addr = ins->temp_src2;
                    store_op = ins->op;
                    first_store_idx = i;
                }
                /* Verify all pointer stores in this loop target the same invariant address */
                if (ins->temp_src2 != cand_addr || ins->op != store_op) {
                    safe = false;
                    break;
                }
                store_count++;
            } else if (ins->op == OP_VSTORE || ins->op == OP_FSTORE ||
                       ins->op == OP_FLD_M64REAL || ins->op == OP_FSTP_M64REAL ||
                       ins->op == OP_FSTP_M80REAL || ins->op == OP_FSTP_M32REAL || ins->op == OP_X87_BIN_POP || ins->op == OP_X87_CMP_POP2 || ins->op == OP_VOLATILE_LOAD128 ||
                       ins->op == OP_VSTORESS || ins->op == OP_VSTORESD) {
                safe = false;
                break;
            }
        }
        if (!safe || store_count == 0 || cand_addr == TEMP_NONE) continue;

        /* Verify cand_addr is loop-invariant */
        int addr_def_idx = -1;
        int32_t addr_slot = 0;
        if (!check_addr_invariant(c, start, end, cand_addr, &addr_def_idx, &addr_slot)) {
            continue;
        }

        /* Determine matching load opcode */
        Opcode load_op = OP_NOP;
        switch (store_op) {
            case OP_STORE_32: load_op = OP_LOAD_32; break;
            case OP_STORE_64: load_op = OP_DEREF; break;
            case OP_STORE_16: load_op = OP_LOAD_16; break;
            case OP_STORE_BYTE: load_op = OP_LOAD_BYTE; break;
            default: break;
        }
        if (load_op == OP_NOP) continue;

        /* Sprint 1408: the delayed store must not be observable inside
         * the loop except through loads the rewrite turns into
         * accumulator reads. Refuse when any other in-loop access may
         * alias the stored object: a direct frame-slot load/store of
         * the same local (`i < limit` while `*p = 5` with p = &limit
         * read the stale slot and ran 100 trips instead of 5), a load
         * through another pointer to the same object (other pointer,
         * global, array element, struct field, narrower width), a
         * direct slot store the exit commit would overwrite, or any
         * other memory write. Disjointness is proven by pointer
         * origin (frame object vs frame object at least a slot apart,
         * frame vs global, distinct globals); unknown origins refuse. */
        {
            LicmPtrOrigin cand_origin = licm_ptr_origin(c, cand_addr, end + 1, 0);
            Instr *addr_def = addr_def_idx >= 0 ? ir_get(c, addr_def_idx) : NULL;
            bool addr_is_ptr_reload = addr_def && addr_def->op == OP_MOV &&
                                      addr_def->temp_src1 == TEMP_NONE;
            for (int i = start; i <= end && safe; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE) {
                    /* The pointer reload itself is replaced by the
                     * preheader load; any other slot load must be
                     * disjoint from the stored object. A reload-shaped
                     * load into a different temp would be deleted by
                     * the rewrite while its uses remain: refuse. */
                    if (addr_is_ptr_reload && addr_slot < 0 && ins->imm == addr_slot) {
                        if (ins->temp_dest != cand_addr) safe = false;
                        continue;
                    }
                    if (licm_slot_may_alias(c, cand_origin, ins->imm)) safe = false;
                    continue;
                }
                if (ins->op == OP_MOV_MEM) {
                    if (licm_slot_may_alias(c, cand_origin, ins->imm)) safe = false;
                    continue;
                }
                if (ins->op == store_op && ins->temp_src2 == cand_addr)
                    continue; /* the candidate store itself */
                if (ir_op_has_flags(ins->op, IR_OPF_MEM_WRITE | IR_OPF_STORE64 |
                                             IR_OPF_X87_MEM)) {
                    safe = false;
                    break;
                }
                bool is_load = ir_op_has_flags(ins->op, IR_OPF_MEM_READ) ||
                               ins->op == OP_VLOAD || ins->op == OP_VLOADSS ||
                               ins->op == OP_VLOADSD || ins->op == OP_V256_LOAD ||
                               ins->op == OP_V512_LOAD;
                if (!is_load) continue;
                if (ins->op == load_op &&
                    is_same_addr(c, i, start, ins->temp_src1, cand_addr, addr_slot))
                    continue; /* rewritten to an accumulator read */
                LicmPtrOrigin load_origin = licm_ptr_origin(c, ins->temp_src1, i, 0);
                if (!licm_origins_disjoint(cand_origin, load_origin))
                    safe = false;
            }
            if (!safe) continue;
        }

        /* Find all loop exit blocks; also check must-execute safety (Sprint 1489):
         * speculative preheader load + exit commit traps on NULL/read-only memory
         * when an interior branch can skip the store or a 0-trip exit precedes it. */
        int exit_labels[8];
        int exit_positions[8];
        int exit_count = 0;
        bool has_interior_branch = false, has_exit_before_store = false;

        for (int i = start; i <= end; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins) continue;
            if (ins->op == OP_JE || ins->op == OP_JNE || ins->op == OP_JL ||
                ins->op == OP_JLE || ins->op == OP_JG || ins->op == OP_JCOND ||
                ins->op == OP_JMP) {
                int lbl = (int)ins->label_idx;
                int pos = -1;
                for (size_t k = 0; k < count; k++) {
                    Instr *ki = ir_get(c, k);
                    if (ki && ki->op == OP_LABEL && (int)ki->label_idx == lbl) {
                        pos = (int)k;
                        break;
                    }
                }
                if (pos >= 0 && (pos < start || pos > end)) {
                    if (i < first_store_idx) has_exit_before_store = true;
                    bool dup = false;
                    for (int e = 0; e < exit_count; e++) {
                        if (exit_labels[e] == lbl) { dup = true; break; }
                    }
                    if (!dup && exit_count < 8) {
                        exit_labels[exit_count] = lbl;
                        exit_positions[exit_count] = pos;
                        exit_count++;
                    }
                } else if (pos > start && pos <= end) {
                    has_interior_branch = true;
                }
            }
        }
        Instr *adef = addr_def_idx >= 0 ? ir_get(c, addr_def_idx) : NULL;
        bool direct_local = adef && adef->op == OP_LEA;
        if (exit_count == 0 || has_interior_branch || (has_exit_before_store && !direct_local)) continue;

        /* Entry/exit placement safety (Sprint 301, c-torture 991016-1):
         * the accumulator load is emitted just before the header's first
         * instruction and the commit store right after each exit label.
         * Skip the candidate when those spots are reachable from paths
         * that never run the loop: a header label branched to from outside
         * the body leaves the accumulator uninitialized on the real entry
         * path, and an exit label branched to from outside the body runs
         * the commit store with a garbage accumulator and a dead address
         * temp on every such path (e.g. a shared epilogue label). */
        Instr *first = ir_get(c, start);
        if (first && first->op == OP_LABEL) {
            for (size_t k = 0; k < count && safe; k++) {
                if ((int)k >= start && (int)k <= end) continue;
                Instr *ki = ir_get(c, k);
                if (!ki) continue;
                if ((ki->op == OP_JE || ki->op == OP_JNE || ki->op == OP_JL ||
                     ki->op == OP_JLE || ki->op == OP_JG || ki->op == OP_JCOND ||
                     ki->op == OP_JMP) &&
                    (int)ki->label_idx == (int)first->label_idx) {
                    safe = false;
                }
            }
        }
        for (int e = 0; e < exit_count && safe; e++) {
            for (size_t k = 0; k < count && safe; k++) {
                if ((int)k >= start && (int)k <= end) continue;
                Instr *ki = ir_get(c, k);
                if (!ki) continue;
                if ((ki->op == OP_JE || ki->op == OP_JNE || ki->op == OP_JL ||
                     ki->op == OP_JLE || ki->op == OP_JG || ki->op == OP_JCOND ||
                     ki->op == OP_JMP) &&
                    (int)ki->label_idx == exit_labels[e]) {
                    safe = false;
                }
            }
        }
        /* Exit placement, second half (Sprint 411, c-torture execute/pr42833):
         * the commit store runs every time control reaches the exit label.
         * Refuse an exit label that sits before the loop (a branch back to an
         * outer loop header: the first trip through that label arrives from
         * code that never loaded the accumulator), and a forward exit label
         * that code outside the loop can fall into. */
        for (int e = 0; e < exit_count && safe; e++) {
            int pos = exit_positions[e];
            if (pos < start) { safe = false; break; }
            if (pos > end + 1) {
                int k = pos - 1;
                while (k > end) {
                    Instr *ki = ir_get(c, (size_t)k);
                    if (!ki || (ki->op != OP_LABEL && ki->op != OP_NOP && ki->op != OP_DEAD)) break;
                    k--;
                }
                if (k > end) {
                    Instr *ki = ir_get(c, (size_t)k);
                    if (!ki || (ki->op != OP_JMP && ki->op != OP_RET && ki->op != OP_JMP_INDIRECT)) safe = false;
                }
            }
        }
        if (!safe) continue;

        /* Allocate dedicated fresh temporary for accum_temp to avoid collision */
        uint32_t accum_temp = (uint32_t)zc_alloc_temp(c);

        InvariantStoreCand *cand = &cands[cand_count++];
        cand->addr_temp = cand_addr;
        cand->addr_slot = addr_slot;
        cand->accum_temp = accum_temp;
        cand->store_op = store_op;
        cand->load_op = load_op;
        cand->addr_def_idx = addr_def_idx;
        cand->header_idx = start;
        cand->exit_count = exit_count;
        for (int e = 0; e < exit_count; e++) {
            cand->exit_labels[e] = exit_labels[e];
            cand->exit_positions[e] = exit_positions[e];
        }
        cand->start_idx = start;
        cand->end_idx = end;
    }

    if (cand_count == 0) return;

    /* Rebuild IR arena with hoisted stores */
    IRArena new_arena;
    if (!ir_arena_init(&new_arena, count + cand_count * 8 + 32)) return;

    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;

        /* Check if this is a loop header receiving an initial preheader load */
        for (int c_idx = 0; c_idx < cand_count; c_idx++) {
            if ((int)i == cands[c_idx].header_idx) {
                if (cands[c_idx].addr_def_idx >= 0) {
                    Instr *addr_ins = ir_get(c, cands[c_idx].addr_def_idx);
                    if (addr_ins) ir_arena_emit(&new_arena, *addr_ins);
                }
                Instr pre_load = {
                    .op = cands[c_idx].load_op,
                    .temp_dest = cands[c_idx].accum_temp,
                    .temp_src1 = cands[c_idx].addr_temp,
                    .temp_src2 = TEMP_NONE,
                    .cond = 0,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF,
                    .imm = 0,
                    .imm64 = 0,
                    .label_idx = 0
                };
                ir_arena_emit(&new_arena, pre_load);
            }
        }

        /* Check if this instruction is inside a candidate loop */
        bool replaced = false;
        for (int c_idx = 0; c_idx < cand_count; c_idx++) {
            if ((int)i >= cands[c_idx].start_idx && (int)i <= cands[c_idx].end_idx) {
                if ((int)i == cands[c_idx].addr_def_idx) {
                    replaced = true;
                    break;
                }
                if (cands[c_idx].addr_slot < 0 && ins->op == OP_MOV &&
                    ins->temp_src1 == TEMP_NONE && ins->imm == cands[c_idx].addr_slot) {
                    replaced = true;
                    break;
                }
                if ((ins->op == cands[c_idx].load_op ||
                     (cands[c_idx].store_op == OP_STORE_64 && (ins->op == OP_LOAD64 || ins->op == OP_DEREF))) &&
                    is_same_addr(c, (int)i, cands[c_idx].start_idx, ins->temp_src1, cands[c_idx].addr_temp, cands[c_idx].addr_slot)) {
                    Instr mov = {
                        .op = OP_MOV_REG,
                        .temp_dest = ins->temp_dest,
                        .temp_src1 = cands[c_idx].accum_temp,
                        .temp_src2 = TEMP_NONE,
                        .cond = 0,
                        .flags_out = 0xFF,
                        .flags_in = 0xFF,
                        .imm = 0,
                        .imm64 = 0,
                        .label_idx = 0
                    };
                    ir_arena_emit(&new_arena, mov);
                    replaced = true;
                    break;
                }
                if (ins->op == cands[c_idx].store_op &&
                    is_same_addr(c, (int)i, cands[c_idx].start_idx, ins->temp_src2, cands[c_idx].addr_temp, cands[c_idx].addr_slot)) {
                    Instr mov = {
                        .op = OP_MOV_REG,
                        .temp_dest = cands[c_idx].accum_temp,
                        .temp_src1 = ins->temp_src1,
                        .temp_src2 = TEMP_NONE,
                        .cond = 0,
                        .flags_out = 0xFF,
                        .flags_in = 0xFF,
                        .imm = 0,
                        .imm64 = 0,
                        .label_idx = 0
                    };
                    ir_arena_emit(&new_arena, mov);
                    replaced = true;
                    break;
                }
            }
        }
        if (replaced) continue;

        /* Emit normal instruction */
        ir_arena_emit(&new_arena, *ins);

        /* If this was an exit label for any candidate, emit the final store right after */
        if (ins->op == OP_LABEL) {
            for (int c_idx = 0; c_idx < cand_count; c_idx++) {
                for (int e = 0; e < cands[c_idx].exit_count; e++) {
                    if ((int)ins->label_idx == cands[c_idx].exit_labels[e] &&
                        (int)i == cands[c_idx].exit_positions[e]) {
                        Instr exit_store = {
                            .op = cands[c_idx].store_op,
                            .temp_dest = TEMP_NONE,
                            .temp_src1 = cands[c_idx].accum_temp,
                            .temp_src2 = cands[c_idx].addr_temp,
                            .cond = 0,
                            .flags_out = 0xFF,
                            .flags_in = 0xFF,
                            .imm = 0,
                            .imm64 = 0,
                            .label_idx = 0
                        };
                        ir_arena_emit(&new_arena, exit_store);
                    }
                }
            }
        }
    }

    ir_arena_free(&c->ir.arena);
    c->ir.arena = new_arena;
    c->ir.cfg_version++;
}

/**
 * Strength reduction: replace multiplication with shifts/adds
 * Common pattern: x = i * constant -> x = i << n (for powers of 2)
 */
void opt_strength_reduction(ZeroCCCompiler *c) {
    (void)c;

    int count = (int)ir_get_count(c);

    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        // Look for multiplication patterns
        if (instr->op == OP_MUL && instr->temp_dest!= TEMP_NONE && instr->temp_dest != 0) {
            // Check if one operand is a constant power of 2
            // For now, we'd need to track which temp holds the constant
            // This is a simplified placeholder
        }

        // Check for shift patterns that could be optimized
        if (instr->op == OP_SHL && instr->temp_dest!= TEMP_NONE && instr->temp_dest != 0) {
            // Already a shift, nothing to do
        }
    }
}

/**
 * Branch simplification: remove dead branches and simplify constant conditions
 */
void opt_branch_simplify(ZeroCCCompiler *c) {
    if (!c) return;
    int count = (int)ir_get_count(c);

    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr || instr->op == OP_DEAD) continue;

        /* Redundant jump to immediate next label */
        if (instr->op == OP_JMP || instr->op == OP_JE || instr->op == OP_JNE ||
            instr->op == OP_JL || instr->op == OP_JLE || instr->op == OP_JG) {
            int next_idx = i + 1;
            while (next_idx < count && ir_get(c, next_idx)->op == OP_DEAD) {
                next_idx++;
            }
            if (next_idx < count) {
                Instr *next = ir_get(c, next_idx);
                if (next && next->op == OP_LABEL && next->label_idx == instr->label_idx) {
                    instr->op = OP_DEAD;
                }
            }
        }
    }
}

/**
 * Public API wrappers for opt_pass.c
 */
void opt_loop_analysis(ZeroCCCompiler *c) {
    (void)c;
    // Placeholder for future loop analysis
}
