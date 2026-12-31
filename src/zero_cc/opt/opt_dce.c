/* PASS: flag_dce, dce   FILE: src/zero_cc/opt/opt_dce.c
 * Two passes in one file. flag_dce runs first (-O1), then dce.
 * REQUIRES:   flag_dce: flag readers declare flags_in == REG_FLAGS.
 *             dce: per-instruction uses/defs from mark_uses, calls with
 *             OP_CALL_ARG runs, OP_ASM with its OP_ASM_ARG payload.
 * PRESERVES:  calls, syscalls, clone and instructions with side effects are
 *             never removed; OP_ASM operands stay live. Dead instructions are
 *             marked OP_DEAD and the IR is compacted in place. dce does not
 *             call cfg_invalidate: labels and jumps are untouched.
 * REFUSES:    flag_dce stops its forward scan at any jump, label, call,
 *             syscall, clone, setjmp or longjmp, and deletes only CMP and
 *             CMP_ZERO. dce keeps everything live when liveness does not
 *             converge within 10 sweeps (loop-carried chains too deep).
 * ASSUMES:    temps up to 65536 (full user id space) and VREG_COUNT physical
 *             registers; liveness is a function-wide fixpoint over all
 *             instructions, not per block.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff.
 */
#include "zero_cc/opt/opt_dce.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/types/symbols.h"

/**
 * Flag DCE: Remove CMP instructions whose flags are never used
 *
 * This pass runs BEFORE general DCE and specifically targets flag-setting
 * instructions (OP_CMP, OP_CMP_ZERO) that have no flag-reading successors.
 */
void opt_flag_dce(ZeroCCCompiler *c) {
    (void)c;

    int count = (int)ir_get_count(c);
    if (count == 0) {
        return;
    }

    // Forward pass: find dead flag-setting instructions
    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        // Only analyze flag-setting instructions
        if (instr->op != OP_CMP && instr->op != OP_CMP_ZERO) {
            continue;
        }

        // Check if flags are used by subsequent instructions
        bool flags_used = false;
        for (int j = i + 1; j < count; j++) {
            Instr *next = ir_get(c, j);
            if (!next) continue;

            // Check if this instruction reads flags BEFORE stopping at branches
            // (OP_JCOND is both a control-flow instruction and a flag reader).
            /* Sprint 1432 / 1506: COND_SET, JCOND, and CMOV_GT read flags even
             * if a pass omitted flags_in; REG_FLAGS is distinct from FLAGS_NONE. */
            if (next->flags_in == REG_FLAGS || next->op == OP_COND_SET ||
                next->op == OP_JCOND || next->op == OP_X86_CMOV_GT) {
                flags_used = true;
                break;
            }

            // Stop if flags are overwritten before any reader
            if (next->flags_out == REG_FLAGS || next->op == OP_CMP ||
                next->op == OP_CMP_ZERO || next->op == OP_CMP128 ||
                next->op == OP_CMP64) {
                break;
            }

            // Stop at control flow boundary
            if (next->op == OP_JMP ||
                next->op == OP_JE || next->op == OP_JNE ||
                next->op == OP_JL || next->op == OP_JLE ||
                next->op == OP_JG || next->op == OP_RET ||
                next->op == OP_LABEL || next->op == OP_CALL ||
                next->op == OP_SYSCALL || next->op == OP_CLONE || next->op == OP_JMP_INDIRECT ||
                next->op == OP_SETJMP || next->op == OP_LONGJMP) {
                break;
            }
        }

        // Mark as dead if flags never used
        if (!flags_used) {
            instr->op = OP_DEAD;
        }
    }
}

/**
 * Liveness tracking
 */
#define MAX_VREGS 65536  /* C2b: full 16-bit user temp-id space */
#define LIVENESS_MAX_SWEEPS 10
static bool g_live_temp[MAX_VREGS];
static bool g_live_prev[MAX_VREGS];
static bool g_live_vreg[VREG_COUNT];
static bool g_live_vreg_prev[VREG_COUNT];

