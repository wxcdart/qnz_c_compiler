#ifndef OPT_VECTORIZE_H
#define OPT_VECTORIZE_H

#include <stdint.h>
#include <stdbool.h>

typedef struct ZeroCCCompiler ZeroCCCompiler;

/**
 * Auto-vectorization pass
 *
 * Transforms scalar loops into vectorized loops using SIMD instructions.
 *
 * Supported patterns:
 * - Array element-wise operations (add, sub, mul)
 * - Countable loops with stride-1 accesses
 * - Simple reduction operations
 *
 * Vector widths:
 * - x86-64 SSE2: 4x float32, 2x float64
 * - AArch64 NEON: 4x float32, 2x float64
 * - RISC-V RVV: configurable (default 4x float32)
 */

#define VEC_MAX_ALIAS_GUARDS 4

typedef struct {
    int load_kind, store_kind;   /* VecBaseId kind: 0 = pre-loop temp, 3 = stack slot */
    int64_t load_id, store_id;   /* temp id (kind 0) or slot offset (kind 3) */
    int64_t load_off, store_off; /* constant byte offset in base */
    int load_esz, store_esz;     /* access element sizes in bytes */
    bool full_overlap;           /* true: full interval overlap check (mixed, store-before-load, store-store) */
} VecAliasGuardPair;

/**
 * Vectorization info for a loop
 */
typedef struct {
    bool is_vectorizable;      /* Can this loop be vectorized? */
    int vector_width;          /* Number of elements per vector (4 for float32) */
    int loop_var_temp;         /* Loop variable temporary */
    int array_base_temp;       /* Base address of array */
    int array_stride;          /* Element stride (typically 4 for float32) */
    int body_start_idx;        /* Start of loop body */
    int body_end_idx;          /* End of loop body */
    int iter_count_temp;       /* Temporary for iteration count */
    bool is_double;            /* 64-bit double precision floating point */
    bool is_int32;             /* 32-bit packed integer */
    bool is_int16;             /* 16-bit packed integer (Sprint 220) */
    bool is_int8;              /* 8-bit packed integer (Sprint 220) */
    int elem_size;             /* Element size in bytes (1, 2, 4, 8) */
    int inc_instr_idx;         /* Instruction index of loop counter increment */
    bool inc_use_src2;         /* True if OP_ADD counter is in temp_src2 */
    bool is_aligned;           /* True if all stack array bases are 16-byte aligned */
    int stride_bytes;          /* Detected access stride in bytes (elem_size for unit stride) */
    bool needs_peel;           /* True if loop trip count requires remainder peel */
    int64_t v_bound;           /* Upper bound for vectorized loop */
    bool rt_bound;             /* Runtime (non-constant) bound with scalar remainder */
    uint32_t rt_bound_temp;    /* Temp holding the invariant runtime bound n */
    int rt_width;              /* Vector width used for the runtime bound mask */
    int64_t rt_init;           /* Constant counter initial value (Sprint 597) */
    bool rt_le;                /* Runtime test is counter <= bound, not counter < bound */
    bool rt_rotated;           /* Sprint 1410: runtime test is the conditional backedge (guard + do-while) */
    int test_instr_idx;        /* Index of loop exit test JE */
    int cmp_instr_idx;         /* Index of loop exit CMP */
    bool bound_is_src2;        /* True if bound is cmp operand temp_src2 */
    bool bound_inclusive;      /* Scalable test is counter <= bound (Sprint 1208) */
    bool is_scalable;          /* True if scalable loop (RVV vsetvli or SVE whilelt) */
    bool is_rvv;               /* True if RVV scalable loop */
    bool is_sve;               /* True if SVE scalable loop */
    uint32_t bound_temp;       /* Temporary holding upper bound n */
    int32_t bound_slot;        /* Stack slot holding upper bound n, or 0x7fffffff */
    int32_t counter_slot;      /* Stack slot holding counter i, or 0x7fffffff */
    /* Advanced SIMD Vector Reductions (Sprint 210) */
    bool is_reduction;         /* True if this loop is a reduction loop */
    int reduction_op;          /* Reduction operation (OP_ADD, OP_FADD, OP_MIN, OP_MAX) */
    int32_t reduction_slot;    /* Stack slot holding accumulator, or 0x7fffffff */
    uint32_t reduction_temp;   /* Temporary holding accumulator, or TEMP_NONE */
    int red_load_idx;          /* Index of accumulator load instruction */
    int red_store_idx;         /* Index of accumulator store instruction */
    int red_arith_idx;         /* Index of accumulator arithmetic instruction */
    bool is_reduction_fp;      /* True if floating point reduction */
    /* Strided & Non-Unit Stride Auto-Vectorization */
    bool has_strided_access;   /* True if loop contains non-unit stride memory accesses */
    /* Indexed Gather / Scatter Auto-Vectorization */
    bool has_indexed_access;   /* True if loop contains indirect array accesses (gather/scatter) */
    /* Conditional Vectorization (Predication / Blend) (Sprint 219) */
    bool has_cond_select;      /* True if loop contains conditional diamonds for SIMD blend */
    bool is_avx512bw_ubmax;    /* Sprint 708: AVX-512BW unsigned-byte max (vpmaxub) */
    bool has_mixed_width;      /* Sprint 619: narrow (8/16-bit) accesses with 32-bit compute */
    int narrow_esz;            /* Sprint 619: narrow element size when has_mixed_width */
    bool has_general_divmod;   /* Sprint 657: magic-division div/mod, pinned to 128 bits */
    bool has_runtime_splat;    /* Sprint 1410: invariant runtime scalar splat, pinned to 128 bits */
    bool alias_guard;          /* Sprint 1410/1491: runtime overlap guard to scalar clone */
    int alias_guard_count;     /* number of runtime-guarded pointer pairs */
    VecAliasGuardPair alias_guards[VEC_MAX_ALIAS_GUARDS];
    int cond_diamond_count;    /* Number of detected conditional diamonds */
    int64_t known_trip;        /* Sprint 624: constant trip count, 0 if runtime */
} VectorizationInfo;

