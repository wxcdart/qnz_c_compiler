/* PASS: pass driver (not a transform)   FILE: src/zero_cc/opt/opt_pass.c
 * Owns the optimization level and the ordered pass table g_opt_passes, and
 * runs the table to a fixpoint (at most 10 rounds, stops when no pass changes
 * the instruction count).
 * REQUIRES:   opt_init(level) called; a pass runs only when its min_level is
 *             enabled and its name is not listed in ZC_OPT_SKIP.
 * PRESERVES:  after every pass it bumps c->ir.cfg_version so cached CFGs are
 *             rebuilt; with -fverify-ir it runs ir_verify after lowering and
 *             after each pass; with profiling on it records per-pass time.
 * REFUSES:    invalid pipelines; each transform has additional guards.
 * STRATEGY:   the table is a catalog; opt_pipeline_build resolves the passes
 *             for one (level, ISA) in table order (isa_mask 0 = every ISA)
 *             and validates the declared ordering contracts (Sprints 488/490).
 * ASSUMES:    table order is run order, but the load-bearing orderings are
 *             declared as within-round or whole-run contracts. A broken
 *             contract aborts the user's compile when it builds the pipeline.
 *             CI also validates the catalog in unit tests. Fixpoint is judged by
 *             instruction count only, so a pass that rewrites in place
 *             without changing the count does not trigger another round.
 *             run_once passes (the -O2/-O3 vectorizers and promote_locals_late)
 *             run on iteration 1 only, so a second fixpoint round can never
 *             re-run the vectorizers on already-promoted IR (the M1 class).
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff,
 *             make test-verify-ir.
 */
#include "zero_cc/opt/opt_pass.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc/common/arena.h"
#include "zero_cc/opt/opt_constant_fold.h"
#include "zero_cc/opt/opt_peephole.h"
#include "zero_cc/opt/opt_dce.h"
#include "zero_cc/opt/opt_dse.h"
#include "zero_cc/opt/opt_adce.h"
#include "zero_cc/opt/opt_cse.h"
#include "zero_cc/opt/opt_mem2reg.h"
#include "zero_cc/opt/opt_promote_locals.h"
#include "zero_cc/opt/opt_mem2reg_join.h"
#include "zero_cc/opt/opt_loop.h"
#include "zero_cc/opt/opt_loop_fusion.h"
#include "zero_cc/opt/opt_loop_collapse.h"
#include "zero_cc/opt/opt_loop_unswitch.h"
#include "zero_cc/opt/opt_loop_idiom.h"
#include "zero_cc/opt/opt_loop_delete.h"
#include "zero_cc/opt/opt_escape.h"
#include "zero_cc/opt/opt_ivsr.h"
#include "zero_cc/opt/opt_sccp.h"
#include "zero_cc/opt/opt_loop_unroll.h"
#include "zero_cc/simd/vectorize/opt_vectorize.h"
#include "zero_cc/simd/slp/opt_slp.h"
#include "zero_cc/opt/opt_gvn.h"
#include "zero_cc/opt/opt_branchless.h"
#include "zero_cc/opt/opt_copy_prop.h"
#include "zero_cc/opt/opt_extend.h"
#include "zero_cc/opt/opt_row_base.h"
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"

static OptLevel g_opt_level = OPT_LEVEL_NONE;

static void opt_pass_constant_fold(OptContext *ctx);
static void opt_pass_peephole(OptContext *ctx);
static void opt_pass_flag_dce(OptContext *ctx);
static void opt_pass_dce(OptContext *ctx);
static void opt_pass_mem2reg(OptContext *ctx);
static void opt_pass_promote_locals(OptContext *ctx);
static void opt_pass_promote_locals_late(OptContext *ctx);
static void opt_pass_dse(OptContext *ctx);
static void opt_pass_escape(OptContext *ctx);
static void opt_pass_copy_prop(OptContext *ctx);
static void opt_pass_cse(OptContext *ctx);
static void opt_pass_gvn(OptContext *ctx);
static void opt_pass_adce(OptContext *ctx);
static void opt_pass_extend_elide(OptContext *ctx);
static void opt_pass_sccp(OptContext *ctx);
static void opt_pass_licm(OptContext *ctx);
static void opt_pass_loop_unswitch(OptContext *ctx);
static void opt_pass_loop_idiom(OptContext *ctx);
static void opt_pass_loop_delete(OptContext *ctx);
static void opt_pass_branchless(OptContext *ctx);
static void opt_pass_strength_reduction(OptContext *ctx);
static void opt_pass_branch_simplify(OptContext *ctx);
static void opt_pass_loop_peel(OptContext *ctx);
static void opt_pass_loop_fusion(OptContext *ctx);
static void opt_pass_loop_collapse(OptContext *ctx);
static void opt_pass_loop_unroll(OptContext *ctx);
static void opt_pass_auto_vectorize(OptContext *ctx);
static void opt_pass_slp_vectorize(OptContext *ctx);