/**
 * Clear liveness tracking
 */
static void clear_liveness(void) {
    memset(g_live_temp, 0, sizeof(g_live_temp));
    memset(g_live_vreg, 0, sizeof(g_live_vreg));
}

/**
 * Check if a temp is live
 */
static int is_live(int temp) {
    if (temp >= 0 && zc_temp_is_vreg((uint32_t)temp)) {
        return g_live_vreg[zc_vreg_index((uint32_t)temp)] ? 1 : 0;
    }
    if (temp < 0 || temp >= MAX_VREGS) {
        return 0;
    }
    return g_live_temp[temp] ? 1 : 0;
}

/**
 * Mark a temp as live
 */
static void mark_live(int temp) {
    if (temp >= 0 && zc_temp_is_vreg((uint32_t)temp)) {
        g_live_vreg[zc_vreg_index((uint32_t)temp)] = true;
        return;
    }
    if (temp >= 0 && temp < MAX_VREGS) {
        g_live_temp[temp] = true;
    }
}

/**
 * Check if instruction has side effects
 */
static int instr_has_side_effects(Instr *instr) {
    return ir_op_has_flags(instr->op,
        IR_OPF_MEM_WRITE | IR_OPF_STORE64 | IR_OPF_MOV_MEM | IR_OPF_KWRITE |
        IR_OPF_CALL | IR_OPF_CALL_ARG | IR_OPF_ATOMIC | IR_OPF_MFENCE |
        IR_OPF_TRAP | IR_OPF_OVF_TRAP | IR_OPF_SETJMP | IR_OPF_ASM | IR_OPF_ASM_PAYLOAD |
        IR_OPF_PUSH_POP | IR_OPF_STACK_ALIGN | IR_OPF_PARAM_SAVE |
        IR_OPF_VLA | IR_OPF_RET | IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_LABEL |
        IR_OPF_EPILOGUE | IR_OPF_FLAGS_WRITE) ? 1 : 0;
}

/**
 * Mark call argument temps as live
 * Handles args 1-2 (temp_src1/src2), args 2+ (OP_CALL_ARG pseudo-instructions)
 */
static void mark_call_args_live(ZeroCCCompiler *c, Instr *instr) {
    int arg_count = instr->temp_dest;

    // Args 1-2 from temp_src1/temp_src2
    if (arg_count > 0 && instr->temp_src1!= TEMP_NONE) {
        mark_live(instr->temp_src1);
    }
    if (arg_count > 1 && instr->temp_src2!= TEMP_NONE) {
        mark_live(instr->temp_src2);
    }

    // Args 2+ from OP_CALL_ARG pseudo-instructions following this call
    if (c) {
        size_t instr_idx = (size_t)(instr - ir_get_buffer(c));
        for (int a = 2; a < arg_count; a++) {
            size_t ca_idx = instr_idx + 1 + (a - 2);
            if (ca_idx >= ir_get_count(c)) break;
            const Instr *ca_instr = ir_get(c, ca_idx);
            if (ca_instr->op != OP_CALL_ARG) break;
            if (ca_instr->temp_src1 != TEMP_NONE) {
                mark_live(ca_instr->temp_src1);
            }
        }
    }
}

/**
 * Mark all temps used by an instruction as live
 */
