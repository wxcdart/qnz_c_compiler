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
 * Optimization pass descriptor (Sprints 488 and 490).
 *
 * The catalog is validated when building a pipeline for a compilation:
 *  - must_precede: whole-run order. If both passes are selected, the
 *    named pass must come later. Its predecessor must be run-once if
 *    it is run-once, so a later round cannot undo the order.
 *  - before_in_round: NULL or a NULL-terminated list of passes that,
 *    when selected, must follow this pass in a shared fixpoint round.
 *    This does not require the predecessor to stop in later rounds.
 *  - run_once: runs only in round 1 of the fixpoint loop.
 *  - order_note: classification record (Sprint 530). Every built-in
 *    pass states either why its declared edges are load-bearing or
 *    why its position is order-insensitive (fixpoint reruns plus
 *    shape refusal); the unit test enforces a non-empty note so a
 *    new pass cannot join the catalog unclassified.
 * A dependency must name a catalog pass, even when its declaring pass
 * is filtered out by level, ISA or enablement. Order is checked only if
 * both passes are selected. A violation aborts the compilation.
 */
typedef struct OptPass {
    const char *name;
    void (*run)(OptContext *ctx);
    int enabled_by_default;
    int priority;  // Historical label; catalog position is run order
    OptLevel min_level;  // Minimum optimization level required
    OptLevel max_level;  // OPT_LEVEL_NONE (0) = no upper bound
    unsigned isa_mask;   // Bit (1u << ZeroCCISA) per ISA the pass runs on; 0 = every ISA
    int run_once;        // Run on fixpoint iteration 1 only
    const char *must_precede;  // Whole-run ordering contract, or NULL
    const char *const *before_in_round;  // Within-round ordering contracts, or NULL
    const char *order_note;  // Edge rationale or order-insensitive argument, or NULL (synthetic catalogs)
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
/** The built-in pass catalog and its length (Sprint 530: exposed so
 * tests can swap real declared pairs and audit classification). */
const OptPass *opt_pipeline_catalog(size_t *count);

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
/* Finalize proven 645 B loads after allocation, preserving plain fallback. */
void opt_finalize_x86_scaled_memory(ZeroCCCompiler *c);
void opt_finalize_x86_copy_load_store(ZeroCCCompiler *c);
void opt_finalize_x86_column_loads(ZeroCCCompiler *c);
void opt_finalize_x86_scaled_row_loads(ZeroCCCompiler *c);
/* Mark and finalize proven in-range x86-64 loop counters (Sprint 648). */
void opt_mark_x86_loop_counters(ZeroCCCompiler *c);
void opt_finalize_x86_loop_counters(ZeroCCCompiler *c);

/**
 * Get current optimization level
 */
OptLevel opt_get_level(void);

/**
 * Check if optimization is enabled
 */
int opt_is_enabled(OptLevel required_level);

#endif /* ZERO_CC_PARSER_OPT_PASS_H */
