/* PASS: auto_vectorize   FILE: src/zero_cc/simd/vectorize/opt_vectorize.c
 * Loop auto-vectorizer: turns countable array loops (element-wise ops and
 * reductions) into SIMD loops with a scalar remainder loop. Runs at -O2/-O3 (Sprint 599; -O2 known trips need two vector widths).
 * REQUIRES:   a backend with 128-bit SIMD load, store and add hooks and a
 *             target with SIMD support; a countable loop of at most 2048
 *             instructions with matching element widths. Vector width comes
 *             from the target: AVX-512 16, SVE 16, RVV 4, AVX 8.
 * PRESERVES:  rewrites the IR in place; loops are transformed last to first so
 *             recorded indices stay valid; the remainder loop carries an
 *             OP_NOP marker (imm 0x5E5E) so it is not vectorized again.
 * REFUSES:    loops with calls, integer divide or modulo, mixed element
 *             widths, unsupported address stores, reductions with extra
 *             array stores or an unrecognized
 *             accumulator form, and loops too small to analyze. Runtime
 *             scalar splats (Sprints 1410/1429) cover integer and
 *             float/double scalars, mixed widths and reductions on
 *             fixed-width targets, pinned to 128 bits; double scalar
 *             in float lanes, in-body invariant arithmetic and
 *             fixed-width byte multiply refuse. Set
 *             ZC_VEC_DEBUG=1 to print the refusal reason per loop.
 * ASSUMES:    the loop's arrays do not overlap in a way that changes the
 *             element-wise result.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff,
 *             make test-verify-ir, NEON/SVE/RVV qemu gates, make test-avx512.
 */
#include "zero_cc/simd/vectorize/opt_vectorize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/opt_loop.h"
#include "zero_cc/opt/opt_constant_fold.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/simd/vectorize/vec_alias.h"
#include "zero_cc/opt/opt_alias.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/ir/ir_emit_ops.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/isa/isa_backend.h"
/**
 * Auto-vectorization pass implementation
 *
 * Transforms scalar loops into vectorized SIMD loops.
 *
 * Algorithm:
 * 1. Detect countable loops over arrays
 * 2. Check for vectorizable patterns (element-wise ops)
 * 3. Transform to vector operations with loop unrolling
 * 4. Generate tail loop for remainder iterations
 */

#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"
#include "zero_cc/isa/isa_backend_simd128.h"

/**
 * Get vector width for target ISA
 * x86-64 SSE2: 4x float32, 2x float64
 * AArch64 NEON: 4x float32, 2x float64
 * RISC-V RVV: 4x float32 (fixed for simplicity)
 */
int vectorization_get_width(int target_isa) {
    return (int)zero_cc_get_target_traits((ZeroCCISA)target_isa)->default_vec_width_f32;
}

/**
 * Initialize vectorization state
 */
void vectorization_init(VectorizationState *state, int target_isa) {
    memset(state, 0, sizeof(*state));
    state->loop_count = 0;
    state->capacity = MAX_VECTOR_LOOPS;
    state->vector_width = vectorization_get_width(target_isa);
    state->target_isa = target_isa;

    for (int i = 0; i < MAX_VECTOR_LOOPS; i++) {
        state->loops[i].is_vectorizable = false;
        state->loops[i].vector_width = state->vector_width;
        state->loops[i].loop_var_temp = -1;
        state->loops[i].array_base_temp = -1;
        state->loops[i].array_stride = 4;  /* float32 */
        state->loops[i].body_start_idx = -1;
        state->loops[i].body_end_idx = -1;
        state->loops[i].iter_count_temp = -1;
        state->loops[i].inc_instr_idx = -1;
        state->loops[i].inc_use_src2 = false;
        state->loops[i].is_aligned = false;
        state->loops[i].stride_bytes = 0;
        state->loops[i].needs_peel = false;
        state->loops[i].v_bound = 0;
        state->loops[i].test_instr_idx = -1;
        state->loops[i].cmp_instr_idx = -1;
        state->loops[i].bound_is_src2 = false;
        state->loops[i].is_scalable = false;
        state->loops[i].is_rvv = false;
        state->loops[i].is_sve = false;
        state->loops[i].bound_temp = TEMP_NONE;
        state->loops[i].bound_slot = 0x7fffffff;
        state->loops[i].counter_slot = 0x7fffffff;
        state->loops[i].has_strided_access = false;
        state->loops[i].has_mixed_width = false;
        state->loops[i].narrow_esz = 0;
        state->loops[i].known_trip = 0;
    }
}

/**
 * Free vectorization resources
 */
void vectorization_free(VectorizationState *state) {
    state->loop_count = 0;
}

/**
 * Main auto-vectorization pass
 */
void opt_auto_vectorize(ZeroCCCompiler *c) {
    if (!c || !BE(c) || !(BE(c)->simd128 && BE(c)->simd128->emit_vload) || !(BE(c)->simd128 && BE(c)->simd128->emit_vstore) ||
        !BE(c)->core.emit_vaddps || !zc_target_has_simd(c)) {
        return;
    }
    ZeroCCISA isa = c->regalloc.target_isa ? c->regalloc.target_isa : c->tgt.isa;
    /* The RV64 backend has vector emitters, but plain RV64GC has no V.
     * Keep the separately supported Zvfhmin opt-in for FP width mixes. */
    if (isa == ISA_RISCV64 && !c->tgt.has_rvv && !c->tgt.has_zvfhmin) {
        return;
    }

    VectorizationStateFull state = {0};
    vectorization_init((VectorizationState *)&state, (int)isa);
    state.comp = c;
    if (c->tgt.has_avx512f && isa == ISA_X86_64) {
        state.vector_width = 16;
        for (int i = 0; i < MAX_VECTOR_LOOPS; i++) {
            state.loops[i].vector_width = 16;
        }
    } else if (c->tgt.has_sve && isa == ISA_AARCH64) {
        state.vector_width = 16;
        for (int i = 0; i < MAX_VECTOR_LOOPS; i++) {
            state.loops[i].vector_width = 16;
        }
    } else if (c->tgt.has_rvv && (isa == ISA_RISCV64 || isa == ISA_RISCV32)) {
        state.vector_width = 4;
        for (int i = 0; i < MAX_VECTOR_LOOPS; i++) {
            state.loops[i].vector_width = 4;
        }
    } else if (c->tgt.has_avx && isa == ISA_X86_64) {
        state.vector_width = 8;
        for (int i = 0; i < MAX_VECTOR_LOOPS; i++) {
            state.loops[i].vector_width = 8;
        }
    }

    /* Analyze loops for vectorization opportunities */
    vectorization_analyze_full(&state);

    if (state.loop_count == 0) {
        return;
    }

    /* Sort loops by ascending body_start_idx and transform in reverse order
     * so inserting a constant step inside a later loop never invalidates an
     * earlier loop's recorded instruction indices. */
    for (int i = 0; i < state.loop_count; i++) {
        for (int j = i + 1; j < state.loop_count; j++) {
            if (state.loops[j].body_start_idx < state.loops[i].body_start_idx) {
                VectorizationInfo tmp = state.loops[i];
                state.loops[i] = state.loops[j];
                state.loops[j] = tmp;
            }
        }
    }

    int transformed = 0;
    for (int i = state.loop_count - 1; i >= 0; i--) {
        if (vectorization_transform(c, (VectorizationState *)&state, i)) {
            transformed++;
        }
    }

    (void)transformed;
}
