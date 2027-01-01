/* PASS: constant_fold   FILE: src/zero_cc/opt/opt_constant_fold.c
 * REQUIRES:   constants come from OP_MOV_IMM; temps below 4096 are tracked.
 * PRESERVES:  64-bit precision (imm64); dest temp id; DIV/MOD signedness is
 *             taken from the dest temp tag (zc_div_is_unsigned), the same
 *             source the emitters use. A folded op's trailing OP_OVF_TRAP is
 *             marked OP_DEAD so no stale-flag trap survives.
 * REFUSES:    ops with a non-constant operand; temp 0 and temps >= 4096; a
 *             folded result is recorded as a constant only when its dest has a
 *             single definition.
 * ASSUMES:    the constant map is function-wide, so an operand temp that is
 *             redefined elsewhere must not be reported constant (g_def_count
 *             guards this); only integer binops are folded.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff.
 */
#include "zero_cc/opt/opt_constant_fold.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/opt/opt_pair64.h"

/**
 * Constant value storage (64-bit: C long / long long constants must fold
 * with full double-word precision - a 32-bit table truncated e.g.
 * 123456789012345LL to its low word and folded 64-bit sums in 32-bit
 * arithmetic, miscompiling any wide constant expression at -O1+).
 * Maps temp index to constant value
 */
#define CONST_MAP_SIZE 4096
static int64_t g_const_values[CONST_MAP_SIZE];
static bool g_is_const[CONST_MAP_SIZE];

static uint8_t g_def_count[CONST_MAP_SIZE];

/**
 * Check if a temp holds a single-definition constant value
 */
int ir_is_constant(int temp) {
    if (temp < 0 || temp >= CONST_MAP_SIZE) {
        return 0;
    }
    return (g_is_const[temp] && g_def_count[temp] == 1) ? 1 : 0;
}

/**
 * Get constant value from temp
 */
int64_t ir_get_constant(int temp) {
    if (temp < 0 || temp >= CONST_MAP_SIZE) {
        return 0;
    }
    return g_const_values[temp];
}

/**
 * Mark a temp as holding a constant
 */
static void mark_constant(int temp, int64_t value) {
    if (temp >= 0 && temp < CONST_MAP_SIZE) {
        g_is_const[temp] = true;
        g_const_values[temp] = value;
    }
}

/**
 * Clear constant tracking
 */
static void clear_constants(void) {
    memset(g_is_const, 0, sizeof(g_is_const));
    memset(g_const_values, 0, sizeof(g_const_values));
    memset(g_def_count, 0, sizeof(g_def_count));
}

/**
 * Fold binary operation with two 64-bit constants. Semantics mirror the
 * 64-bit machine ops: two's-complement ADD/SUB/MUL, idiv-class DIV/MOD,
 * logical SHR on the bit pattern, arithmetic SAR.
 */
static int64_t fold_binop(int op, int is_unsigned, int64_t left, int64_t right) {
    uint64_t ur = (uint64_t)right & 63;  /* x86 masks shift counts */
    switch (op) {
        case OP_ADD: return left + right;
        case OP_SUB: return left - right;
        case OP_MUL: return left * right;
        case OP_DIV:
            if (right == 0) return 0;
            return is_unsigned ? (int64_t)((uint64_t)left / (uint64_t)right) : (left / right);
        case OP_MOD:
            if (right == 0) return 0;
            return is_unsigned ? (int64_t)((uint64_t)left % (uint64_t)right) : (left % right);
        case OP_AND: return left & right;
        case OP_OR:  return left | right;
        case OP_XOR: return left ^ right;
        case OP_SHL: return (int64_t)((uint64_t)left << ur);
        case OP_SHR: return (int64_t)(((uint64_t)left >> ur));
        case OP_SAR: return (right >= 0 && right < 64) ? (left >> right) : left;
        default: return 0;
    }
}

/**
 * Constant folding pass
 *
 * Strategy: Only fold binary operations where BOTH operands are constants.
 * We replace the entire instruction with OP_MOV_IMM to the result.
 *
 * IMPORTANT: This pass runs BEFORE register allocation, so we can safely
 * modify the IR structure without breaking live range analysis.
 */
void opt_fold_constants(ZeroCCCompiler *c) {
    (void)c;

    clear_constants();
    opt_fold_pair64(c);

    int count = (int)ir_get_count(c);

    // First pass: collect all constant definitions from OP_MOV_IMM
    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        int dest = instr->temp_dest;
        if (dest == TEMP_NONE || dest == 0 || dest >= CONST_MAP_SIZE) continue;

        if (g_def_count[dest] < 255) g_def_count[dest]++;

        // Track constants from OP_MOV_IMM
        if (instr->op == OP_MOV_IMM) {
            // Use imm64 for full 64-bit precision
            mark_constant(dest, instr->imm64);
        }
    }

    // Second pass: fold binary operations with two constant operands
    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;

        // Fold binary operations with constants
        if (instr->op == OP_ADD || instr->op == OP_SUB ||
            instr->op == OP_MUL || instr->op == OP_DIV ||
            instr->op == OP_MOD || instr->op == OP_AND ||
            instr->op == OP_OR || instr->op == OP_XOR ||
            instr->op == OP_SHL || instr->op == OP_SHR ||
            instr->op == OP_SAR) {

            int left_const = ir_is_constant(instr->temp_src1);
            int right_const = ir_is_constant(instr->temp_src2);

            if (left_const && right_const) {
                // Both operands are constants - fold them (64-bit)
                int64_t left_val = ir_get_constant(instr->temp_src1);
                int64_t right_val = ir_get_constant(instr->temp_src2);
                /* Slice 2: DIV/MOD signedness from the dest temp's tag
                 * (the C type of the quotient), mark-fallback - the
                 * same source of truth the emitters use, so a folded
                 * constant and the emitted op can never disagree. */
                int is_unsigned = zc_div_is_unsigned(c, instr);
                int64_t result = zc_mark_apply(instr, fold_binop(instr->op, is_unsigned, left_val, right_val));

                // Replace with MOV_IMM - preserve dest, set src to 0xFF
                int dest = instr->temp_dest;
                instr->op = OP_MOV_IMM;
                instr->temp_dest = dest;
                instr->cond = 0;
                instr->width = 0;
                instr->imm = (int16_t)result;      // 16-bit for compatibility
                instr->imm64 = result;              // 64-bit for emitter
                instr->temp_src1= TEMP_NONE;
                instr->temp_src2= TEMP_NONE;
                instr->label_idx = 0;

                /* Sprint 118: a zero_san OP_OVF_TRAP rides on the folded op
                 * (its width-8 check reads the CPU OF flag set by the
                 * immediately-preceding addq/subq/imulq, its narrow check
                 * re-reads this op's result temp).  The op is gone at
                 * runtime, so the check must go with it: a stranded trap
                 * reads a stale OF flag and false-traps on valid constant
                 * code (non-deterministically, per caller flag state). */
                if (i + 1 < count) {
                    Instr *next = ir_get(c, i + 1);
                    if (next && next->op == OP_OVF_TRAP &&
                        next->temp_dest == (uint32_t)dest) {
                        next->op = OP_DEAD;
                    }
                }

                // Mark the result as constant for future folding only if uniquely defined
                if (dest >= 0 && zc_temp_is_user((uint32_t)dest) &&
                    dest < CONST_MAP_SIZE && g_def_count[dest] == 1) {
                    mark_constant(dest, result);
                }
            }
        }
    }
}