// Enable passes: constant folding -> flag DCE -> DCE -> mem2reg -> CSE -> GVN -> LICM -> strength reduction -> branch simplify -> loop unroll -> auto-vectorize -> slp-vectorize
// Note: mem2reg now enabled with safe VLA handling
/* Pass bisect: ZC_OPT_SKIP=name[,name...] disables the named passes so a
 * miscompile can be pinned to one pass (see docs/coding_style.md). Debug
 * aid only; unset by default. */
static int opt_pass_skipped(const char *name) {
    const char *env = getenv("ZC_OPT_SKIP");
    if (!env || !*env) return 0;
    static int warned;
    if (!warned) {
        warned = 1;
        fprintf(stderr, "zerocc: warning: ZC_OPT_SKIP=%s is set; named optimization passes are disabled\n", env);
    }
    size_t n = strlen(name);
    for (const char *p = env; *p;) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len == n && strncmp(p, name, n) == 0) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

/* Sprint 530 (M3): within-round producer/consumer edges. Each source
 * pass creates or canonicalizes the IR shape its target consumes in
 * the same round; swapping the pair loses the transform for that
 * round (and, for run-once targets, for the whole compilation).
 * The per-pass order_note in the catalog records the rationale, or
 * the order-insensitive argument where no edge is declared. */
static const char *const promote_locals_before[] = { "mem2reg", NULL };
static const char *const constant_fold_before[] = { "escape", NULL };
static const char *const peephole_before[] = { "flag_dce", NULL };
static const char *const flag_dce_before[] = { "dce", NULL };
static const char *const copy_prop_before[] = { "branchless", NULL };
static const char *const sccp_before[] = { "adce", NULL };
static const char *const gvn_before[] = { "adce", NULL };
static const char *const licm_before[] = { "loop_unswitch", NULL };
static const char *const loop_idiom_before[] = { "auto_vectorize", NULL };
static const char *const loop_delete_before[] = { "auto_vectorize", NULL };
static const char *const branch_simplify_before[] = { "loop_peel", NULL };
static const char *const loop_peel_before[] = { "loop_fusion", NULL };
static const char *const loop_fusion_before[] = { "loop_collapse", NULL };
static const char *const loop_collapse_before[] = { "auto_vectorize", NULL };
static const char *const auto_vectorize_before[] = { "slp_vectorize", "loop_unroll", NULL };
static const char *const slp_vectorize_before[] = { "loop_unroll", NULL };
static const char *const promote_locals_late_before[] = { "loop_unroll", NULL };