static void mark_uses(ZeroCCCompiler *c, Instr *instr) {
    switch (instr->op) {
        case OP_ASM:
            /* Sprint 135; in-stream payload since Sprint 154: the inputs
             * (and m address temps, and in-out temps' pre-asm values) must
             * stay live for the template.  Operands are the OP_ASM_ARG run
             * following the anchor. */
            if (c) {
                size_t instr_idx = (size_t)(instr - ir_get_buffer(c));
                int op_count = (int)instr->temp_dest;
                for (int o = 0; o < op_count; o++) {
                    const Instr *arg = ir_get(c, instr_idx + 1 + (size_t)o);
                    if (!arg || arg->op != OP_ASM_ARG) break;
                    int t = (int)arg->temp_src1;
                    if (t == (int)TEMP_NONE) continue;
                    int kind = (int)arg->cond;
                    if (kind == ZC_ASM_OP_IN_R ||
                        kind == ZC_ASM_OP_INOUT_R ||
                        kind == ZC_ASM_OP_IN_M ||
                        kind == ZC_ASM_OP_OUT_M) {
                        mark_live(t);
                    }
                }
            }
            return;

        case OP_CALL:
        case OP_SYSCALL:
        case OP_CLONE:
            // Special handling for call/syscall/clone - mark all argument temps
            mark_call_args_live(c, instr);
            return;

        case OP_ATOMIC_CMPXCHG:
        case OP_ATOMIC_CMPXCHG_BOOL:
        case OP_V128_SELECT:
            // Atomic compare-and-exchange uses imm64 as expected temp; V128_SELECT uses imm64 as vector mask temp
            if (instr->temp_src1 != TEMP_NONE) {
                mark_live(instr->temp_src1);
            }
            if (instr->temp_src2 != TEMP_NONE) {
                mark_live(instr->temp_src2);
            }
            if ((uint32_t)instr->imm64 != TEMP_NONE) {
                mark_live((int)(uint32_t)instr->imm64);
            }
            return;

        case OP_OVF_TRAP:
        case OP_RVV_VSUXEI:
        case OP_RVV_VSSE:
        case OP_V128_SCATTER:
            /* The checked result is an input, even for flag-based guards:
             * its defining arithmetic must run before the guard.
             * Sprint 1418: scatter/strided-store ops likewise carry the
             * stored vector value in temp_dest (src1=base, src2=index/
             * stride); without this, DCE deleted the whole value chain
             * feeding a nested-loop auto-vectorized scatter and the
             * store read a zero/uninitialized vector. */
            if (instr->temp_dest != TEMP_NONE) mark_live(instr->temp_dest);
            /* fall through */
        default:
            // Standard handling for most instructions
            // Note: temp 0 (VREG_0/rax) is valid, only 0xFF means "no temp"
            if (instr->temp_src1!= TEMP_NONE) {
                mark_live(instr->temp_src1);
            }
            if (instr->temp_src2!= TEMP_NONE) {
                mark_live(instr->temp_src2);
            }
            return;
    }
}

/**
 * Run one backward liveness sweep (returns 1 on success).
 * Fills g_live_temp; caller manages clearing/re-marking roots.
 */
static int liveness_backward_sweep(ZeroCCCompiler *c, int count) {
    for (int i = count - 1; i >= 0; i--) {
        Instr *instr = ir_get(c, i);
        if (!instr || instr->op == OP_DEAD) continue;

        /* Special handling for OP_CALL/OP_SYSCALL/OP_CLONE: temp_dest holds arg_count,
         * not a temp ID. Always mark arguments as live - both have side effects. */
        if (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) {
            mark_uses(c, instr);
            continue;
        }

        /* If the instruction's result is live at this point (or the
         * instruction must execute for its side effects), its sources are
         * live too. */
        if (instr->temp_dest != TEMP_NONE) {
            if (is_live(instr->temp_dest) || instr_has_side_effects(instr)) {
                mark_uses(c, instr);
            }
        } else {
            mark_uses(c, instr);
        }
    }
    return 1;
}

/**
 * Compute liveness to a fixpoint.
 *
 * A single backward sweep is NOT sufficient in the presence of loops: a
 * temp defined at the bottom of a loop (loop-carried value, e.g. an
 * induction variable promoted by mem2reg) and used at the top of the loop
 * appears dead at its definition on the first sweep, so DCE would delete
 * the update and turn the loop infinite.  Each additional backward sweep
 * propagates liveness one more backedge, so iterate until the live set
 * stops growing.  If it does not converge within the bound, give up on
 * liveness entirely (mark everything live) - DCE must stay conservative.
 * Returns 1 if liveness is valid, 0 if DCE should skip deletion.
 */
