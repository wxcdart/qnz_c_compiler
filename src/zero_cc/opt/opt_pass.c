/* PASS: pass driver (not a transform)   FILE: src/zero_cc/opt/opt_pass.c
 * Owns the optimization level and the ordered pass table g_opt_passes, and
 * runs the table to a fixpoint (at most 10 rounds, stops when no pass changes
 * the instruction count).
 * REQUIRES:   opt_init(level) called; a pass runs only when its min_level is
 *             enabled and its name is not listed in ZC_OPT_SKIP.
 * PRESERVES:  after every pass it bumps c->ir.cfg_version so cached CFGs are
 *             rebuilt; with -fverify-ir it runs ir_verify after lowering and
 *             after each pass; with profiling on it records per-pass time.
 * REFUSES:    nothing itself; each pass refuses on its own (see its header).
 * STRATEGY:   the table is a catalog; opt_pipeline_build resolves the passes
 *             for one (level, ISA) in table order (isa_mask 0 = every ISA).
 * ASSUMES:    table order is run order. Fixpoint is judged by instruction
 *             count only, so a pass that rewrites in place without changing
 *             the count does not trigger another round.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff,
 *             make test-verify-ir.
 */
#include "zero_cc/opt/opt_pass.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc/opt/opt_constant_fold.h"
#include "zero_cc/opt/opt_peephole.h"
#include "zero_cc/opt/opt_dce.h"
#include "zero_cc/opt/opt_dse.h"
#include "zero_cc/opt/opt_adce.h"
#include "zero_cc/opt/opt_cse.h"
#include "zero_cc/opt/opt_mem2reg.h"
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
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"

static OptLevel g_opt_level = OPT_LEVEL_NONE;

static void opt_pass_constant_fold(ZeroCCCompiler *c);
static void opt_pass_peephole(ZeroCCCompiler *c);
static void opt_pass_flag_dce(ZeroCCCompiler *c);
static void opt_pass_dce(ZeroCCCompiler *c);
static void opt_pass_mem2reg(ZeroCCCompiler *c);
static void opt_pass_dse(ZeroCCCompiler *c);
static void opt_pass_escape(ZeroCCCompiler *c);
static void opt_pass_copy_prop(ZeroCCCompiler *c);
static void opt_pass_cse(ZeroCCCompiler *c);
static void opt_pass_gvn(ZeroCCCompiler *c);
static void opt_pass_adce(ZeroCCCompiler *c);
static void opt_pass_sccp(ZeroCCCompiler *c);
static void opt_pass_licm(ZeroCCCompiler *c);
static void opt_pass_loop_unswitch(ZeroCCCompiler *c);
static void opt_pass_loop_idiom(ZeroCCCompiler *c);
static void opt_pass_loop_delete(ZeroCCCompiler *c);
static void opt_pass_branchless(ZeroCCCompiler *c);
static void opt_pass_strength_reduction(ZeroCCCompiler *c);
static void opt_pass_branch_simplify(ZeroCCCompiler *c);
static void opt_pass_loop_peel(ZeroCCCompiler *c);
static void opt_pass_loop_fusion(ZeroCCCompiler *c);
static void opt_pass_loop_collapse(ZeroCCCompiler *c);
static void opt_pass_loop_unroll(ZeroCCCompiler *c);
static void opt_pass_auto_vectorize(ZeroCCCompiler *c);
static void opt_pass_slp_vectorize(ZeroCCCompiler *c);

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

static const OptPass g_opt_passes[] = {
    { "constant_fold", opt_pass_constant_fold, 1, 10, OPT_LEVEL_O1, 0 },
    { "peephole", opt_pass_peephole, 1, 15, OPT_LEVEL_O1, 0 },
    { "flag_dce", opt_pass_flag_dce, 1, 20, OPT_LEVEL_O1, 0 },
    { "dce", opt_pass_dce, 1, 30, OPT_LEVEL_O1, 0 },
    { "copy_prop", opt_pass_copy_prop, 1, 35, OPT_LEVEL_O1, 0 },
    { "mem2reg", opt_pass_mem2reg, 1, 40, OPT_LEVEL_O1, 0 },
    { "dse", opt_pass_dse, 1, 42, OPT_LEVEL_O1, 0 },
    { "escape", opt_pass_escape, 1, 43, OPT_LEVEL_O2, 0 },
    { "cse", opt_pass_cse, 1, 45, OPT_LEVEL_O2, 0 },
    { "sccp", opt_pass_sccp, 1, 48, OPT_LEVEL_O2, 0 },
    { "gvn", opt_pass_gvn, 1, 50, OPT_LEVEL_O2, 0 },
    { "adce", opt_pass_adce, 1, 52, OPT_LEVEL_O2, 0 },
    { "licm", opt_pass_licm, 1, 55, OPT_LEVEL_O2, 0 },
    { "loop_unswitch", opt_pass_loop_unswitch, 1, 56, OPT_LEVEL_O3, 0 },
    { "loop_idiom", opt_pass_loop_idiom, 1, 57, OPT_LEVEL_O2, 0 },
    { "loop_delete", opt_pass_loop_delete, 1, 59, OPT_LEVEL_O3, 0 },
    { "branchless", opt_pass_branchless, 1, 58, OPT_LEVEL_O3, 0 },
    { "strength_reduction", opt_pass_strength_reduction, 1, 60, OPT_LEVEL_O3, 0 },
    { "branch_simplify", opt_pass_branch_simplify, 1, 65, OPT_LEVEL_O3, 0 },
    { "loop_peel", opt_pass_loop_peel, 1, 66, OPT_LEVEL_O3, 0 },
    { "loop_fusion", opt_pass_loop_fusion, 1, 67, OPT_LEVEL_O3, 0 },
    { "loop_collapse", opt_pass_loop_collapse, 1, 67, OPT_LEVEL_O3, 0 },
    { "auto_vectorize", opt_pass_auto_vectorize, 1, 68, OPT_LEVEL_O3, 0 },
    { "slp_vectorize", opt_pass_slp_vectorize, 1, 69, OPT_LEVEL_O3, 0 },
    { "loop_unroll", opt_pass_loop_unroll, 1, 70, OPT_LEVEL_O3, 0 },
};