static const OptPass g_opt_passes[] = {
    /* name, run, enabled, priority, min_level, max_level, isa_mask,
     * run_once, must_precede, before_in_round, order_note */
    { "promote_locals", opt_pass_promote_locals, 1, 5, OPT_LEVEL_O1, OPT_LEVEL_O1, 0, 0, NULL, promote_locals_before,
      "declared: whole-function promotion first; mem2reg then handles the slots it refused" },
    { "constant_fold", opt_pass_constant_fold, 1, 10, OPT_LEVEL_O1, 0, 0, 0, NULL, constant_fold_before,
      "declared: folded MOV_IMM sizes are what escape traces for malloc(constant)" },
    { "peephole", opt_pass_peephole, 1, 15, OPT_LEVEL_O1, 0, 0, 0, NULL, peephole_before,
      "declared: peephole rewrites orphan CMPs that flag_dce then deletes" },
    { "flag_dce", opt_pass_flag_dce, 1, 20, OPT_LEVEL_O1, 0, 0, 0, NULL, flag_dce_before,
      "declared: flag cleanup precedes general DCE in the same round (Sprint 490)" },
    { "dce", opt_pass_dce, 1, 30, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL,
      "insensitive: cleanup consumer; fixpoint reruns collect dead code from any producer" },
    { "copy_prop", opt_pass_copy_prop, 1, 35, OPT_LEVEL_O1, 0, 0, 0, NULL, copy_prop_before,
      "declared: branchless arm shapes 2b/3b only appear after copy_prop" },
    { "mem2reg", opt_pass_mem2reg, 1, 40, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL,
      "insensitive: refuses non-slot shapes; reruns pick up slots other passes expose" },
    { "dse", opt_pass_dse, 1, 42, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL,
      "insensitive: whitelisted-slot liveness only; shape refusal plus fixpoint reruns" },
    { "escape", opt_pass_escape, 1, 43, OPT_LEVEL_O2, 0, 0, 0, NULL, NULL,
      "insensitive: refuses untraceable sizes/escaping pointers; reruns after later folds" },
    { "cse", opt_pass_cse, 1, 45, OPT_LEVEL_O2, 0, 0, 0, NULL, NULL,
      "insensitive: block-local value table; duplicates become copies cleaned in later rounds" },
    { "sccp", opt_pass_sccp, 1, 48, OPT_LEVEL_O2, 0, 0, 0, NULL, sccp_before,
      "declared: constant branches become JMP/NOP, adce removes the dead side same round" },
    { "gvn", opt_pass_gvn, 1, 50, OPT_LEVEL_O2, 0, 0, 0, NULL, gvn_before,
      "declared: numbered duplicates become copies; adce deletes the dead originals same round" },
    { "adce", opt_pass_adce, 1, 52, OPT_LEVEL_O2, 0, 0, 0, NULL, NULL,
      "insensitive: cleanup consumer; fixpoint reruns collect dead code from any producer" },
    { "licm", opt_pass_licm, 1, 55, OPT_LEVEL_O2, 0, 0, 0, NULL, licm_before,
      "declared: hoisted invariants expose the invariant branch loop_unswitch clones on" },
    { "loop_unswitch", opt_pass_loop_unswitch, 1, 56, OPT_LEVEL_O3, 0, 0, 0, NULL, NULL,
      "insensitive: marker prevents re-unswitching; refuses non-invariant branches" },
    { "loop_idiom", opt_pass_loop_idiom, 1, 57, OPT_LEVEL_O2, 0, 0, 0, NULL, loop_idiom_before,
      "declared: proven fill/copy loops become string ops before the vectorizer rewrites them" },
    { "loop_delete", opt_pass_loop_delete, 1, 59, OPT_LEVEL_O3, 0, 0, 0, NULL, loop_delete_before,
      "declared: dead pure loops are deleted before the vectorizer spends work on them" },
    { "extend_elide", opt_pass_extend_elide, 1, 53, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL,
      "insensitive: dataflow proof is sound at any position; fixpoint reruns collect extends later passes expose, and NOPed extends need no cleanup round" },
    { "branchless", opt_pass_branchless, 1, 58, OPT_LEVEL_O3, 0, 0, 0, NULL, NULL,
      "insensitive: refuses non-ternary shapes; copy_prop edge above feeds it" },
    { "strength_reduction", opt_pass_strength_reduction, 1, 60, OPT_LEVEL_O3, 0, 0, 0, NULL, NULL,
      "insensitive: ivsr refuses unrecognized counters; fixpoint reruns" },
    { "branch_simplify", opt_pass_branch_simplify, 1, 65, OPT_LEVEL_O3, 0, 0, 0, NULL, branch_simplify_before,
      "declared: jump-to-next-label removal canonicalizes the header loop_peel matches" },
    { "loop_peel", opt_pass_loop_peel, 1, 66, OPT_LEVEL_O3, 0, 0, 0, NULL, loop_peel_before,
      "declared: first iteration peeled before fusion pairs the remainder loops" },
    { "loop_fusion", opt_pass_loop_fusion, 1, 67, OPT_LEVEL_O3, 0, 0, 0, NULL, loop_fusion_before,
      "declared: fusion precedes collapse (Sprint 490)" },
    { "loop_collapse", opt_pass_loop_collapse, 1, 67, OPT_LEVEL_O2, 0, 0, 0, NULL, loop_collapse_before,
      "declared: collapse precedes auto-vectorization (Sprint 490)" },
    /* Sprint 488/599 ordering contracts: the -O2/-O3 vectorizers must see the
     * unpromoted IR shape (Sprint 469), so they must precede
     * promote_locals_late, and all three are run_once so a second fixpoint
     * round can never re-run a vectorizer on already-promoted IR. */
    { "auto_vectorize", opt_pass_auto_vectorize, 1, 68, OPT_LEVEL_O2, 0, 0, 1, "promote_locals_late", auto_vectorize_before,
      "declared: run-once, must precede promote_locals_late (Sprint 488) and slp/unroll" },
    { "slp_vectorize", opt_pass_slp_vectorize, 1, 69, OPT_LEVEL_O2, 0, 0, 1, "promote_locals_late", slp_vectorize_before,
      "declared: run-once, must precede promote_locals_late (Sprint 488) and unroll" },
    { "promote_locals_late", opt_pass_promote_locals_late, 1, 69, OPT_LEVEL_O2, 0, 0, 1, NULL, promote_locals_late_before,
      "declared: promoted counter temp is the shape loop_unroll unrolls in the same round" },
    { "loop_unroll", opt_pass_loop_unroll, 1, 70, OPT_LEVEL_O3, 0, 0, 0, NULL, NULL,
      "insensitive: last in round; cleanup reruns next fixpoint round, predecessors run-once" },
};