static int compute_liveness_fixpoint(ZeroCCCompiler *c, int count) {
    clear_liveness();
    /* Return values are live at function exit */
    mark_live(VREG_0);
    mark_live(VREG_2);
    if (c->tgt.isa == ISA_AARCH32) {
        for (int i = 0; i < count; i++) {
            const Instr *instr = ir_get(c, i);
            if (instr && instr->op == OP_MOV && instr->temp_dest == VREG_A32_R2) {
                /* A base-PCS 128-bit vector return writes all four words. */
                mark_live(VREG_A32_R2);
                mark_live(VREG_3);
                break;
            }
        }
    }
    mark_live(VREG_F0);
    mark_live(VREG_F1);
    mark_live(VREG_F2); /* Sprint 830: AArch32 HFA return d2 */
    mark_live(VREG_F3); /* Sprint 830: AArch32 HFA return d3 */
    for (int sweep = 0; sweep < LIVENESS_MAX_SWEEPS; sweep++) {
        /* Mark the float/double return value (xmm0) live at exit */
        for (int i = count - 1; i >= 0; i--) {
            Instr *instr = ir_get(c, i);
            if (!instr) continue;
            if (instr->temp_dest != TEMP_NONE &&
                (ir_opcode_is_float(instr->op) || ir_opcode_is_simd(instr->op) ||
                 instr->op == OP_CVTSI2SD)) {
                mark_live(instr->temp_dest);
                break;
            }
        }
        liveness_backward_sweep(c, count);
        if (sweep > 0 &&
            memcmp(g_live_prev, g_live_temp, sizeof(g_live_temp)) == 0 &&
            memcmp(g_live_vreg_prev, g_live_vreg, sizeof(g_live_vreg)) == 0) {
            return 1; /* converged */
        }
        memcpy(g_live_prev, g_live_temp, sizeof(g_live_temp));
        memcpy(g_live_vreg_prev, g_live_vreg, sizeof(g_live_vreg));
    }
    return 0; /* did not converge: too deeply nested loop-carried values */
}

/**
 * Dead code elimination pass
 */
void opt_eliminate_dead_code(ZeroCCCompiler *c) {
    int count = (int)ir_get_count(c);
    if (count == 0) {
        return;
    }

    /* Phase 1: liveness to a fixpoint (see compute_liveness_fixpoint). */
    if (!compute_liveness_fixpoint(c, count)) {
        /* Non-convergent liveness: mark everything live so that nothing
         * is deleted.  DCE is an optimization; it must never delete a
         * live instruction. */
        memset(g_live_temp, 1, sizeof(g_live_temp));
        memset(g_live_vreg, 1, sizeof(g_live_vreg));
    }

    /* Phase 2: mark instructions whose result is dead and which have no
     * side effects. */
    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr || instr->op == OP_DEAD) continue;
        if (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) continue; /* calls always kept */
        if (instr->temp_dest == TEMP_NONE) continue; /* no result to be dead */
        if (is_live(instr->temp_dest) || instr_has_side_effects(instr)) continue;
        instr->op = OP_DEAD;
    }

    // Forward pass: compact IR (remove dead instructions)
    int write_idx = 0;

    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        if (instr->op != OP_DEAD) {
            // Keep this instruction
            if (write_idx != i) {
                Instr *dst = ir_get(c, write_idx);
                *dst = *instr;
            }
            /* Sprint 154: the OP_ASM payload (OP_ASM_ARG/OP_ASM_LABEL run)
             * is copied with the anchor - no side table to remap. */
            write_idx++;
        }
    }

    // Update IR count
    if (c) {
        c->ir.arena.count = (size_t)write_idx;
    }
}
