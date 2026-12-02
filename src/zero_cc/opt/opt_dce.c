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

            // Stop at control flow boundary
            if (next->op == OP_JMP || next->op == OP_JCOND ||
                next->op == OP_JE || next->op == OP_JNE ||
                next->op == OP_JL || next->op == OP_JLE ||
                next->op == OP_JG || next->op == OP_RET ||
                next->op == OP_LABEL || next->op == OP_CALL ||
                next->op == OP_SYSCALL || next->op == OP_CLONE || next->op == OP_JMP_INDIRECT ||
                next->op == OP_SETJMP || next->op == OP_LONGJMP) {
                break;
            }

            // Check if this instruction reads flags
            if (next->flags_in == REG_FLAGS) {
                flags_used = true;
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
    switch (instr->op) {
        // Memory writes have side effects
        case OP_STORE_BYTE:
        case OP_STORE_16:
        case OP_STORE_32:
        case OP_STORE_64:
        case OP_FSTORE:
        case OP_FLD_M64REAL:
        case OP_FSTP_M64REAL:
        case OP_FSTP_M80REAL:
        case OP_VSTORE:
        case OP_V256_STORE:
        case OP_V512_STORE:
        case OP_V512_MASK_STORE:
        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE:
        case OP_KMOVW_TO_K1:
        case OP_SVE_ST1:
        case OP_RVV_VSE:
        case OP_RVV_VSSE:
        case OP_RVV_VSUXEI:
        case OP_V128_STORE_STRIDED:
        case OP_V128_SCATTER: case OP_V512_SCATTERDPS: case OP_V512_PSCATTERDD: case OP_V512_SCATTERQPD: case OP_V512_PSCATTERQQ:
        case OP_VSTORESS:
        case OP_VSTORESD:
        case OP_VSTORESS_RAW:
        case OP_STORE128:
        case OP_STORE64:
        case OP_MOV_MEM:
        case OP_CALL:
        case OP_CALL_INDIRECT:
        case OP_CALL_ARG:
        case OP_SYSCALL:
        case OP_CLONE:
        case OP_SETJMP:
        case OP_LONGJMP:
        case OP_RET:
        case OP_JMP:
        case OP_JMP_INDIRECT:
        case OP_JE:
        case OP_JNE:
        case OP_JL:
        case OP_JLE:
        case OP_JG:
        case OP_JCOND:
        case OP_JMP_LABEL:
        case OP_LABEL:
        case OP_EPILOGUE:
        case OP_VLA_ALLOC:
        case OP_ATOMIC_XADD:
        case OP_ATOMIC_OR:
        case OP_ATOMIC_AND:
        case OP_ATOMIC_XOR:
        case OP_ATOMIC_CMPXCHG:
        case OP_ATOMIC_CMPXCHG_BOOL:
        case OP_ATOMIC_XCHG:
        case OP_MFENCE:
        case OP_TRAP:
        case OP_ASAN_CHECK:
        case OP_ASM:  /* Sprint 135: the template executes unconditionally */
        case OP_ASM_ARG:   /* Sprint 154: payload pseudo-instruction (travels
                            * with its OP_ASM anchor, never deleted alone) */
        case OP_ASM_LABEL: /* Sprint 154: goto-label pseudo-instruction */
        // Comparison/flag-setting instructions have side effects (affect jumps)
        case OP_CMP:
        case OP_CMP_ZERO:
        case OP_COND_SET:
            return 1;

        // Stack operations have side effects
        case OP_PUSH:
        case OP_POP:
        case OP_STACK_ALIGN:
            return 1;

        // Parameter saves have side effects (write caller-passed values to stack)
        case OP_PARAM_SAVE_INT:
        case OP_PARAM_SAVE_FP:
        case OP_VARIADIC_SPILL:
            return 1;

        default:
            return 0;
    }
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
    mark_live(VREG_F0);
    mark_live(VREG_F1);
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
        c->ir_arena.count = (size_t)write_idx;
    }
}