#define OPT_PASS_COUNT (sizeof(g_opt_passes) / sizeof(g_opt_passes[0]))

/* Every edge must name a catalog entry. Position and run-once closure
 * only apply when both ends are selected. pos == out->count means the
 * declaring pass is filtered out. */
static int opt_pipeline_check_edge(const OptPass *catalog, size_t n, const OptPipeline *out,
                                   const OptPass *pass, size_t pos, const char *target, int whole_run) {
    for (size_t k = 0; pos < out->count && k < out->count; k++) {
        const OptPass *later = out->passes[k];
        if (strcmp(later->name, target) != 0) continue;
        if (k <= pos) {
            fprintf(stderr, "zerocc: opt pipeline contract violation: pass '%s' must run before '%s'%s\n",
                    pass->name, target, whole_run ? "" : " in the same round");
            return -1;
        }
        if (whole_run && later->run_once && !pass->run_once) {
            fprintf(stderr,
                    "zerocc: opt pipeline contract violation: pass '%s' must run before run-once"
                    " pass '%s', so it must be run-once too\n", pass->name, target);
            return -1;
        }
        return 0;
    }
    /* One or both ends are filtered out, or the target name is unknown. */
    for (size_t k = 0; k < n; k++)
        if (strcmp(catalog[k].name, target) == 0) return 0;
    fprintf(stderr, "zerocc: opt pipeline contract violation: pass '%s' names unknown pass '%s'\n",
            pass->name, target);
    return -1;
}

int opt_pipeline_build_from(const OptPass *catalog, size_t n, OptLevel level, int isa, OptPipeline *out) {
    out->count = 0;
    /* Sprint 530: duplicate names make edge lookup ambiguous (first
     * match wins), so reject them whether or not both are selected. */
    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (strcmp(catalog[i].name, catalog[j].name) == 0) {
                fprintf(stderr, "zerocc: opt pipeline contract violation: duplicate pass name '%s'\n",
                        catalog[i].name);
                return -1;
            }
    for (size_t i = 0; i < n; i++) {
        const OptPass *pass = &catalog[i];
        if (!pass->enabled_by_default) continue;
        if (level < pass->min_level) continue;
        if (pass->max_level != OPT_LEVEL_NONE && level > pass->max_level) continue;
        if (pass->isa_mask && !(pass->isa_mask & (1u << isa))) continue;
        if (out->count == OPT_PIPELINE_MAX) {
            fprintf(stderr, "zerocc: opt pipeline capacity exceeded at pass '%s'\n", pass->name);
            return -1;
        }
        out->passes[out->count] = pass;
        out->index[out->count++] = i;
    }
    size_t selected = 0;
    for (size_t i = 0; i < n; i++) {
        const OptPass *pass = &catalog[i];
        size_t pos = out->count;
        if (selected < out->count && out->index[selected] == i) pos = selected++;
        if (pass->must_precede &&
            opt_pipeline_check_edge(catalog, n, out, pass, pos, pass->must_precede, 1) != 0) return -1;
        for (const char *const *p = pass->before_in_round; p && *p; p++)
            if (opt_pipeline_check_edge(catalog, n, out, pass, pos, *p, 0) != 0) return -1;
    }
    return 0;
}