/* SVE cost model: the vector length is unknown at compile time but at least 128 bits, so a
 * loop of at most one 128-bit vector (16 / esz elements) never runs a second predicated
 * iteration at any length. WHILELT, CNT and the predicated body then only add overhead. */
static inline bool zc_sve_short_trip(bool is_sve, int64_t trip, int esz) { return is_sve && trip <= 16 / esz; }

/* Sprint 599 -O2 cost guard: a known-trip loop must fill at least two
 * vector iterations before the vector loop setup (and any scalar peel)
 * is worthwhile at the cheap cost level. -O3 keeps the one-vector
 * threshold. Runtime trips are not guarded here: the transform already
 * falls back to the scalar clone below one whole vector chunk. */
static inline bool zc_vec_cheap_trip_ok(bool cheap, int64_t trip, int width) {
    return !cheap || trip >= 2 * (int64_t)width;
}
static inline bool zc_scalable_cheap_trip_ok(bool cheap, int64_t trip, int esz) {
    return !cheap || trip > 32 / esz;
}

/* Sprint 624 cross-ISA cost model: minimum whole emitted-width iterations
 * for a known-trip loop, by expense class. The early cheap guard keys on
 * the provisional (possibly AVX-widened) width, but reduction/strided/
 * indexed/cond/mixed loops emit at 128 bits, so the deciding check runs
 * late against the emitted width. Gather/indexed lane assembly showed no
 * win at 8 widths on x86-64 (bench624: gather32 vector ~= scalar) and is
 * worse on NEON lane inserts; reduction exit (hadd + setup) showed no
 * win at 4 widths; mixed-width lane widen/narrow costs per iteration.
 * Plain and strided loops win big even at 2 widths (stride8 8x). */
static inline int zc_vec_min_iters(bool cheap, bool indexed, bool reduction,
                                   bool mixed, bool cond) {
    if (indexed) return 16;
    if (reduction) return cheap ? 8 : 4;
    if (mixed) return cheap ? 4 : 2;
    if (cond) return cheap ? 2 : 1;
    return cheap ? 2 : 1;
}

/* Instructions inserted ahead of a loop body also move the recorded reduction indices. */
static inline void zc_vec_shift_red(VectorizationInfo *v, int from, int n) {
    if (v->red_load_idx >= from) v->red_load_idx += n;
    if (v->red_store_idx >= from) v->red_store_idx += n;
    if (v->red_arith_idx >= from) v->red_arith_idx += n;
}

#define MAX_VECTOR_LOOPS 64

/**
 * Vectorization analysis state
 */
typedef struct {
    VectorizationInfo loops[MAX_VECTOR_LOOPS];
    int loop_count;
    int capacity;
    int vector_width;          /* Target vector width */
    int target_isa;
} VectorizationState;

/**
 * Initialize vectorization state
 */
void vectorization_init(VectorizationState *state, int target_isa);

/**
 * Free vectorization resources
 */
void vectorization_free(VectorizationState *state);

/**
 * Analyze loops for vectorization opportunities
 */
void vectorization_analyze(VectorizationState *state);

/**
 * Transform scalar loop to vectorized loop
 * Returns true if transformation was successful
 */
bool vectorization_transform(ZeroCCCompiler *c, VectorizationState *state, int loop_idx);

/**
 * Public API: run auto-vectorization pass
 */
void opt_auto_vectorize(ZeroCCCompiler *c);

/**
 * Get vector width for target ISA
 */
int vectorization_get_width(int target_isa);

#endif /* OPT_VECTORIZE_H */
