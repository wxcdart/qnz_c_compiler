#ifndef ZERO_CC_PARSER_OPT_PASS_H
#define ZERO_CC_PARSER_OPT_PASS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct ZeroCCCompiler ZeroCCCompiler;

/**
 * Optimization levels
 */
typedef enum {
    OPT_LEVEL_NONE = 0,    // -O0: No optimizations
    OPT_LEVEL_O1 = 1,      // -O1: Constant folding, DCE
    OPT_LEVEL_O2 = 2,      // -O2: + CSE, algebraic simplification
    OPT_LEVEL_O3 = 3,      // -O3: + LICM, strength reduction
} OptLevel;

typedef struct OptContext {
    ZeroCCCompiler *c;        /* transitional compiler handle for passes reading tables */
    void *arena;              /* IRArena * (&c->ir.arena) */
    void *cfg;                /* ZeroCCCFG * (&c->ir.cfg) */
    int *next_temp_id;        /* &c->ir.next_temp_id */
    uint16_t *next_label;     /* &c->ir.next_label */
    OptLevel level;
    int target_isa;
    void *scratch;            /* pipeline-owned Arena * reset between passes */
} OptContext;

/**
 * Optimization pass descriptor (Sprint 488: ordering contracts).
 *
 * A pass may declare two contracts, both enforced when the pipeline is
 * built (opt_pipeline_build_from fails on a violation, so a bad ordering
 * is a build-time error, never a silent runtime reorder):
 *  - must_precede: names a pass that, when present in the same built
 *    pipeline, must come AFTER this pass in run order. Pins relative
 *    order; the catalog position alone no longer carries the guarantee.
 *  - run_once: the pass runs on the first fixpoint iteration only.
 *    Anything that must precede a run-once pass must be run-once too
 *    (checked at build), or it would re-run after the run-once pass's
 *    single execution and defeat the ordering across iterations.
 */
typedef struct OptPass {
    const char *name;
    void (*run)(OptContext *ctx);
    int enabled_by_default;
    int priority;  // Lower = run first
    OptLevel min_level;  // Minimum optimization level required
    OptLevel max_level;  // OPT_LEVEL_NONE (0) = no upper bound
    unsigned isa_mask;   // Bit (1u << ZeroCCISA) per ISA the pass runs on; 0 = every ISA
    int run_once;        // Run on fixpoint iteration 1 only
    const char *must_precede;  // Pass that must run later, or NULL
} OptPass;

/**
 * A pipeline: the catalog passes that run for one (level, ISA), in run order.
 * Strategy tables resolve it once per opt_run_passes call instead of testing
 * levels inside the loop.
 */
#define OPT_PIPELINE_MAX 64
typedef struct OptPipeline {
    const OptPass *passes[OPT_PIPELINE_MAX];
    size_t index[OPT_PIPELINE_MAX];  // position of each pass in the catalog
    size_t count;
} OptPipeline;

/** Build the pipeline for `level` and `isa` (a ZeroCCISA value) from a catalog.
 * Validates every declared ordering contract against the built pipeline;
 * returns 0 on success, -1 on a contract violation (reported to stderr). */
int opt_pipeline_build_from(const OptPass *catalog, size_t n, OptLevel level, int isa, OptPipeline *out);
/** Same, from the built-in pass catalog. */
int opt_pipeline_build(OptLevel level, int isa, OptPipeline *out);

/**
 * Initialize optimization system with given level
 */
void opt_init(OptLevel level);

/**
 * Run all enabled optimization passes
 */
void opt_run_passes_ctx(OptContext *ctx);
void opt_run_passes(ZeroCCCompiler *c);

/** Run one built pipeline to a fixpoint (at most 10 rounds), honoring
 * run_once contracts. Separated from opt_run_passes_ctx so tests can
 * drive a synthetic pipeline. */
void opt_run_pipeline_ctx(OptContext *ctx, const OptPipeline *pipe);

/**
 * Shutdown optimization system
 */
void opt_shutdown(void);

/**
 * Get current optimization level
 */
OptLevel opt_get_level(void);

/**
 * Check if optimization is enabled
 */
int opt_is_enabled(OptLevel required_level);

#endif /* ZERO_CC_PARSER_OPT_PASS_H */