int opt_pipeline_build(OptLevel level, int isa, OptPipeline *out) {
    return opt_pipeline_build_from(g_opt_passes, OPT_PASS_COUNT, level, isa, out);
}

const OptPass *opt_pipeline_catalog(size_t *count) {
    if (count) *count = OPT_PASS_COUNT;
    return g_opt_passes;
}

void opt_init(OptLevel level) { g_opt_level = level; }

void opt_run_pipeline_ctx(OptContext *ctx, const OptPipeline *pipe) {
    ZeroCCCompiler *c = ctx->c;
    int changed = 1;
    int iteration = 0;
    const int max_iterations = 10;

    if (ir_verify_enabled()) ir_verify(c, "lowering");
    /* Profile: record initial instruction count */
    opt_profile_set_instructions_before((size_t)ir_get_count(c));

    while (changed && iteration < max_iterations) {
        changed = 0;
        iteration++;

        /* Profile: count optimization iterations */
        opt_profile_count_iteration();

        for (size_t k = 0; k < pipe->count; k++) {
            const OptPass *pass = pipe->passes[k];
            const size_t i = pipe->index[k];
            if (opt_pass_skipped(pass->name)) continue;
            /* Sprint 488: run-once passes run on the first iteration only,
             * so a later round can never re-run them on IR a run-once
             * successor already rewrote (the M1 class). */
            if (iteration > 1 && pass->run_once) continue;

            if (ctx->scratch) arena_reset((Arena *)ctx->scratch);
            int before_count = (int)ir_get_count(c);
            /* Per-pass wall time (Sprint 35 Phase 4): only when profiling
             * is enabled (--profile-opts). */
            struct timespec t0, t1;
            if (opt_profile_is_enabled()) clock_gettime(CLOCK_MONOTONIC, &t0);
            pass->run(ctx);
            if (opt_profile_is_enabled()) {
                clock_gettime(CLOCK_MONOTONIC, &t1);
                opt_profile_time_pass(i, pass->name,
                    (double)(t1.tv_sec - t0.tv_sec) * 1e3 +
                    (double)(t1.tv_nsec - t0.tv_nsec) * 1e-6);
            }
            if (ir_verify_enabled()) ir_verify(c, pass->name);
            int after_count = (int)ir_get_count(c);

            /* The pass may have rewritten the IR in place (DCE compaction,
             * mem2reg forwarding, LICM rebuild): invalidate the cached CFG
             * (Sprint 35 Phase 2). */
            c->ir.cfg_version++;

            if (before_count != after_count) {
                changed = 1;
            }
        }
    }

    /* Profile: record final instruction count */
    opt_profile_set_instructions_after((size_t)ir_get_count(c));
}

void opt_run_passes_ctx(OptContext *ctx) {
    OptPipeline pipe;
    /* A catalog violation aborts this compilation before any pass runs.
     * The unit test catches these errors while testing the compiler. */
    if (opt_pipeline_build(ctx->level, ctx->target_isa, &pipe) != 0) {
        fprintf(stderr, "zerocc: refusing to run a pipeline whose ordering contracts do not hold\n");
        exit(70);
    }
    opt_run_pipeline_ctx(ctx, &pipe);
}

void opt_run_passes(ZeroCCCompiler *c) {
    Arena *scratch = arena_create(64 * 1024);
    OptContext ctx = {
        .c = c,
        .arena = &c->ir.arena,
        .cfg = &c->ir.cfg,
        .next_temp_id = &c->ir.next_temp_id,
        .next_label = &c->ir.next_label,
        .level = g_opt_level,
        .target_isa = c->tgt.isa_backend ? (int)c->tgt.isa_backend->isa : 0,
        .scratch = scratch
    };
    opt_run_passes_ctx(&ctx);
    if (ctx.level >= OPT_LEVEL_O2 && !opt_pass_skipped("row_base")) {
        opt_hoist_static_row_base(c);
        if (ir_verify_enabled()) ir_verify(c, "row_base");
    }
    if (ctx.level >= OPT_LEVEL_O2 && !opt_pass_skipped("loop_counter")) {
        opt_mark_x86_loop_counters(c);
        if (ir_verify_enabled()) ir_verify(c, "loop_counter");
    }
    if (scratch) arena_destroy(scratch);
}
void opt_shutdown(void) { g_opt_level = OPT_LEVEL_NONE; }
OptLevel opt_get_level(void) { return g_opt_level; }
int opt_is_enabled(OptLevel required_level) { return g_opt_level >= required_level; }