#define OPT_PASS_COUNT (sizeof(g_opt_passes) / sizeof(g_opt_passes[0]))

void opt_pipeline_build_from(const OptPass *catalog, size_t n, OptLevel level, int isa, OptPipeline *out) {
    out->count = 0;
    for (size_t i = 0; i < n && out->count < OPT_PIPELINE_MAX; i++) {
        const OptPass *pass = &catalog[i];
        if (!pass->enabled_by_default) continue;
        if (level < pass->min_level) continue;
        if (pass->isa_mask && !(pass->isa_mask & (1u << isa))) continue;
        out->passes[out->count] = pass;
        out->index[out->count++] = i;
    }
}

void opt_pipeline_build(OptLevel level, int isa, OptPipeline *out) {
    opt_pipeline_build_from(g_opt_passes, OPT_PASS_COUNT, level, isa, out);
}

void opt_init(OptLevel level) { g_opt_level = level; }
void opt_run_passes(ZeroCCCompiler *c) {
    int changed = 1;
    int iteration = 0;
    const int max_iterations = 10;
    OptPipeline pipe;
    opt_pipeline_build(g_opt_level, c->tgt.isa_backend ? (int)c->tgt.isa_backend->isa : 0, &pipe);

    if (ir_verify_enabled()) ir_verify(c, "lowering");
    /* Profile: record initial instruction count */
    opt_profile_set_instructions_before((size_t)ir_get_count(c));

    while (changed && iteration < max_iterations) {
        changed = 0;
        iteration++;

        /* Profile: count optimization iterations */
        opt_profile_count_iteration();

        for (size_t k = 0; k < pipe.count; k++) {
            const OptPass *pass = pipe.passes[k];
            const size_t i = pipe.index[k];
            if (opt_pass_skipped(pass->name)) continue;

            int before_count = (int)ir_get_count(c);
            /* Per-pass wall time (Sprint 35 Phase 4): only when profiling
             * is enabled (--profile-opts). */
            struct timespec t0, t1;
            if (opt_profile_is_enabled()) clock_gettime(CLOCK_MONOTONIC, &t0);
            pass->run(c);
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
void opt_shutdown(void) { g_opt_level = OPT_LEVEL_NONE; }
OptLevel opt_get_level(void) { return g_opt_level; }
int opt_is_enabled(OptLevel required_level) { return g_opt_level >= required_level; }

static void opt_pass_constant_fold(ZeroCCCompiler *c) { opt_fold_constants(c); }
static void opt_pass_peephole(ZeroCCCompiler *c) { opt_peephole_simplify(c); }
static void opt_pass_flag_dce(ZeroCCCompiler *c) { opt_flag_dce(c); }
static void opt_pass_dce(ZeroCCCompiler *c) { opt_eliminate_dead_code(c); }
static void opt_pass_copy_prop(ZeroCCCompiler *c) { opt_copy_propagate(c); }
static void opt_pass_mem2reg(ZeroCCCompiler *c) {
    opt_promote_mem2reg(c);
    opt_promote_mem2reg_join(c);
}
static void opt_pass_dse(ZeroCCCompiler *c) { opt_dse(c); }
static void opt_pass_escape(ZeroCCCompiler *c) { opt_escape(c); }
static void opt_pass_cse(ZeroCCCompiler *c) { opt_eliminate_cse(c); }
static void opt_pass_gvn(ZeroCCCompiler *c) { opt_eliminate_gvn(c); }
static void opt_pass_adce(ZeroCCCompiler *c) { opt_adce(c); }
static void opt_pass_sccp(ZeroCCCompiler *c) { opt_sccp(c); }
static void opt_pass_licm(ZeroCCCompiler *c) { opt_licm(c); }
static void opt_pass_loop_unswitch(ZeroCCCompiler *c) { opt_loop_unswitch(c); }
static void opt_pass_loop_idiom(ZeroCCCompiler *c) { opt_loop_idiom(c); }
static void opt_pass_loop_delete(ZeroCCCompiler *c) { opt_loop_delete(c); }
static void opt_pass_branchless(ZeroCCCompiler *c) { opt_branchless_select(c); }
static void opt_pass_strength_reduction(ZeroCCCompiler *c) {
    opt_strength_reduction(c);
    opt_ivsr(c);
}
static void opt_pass_branch_simplify(ZeroCCCompiler *c) { opt_branch_simplify(c); }
static void opt_pass_loop_peel(ZeroCCCompiler *c) { opt_loop_peel(c); }
static void opt_pass_loop_fusion(ZeroCCCompiler *c) { opt_loop_fusion(c); }
static void opt_pass_loop_collapse(ZeroCCCompiler *c) { opt_loop_collapse(c); }
static void opt_pass_loop_unroll(ZeroCCCompiler *c) { opt_loop_unroll(c); }
static void opt_pass_auto_vectorize(ZeroCCCompiler *c) { opt_auto_vectorize(c); }
static void opt_pass_slp_vectorize(ZeroCCCompiler *c) { opt_slp_vectorize(c); }