static void opt_pass_constant_fold(OptContext *ctx) { opt_fold_constants(ctx->c); }
static void opt_pass_peephole(OptContext *ctx) { opt_peephole_simplify(ctx->c); }
static void opt_pass_flag_dce(OptContext *ctx) { opt_flag_dce(ctx->c); }
static void opt_pass_dce(OptContext *ctx) { opt_eliminate_dead_code(ctx->c); }
static void opt_pass_copy_prop(OptContext *ctx) { opt_copy_propagate(ctx->c); }
static void opt_pass_mem2reg(OptContext *ctx) {
    opt_promote_mem2reg(ctx->c);
    opt_promote_mem2reg_join(ctx->c);
}
/* Sprint 469/599: at -O2/-O3 promote_locals runs after the vectorizers
 * instead (promote_locals_late): auto_vectorize's analysis keys the loop
 * counter on its stack-slot load/store shape, which promotion rewrites to
 * register moves. Keeping the unpromoted IR shape into the vectorizer
 * preserves SVE/RVV/AVX vectorization; scalar passes after it see
 * registers. Sprint 488 makes the exclusion declarative: promote_locals
 * carries max_level=O1, so the pipeline builder (not a runtime level
 * check here) keeps it out of the -O2/-O3 pipelines. */
static void opt_pass_promote_locals(OptContext *ctx) {
    opt_promote_locals(ctx->c);
}
static void opt_pass_promote_locals_late(OptContext *ctx) {
    opt_promote_locals(ctx->c);
    opt_promote_fp_accumulator(ctx->c);
}
static void opt_pass_dse(OptContext *ctx) { opt_dse(ctx->c); }
static void opt_pass_escape(OptContext *ctx) { opt_escape(ctx->c); }
static void opt_pass_cse(OptContext *ctx) { opt_eliminate_cse(ctx->c); }
static void opt_pass_gvn(OptContext *ctx) { opt_eliminate_gvn(ctx->c); }
static void opt_pass_adce(OptContext *ctx) { opt_adce(ctx->c); }
static void opt_pass_extend_elide(OptContext *ctx) { opt_extend_elide(ctx->c); }
static void opt_pass_sccp(OptContext *ctx) { opt_sccp(ctx->c); }
static void opt_pass_licm(OptContext *ctx) { opt_licm(ctx->c); }
static void opt_pass_loop_unswitch(OptContext *ctx) { opt_loop_unswitch(ctx->c); }
static void opt_pass_loop_idiom(OptContext *ctx) { opt_loop_idiom(ctx->c); }
static void opt_pass_loop_delete(OptContext *ctx) { opt_loop_delete(ctx->c); }
static void opt_pass_branchless(OptContext *ctx) { opt_branchless_select(ctx->c); }
static void opt_pass_strength_reduction(OptContext *ctx) {
    opt_strength_reduction(ctx->c);
    opt_ivsr(ctx->c);
}
static void opt_pass_branch_simplify(OptContext *ctx) { opt_branch_simplify(ctx->c); }
static void opt_pass_loop_peel(OptContext *ctx) { opt_loop_peel(ctx->c); }
static void opt_pass_loop_fusion(OptContext *ctx) { opt_loop_fusion(ctx->c); }
static void opt_pass_loop_collapse(OptContext *ctx) { opt_loop_collapse(ctx->c); }
static void opt_pass_loop_unroll(OptContext *ctx) { opt_loop_unroll(ctx->c); }
static void opt_pass_auto_vectorize(OptContext *ctx) { opt_auto_vectorize(ctx->c); }
static void opt_pass_slp_vectorize(OptContext *ctx) { opt_slp_vectorize(ctx->c); }
