/* Pass-pipeline strategy test (Sprint 314): opt_pipeline_build resolves the
 * passes that run for one (level, ISA) from a catalog, in catalog order, and
 * honors enabled_by_default, min_level and isa_mask (0 = every ISA). The
 * built-in catalog must give every ISA the same pipeline for now, with the
 * known per-level membership.
 *
 * Sprint 488 adds ordering contracts: max_level, run_once and must_precede
 * are declared on the descriptor and validated by the builder (position and
 * run-once closure), and the driver runs run-once passes on the first
 * fixpoint iteration only.
 *
 * Sprint 530 (M3) widens coverage: twelve more within-round producer/
 * consumer edges, duplicate catalog names rejected, and every built-in
 * pass classified by order_note (declared rationale or order-insensitive
 * argument). Negative tests swap each real declared pair in a copy of
 * the built-in catalog and require the builder to reject it. */
#include <stdio.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"

static int failures = 0;
static void nop(OptContext *ctx) { (void)ctx; }

static void expect(const char *what, const OptPipeline *p, const char *const *want, size_t n) {
    int ok = p->count == n;
    for (size_t i = 0; ok && i < n; i++) ok = strcmp(p->passes[i]->name, want[i]) == 0;
    if (!ok) {
        printf("  FAIL %s: got %zu passes:", what, p->count);
        for (size_t i = 0; i < p->count; i++) printf(" %s", p->passes[i]->name);
        printf("\n");
        failures++;
    } else {
        printf("  ok %s (%zu passes)\n", what, n);
    }
}

static void check(const char *what, int cond) {
    if (!cond) { printf("  FAIL %s\n", what); failures++; }
    else printf("  ok %s\n", what);
}

static const OptPass *find_pass(const OptPipeline *p, const char *name) {
    for (size_t i = 0; i < p->count; i++)
        if (strcmp(p->passes[i]->name, name) == 0) return p->passes[i];
    return NULL;
}

static bool has_round_edge(const OptPipeline *p, const char *source, const char *target) {
    const OptPass *pass = find_pass(p, source);
    if (!pass) return false;
    for (const char *const *edge = pass->before_in_round; edge && *edge; edge++)
        if (strcmp(*edge, target) == 0) return true;
    return false;
}

/* Sprint 488 driver test: a fixpoint-eligible pass that forces a second
 * iteration must run again, while a run-once pass must not. */
static ZeroCCCompiler fake;
static int runs_fix, runs_once;
static void pass_forces_change(OptContext *ctx) {
    runs_fix++;
    if (runs_fix == 1) ctx->c->ir.arena.count++;  /* trigger round 2 */
}
static void pass_run_once(OptContext *ctx) { (void)ctx; runs_once++; }

int main(void) {
    printf("Testing opt pipeline strategy...\n");
    const OptPass cat[] = {
        { "a", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL , NULL },
        { "b", nop, 1, 2, OPT_LEVEL_O2, 0, 0, 0, NULL, NULL , NULL },
        { "off", nop, 0, 3, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL , NULL },
        { "sve_only", nop, 1, 4, OPT_LEVEL_O2, 0, 1u << ISA_AARCH64, 0, NULL, NULL , NULL },
        { "not_x86", nop, 1, 5, OPT_LEVEL_O1, 0, (1u << ISA_AARCH64) | (1u << ISA_RISCV64), 0, NULL, NULL , NULL },
        { "z", nop, 1, 6, OPT_LEVEL_O3, 0, 0, 0, NULL, NULL , NULL },
        { "o1_o2_only", nop, 1, 7, OPT_LEVEL_O1, OPT_LEVEL_O2, 0, 0, NULL, NULL , NULL },
    };
    OptPipeline p;
    const size_t n = sizeof cat / sizeof cat[0];
    check("synthetic catalog builds", opt_pipeline_build_from(cat, n, OPT_LEVEL_NONE, ISA_X86_64, &p) == 0);
    expect("O0 is empty", &p, NULL, 0);
    check("O1 build ok", opt_pipeline_build_from(cat, n, OPT_LEVEL_O1, ISA_X86_64, &p) == 0);
    expect("O1 x86", &p, (const char *const[]){ "a", "o1_o2_only" }, 2);
    check("O2 build ok", opt_pipeline_build_from(cat, n, OPT_LEVEL_O2, ISA_X86_64, &p) == 0);
    expect("O2 x86 skips isa-limited and disabled", &p, (const char *const[]){ "a", "b", "o1_o2_only" }, 3);
    check("O2 aarch64 build ok", opt_pipeline_build_from(cat, n, OPT_LEVEL_O2, ISA_AARCH64, &p) == 0);
    expect("O2 aarch64 keeps isa-limited, in order", &p, (const char *const[]){ "a", "b", "sve_only", "not_x86", "o1_o2_only" }, 5);
    if (p.index[2] != 3) { printf("  FAIL catalog index of sve_only is %zu\n", p.index[2]); failures++; }
    check("O3 build ok", opt_pipeline_build_from(cat, n, OPT_LEVEL_O3, ISA_RISCV64, &p) == 0);
    expect("O3 riscv64, max_level pass excluded", &p, (const char *const[]){ "a", "b", "not_x86", "z" }, 4);

    /* Sprint 488: must_precede contracts. */
    const OptPass ordered[] = {
        { "first", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 1, "last", NULL , NULL },
        { "mid", nop, 1, 2, OPT_LEVEL_O1, 0, 0, 0, NULL, NULL , NULL },
        { "last", nop, 1, 3, OPT_LEVEL_O1, 0, 0, 1, NULL, NULL , NULL },
    };
    check("satisfied must_precede builds", opt_pipeline_build_from(ordered, 3, OPT_LEVEL_O1, ISA_X86_64, &p) == 0);
    const OptPass misordered[] = {
        { "last", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 1, NULL, NULL , NULL },
        { "first", nop, 1, 2, OPT_LEVEL_O1, 0, 0, 1, "last", NULL , NULL },
    };
    check("misordered must_precede fails the build", opt_pipeline_build_from(misordered, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    const OptPass not_run_once[] = {
        { "first", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 0, "last", NULL , NULL },
        { "last", nop, 1, 2, OPT_LEVEL_O1, 0, 0, 1, NULL, NULL , NULL },
    };
    check("predecessor of run-once must be run-once", opt_pipeline_build_from(not_run_once, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    const OptPass absent_target[] = {
        { "first", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 1, "last", NULL , NULL },
        { "last", nop, 1, 2, OPT_LEVEL_O3, 0, 0, 1, NULL, NULL , NULL },
    };
    check("contract vacuous when target filtered out", opt_pipeline_build_from(absent_target, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == 0);

    /* A fixpoint predecessor may precede a run-once pass in their
     * shared round. Reordering either declared target must still fail. */
    const char *const round_targets[] = { "b", "c", NULL };
    const OptPass round[] = {
        { "a", nop, 1, 1, OPT_LEVEL_O1, 0, 0, 0, NULL, round_targets , NULL },
        { "b", nop, 1, 2, OPT_LEVEL_O1, 0, 0, 1, NULL, NULL , NULL },
        { "c", nop, 1, 3, OPT_LEVEL_O2, 0, 1u << ISA_X86_64, 0, NULL, NULL , NULL },
    };
    check("within-round edge permits a fixpoint predecessor of a run-once pass",
          opt_pipeline_build_from(round, 3, OPT_LEVEL_O2, ISA_X86_64, &p) == 0);
    check("within-round edge permits a known filtered target",
          opt_pipeline_build_from(round, 3, OPT_LEVEL_O2, ISA_AARCH64, &p) == 0);
    const OptPass swapped_first[] = { round[1], round[0], round[2] };
    const OptPass swapped_second[] = { round[2], round[0], round[1] };
    check("within-round edge rejects first target moved earlier",
          opt_pipeline_build_from(swapped_first, 3, OPT_LEVEL_O2, ISA_X86_64, &p) == -1);
    check("within-round edge rejects second target moved earlier",
          opt_pipeline_build_from(swapped_second, 3, OPT_LEVEL_O2, ISA_X86_64, &p) == -1);
    check("missing within-round target is not a filtered target",
          opt_pipeline_build_from(round, 2, OPT_LEVEL_O2, ISA_X86_64, &p) == -1);
    check("missing whole-run target is not a filtered target",
          opt_pipeline_build_from(ordered, 2, OPT_LEVEL_O2, ISA_X86_64, &p) == -1);
    /* Sprint 746: spelling is a catalog rule, order a scheduling rule. */
    OptPass filtered_source[] = { cat[0], cat[2] };
    filtered_source[1].must_precede = "missing";
    check("unknown whole-run target rejected when source disabled",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    filtered_source[1] = cat[5];
    filtered_source[1].before_in_round = (const char *const[]){ "a", "missing", NULL };
    check("unknown same-round target rejected when source below its minimum level",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    check("unknown same-round target rejected with no selected passes",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_NONE, ISA_X86_64, &p) == -1);
    filtered_source[1] = cat[3];
    filtered_source[1].must_precede = "missing";
    check("unknown whole-run target rejected when source excluded by ISA",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O2, ISA_X86_64, &p) == -1);
    filtered_source[1] = cat[6];
    filtered_source[1].before_in_round = (const char *const[]){ "missing", NULL };
    check("unknown same-round target rejected when source above its maximum level",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O3, ISA_X86_64, &p) == -1);
    filtered_source[0].run_once = 1;
    filtered_source[1].must_precede = "a";
    filtered_source[1].before_in_round = (const char *const[]){ "a", NULL };
    check("known references do not enforce order or cadence for a filtered source",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O3, ISA_X86_64, &p) == 0);
    expect("O3 filtered-source schedule unchanged", &p, (const char *const[]){ "a" }, 1);
    check("same references enforce order with both passes selected",
          opt_pipeline_build_from(filtered_source, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    OptPass overflow[OPT_PIPELINE_MAX + 1];
    static char overflow_names[OPT_PIPELINE_MAX + 1][16];
    for (size_t k = 0; k < sizeof overflow / sizeof overflow[0]; k++) {
        overflow[k] = cat[0];
        snprintf(overflow_names[k], sizeof overflow_names[k], "p%zu", k);
        overflow[k].name = overflow_names[k];
    }
    check("overfull pipeline rejects rather than silently dropping a pass",
          opt_pipeline_build_from(overflow, OPT_PIPELINE_MAX + 1, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);

    /* Sprint 530: duplicate catalog names are rejected, selected or not. */
    const OptPass dup[] = { cat[0], cat[0] };
    check("duplicate pass name fails the build",
          opt_pipeline_build_from(dup, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);
    OptPass dup_filtered[] = { cat[0], cat[0] };
    dup_filtered[1].min_level = OPT_LEVEL_O3;
    check("duplicate pass name fails even when one is filtered out",
          opt_pipeline_build_from(dup_filtered, 2, OPT_LEVEL_O1, ISA_X86_64, &p) == -1);

    /* Sprint 488 driver: run-once honored across fixpoint iterations. */
    memset(&fake, 0, sizeof fake);
    runs_fix = 0; runs_once = 0;
    const OptPass drv[] = {
        { "fix", pass_forces_change, 1, 1, OPT_LEVEL_O1, 0, 0, 0, NULL, (const char *const[]){ "once", NULL } , NULL },
        { "once", pass_run_once, 1, 2, OPT_LEVEL_O1, 0, 0, 1, NULL, NULL , NULL },
    };
    OptPipeline dp;
    check("driver catalog builds", opt_pipeline_build_from(drv, 2, OPT_LEVEL_O1, ISA_X86_64, &dp) == 0);
    OptContext ctx = { .c = &fake, .level = OPT_LEVEL_O1, .target_isa = ISA_X86_64 };
    opt_run_pipeline_ctx(&ctx, &dp);
    check("fixpoint pass ran twice", runs_fix == 2);
    check("run-once pass ran exactly once", runs_once == 1);

    /* Built-in catalog: no ISA-specific passes yet, so every ISA gets one pipeline. */
    for (int lvl = OPT_LEVEL_NONE; lvl <= OPT_LEVEL_O3; lvl++) {
        OptPipeline base, other;
        check("built-in pipeline contracts hold", opt_pipeline_build((OptLevel)lvl, ISA_X86_64, &base) == 0);
        for (int isa = ISA_AARCH64; isa <= ISA_XTENSA; isa++) {
            check("built-in pipeline contracts hold per ISA", opt_pipeline_build((OptLevel)lvl, isa, &other) == 0);
            int same = base.count == other.count;
            for (size_t i = 0; same && i < base.count; i++) same = base.passes[i] == other.passes[i];
            if (!same) { printf("  FAIL built-in O%d differs for isa %d\n", lvl, isa); failures++; }
        }
    }
    OptPipeline o1, o2, o3;
    opt_pipeline_build(OPT_LEVEL_O1, ISA_X86_64, &o1);
    opt_pipeline_build(OPT_LEVEL_O2, ISA_X86_64, &o2);
    opt_pipeline_build(OPT_LEVEL_O3, ISA_X86_64, &o3);
    if (o1.count != 9 || o2.count != 19 || o3.count != 27) {
        printf("  FAIL built-in pass counts O1=%zu O2=%zu O3=%zu, want 9/19/27\n", o1.count, o2.count, o3.count);
        failures++;
    } else {
        printf("  ok built-in pass counts 9/19/27 (Sprint 624: loop_collapse at -O2)\n");
    }
    if (strcmp(o3.passes[0]->name, "constant_fold") != 0 || strcmp(o3.passes[o3.count - 1]->name, "loop_unroll") != 0) {
        printf("  FAIL built-in order\n"); failures++;
    }
    /* Sprint 488/599 built-in contracts: promote_locals is O1-only, the
     * -O2/-O3 vectorizers and promote_locals_late are run-once, and the
     * vectorizers precede promote_locals_late (builder-enforced too). */
    check("promote_locals only in O1 pipeline", find_pass(&o1, "promote_locals") && !find_pass(&o2, "promote_locals") && !find_pass(&o3, "promote_locals"));
    check("promote_locals_late at O2/O3", !find_pass(&o1, "promote_locals_late") && find_pass(&o2, "promote_locals_late") && find_pass(&o3, "promote_locals_late"));
    check("vectorizers at O2/O3 only", !find_pass(&o1, "auto_vectorize") && find_pass(&o2, "auto_vectorize") && !find_pass(&o1, "slp_vectorize") && find_pass(&o2, "slp_vectorize"));
    const OptPass *av = find_pass(&o3, "auto_vectorize");
    const OptPass *slp = find_pass(&o3, "slp_vectorize");
    const OptPass *pll = find_pass(&o3, "promote_locals_late");
    check("O2/O3 vectorizers and promote_locals_late are run-once",
          av && slp && pll && av->run_once && slp->run_once && pll->run_once);
    check("loop_unroll stays fixpoint-eligible", find_pass(&o3, "loop_unroll") && !find_pass(&o3, "loop_unroll")->run_once);
    check("flag cleanup precedes general DCE in the same round", has_round_edge(&o1, "flag_dce", "dce"));
    check("loop fusion precedes collapse", has_round_edge(&o3, "loop_fusion", "loop_collapse"));
    check("loop collapse precedes auto-vectorization", has_round_edge(&o3, "loop_collapse", "auto_vectorize"));
    check("auto-vectorization precedes SLP and unroll", has_round_edge(&o3, "auto_vectorize", "slp_vectorize") &&
          has_round_edge(&o3, "auto_vectorize", "loop_unroll"));
    check("SLP precedes unroll", has_round_edge(&o3, "slp_vectorize", "loop_unroll"));
    const OptPass *collapse = find_pass(&o3, "loop_collapse");
    check("loop collapse stays fixpoint-eligible", collapse && !collapse->run_once);
    /* Sprint 530: classification completeness over the built-in catalog.
     * Every pass carries an order_note; passes with declared edges state
     * the rationale, the rest state the order-insensitive argument. A new
     * pass without a note, or a silently dropped edge, fails here. */
    size_t catalog_count = 0;
    const OptPass *catalog = opt_pipeline_catalog(&catalog_count);
    check("built-in catalog exposed with 28 passes", catalog && catalog_count == 28);
    size_t declared = 0, insensitive = 0, edges = 0;
    for (size_t i = 0; i < catalog_count; i++) {
        const OptPass *pass = &catalog[i];
        if (!pass->order_note || !*pass->order_note) {
            printf("  FAIL pass %s has no order classification\n", pass->name);
            failures++;
        }
        if (pass->must_precede || pass->before_in_round) declared++;
        else insensitive++;
        if (pass->must_precede) edges++;
        for (const char *const *e = pass->before_in_round; e && *e; e++) edges++;
    }
    check("17 passes declare ordering edges", declared == 17);
    check("11 passes classified order-insensitive", insensitive == 11);
    check("20 declared ordering edges (18 within-round, 2 whole-run)", edges == 20);
    check("promote_locals precedes mem2reg", has_round_edge(&o1, "promote_locals", "mem2reg"));
    check("constant_fold precedes escape", has_round_edge(&o2, "constant_fold", "escape"));
    check("peephole precedes flag_dce", has_round_edge(&o1, "peephole", "flag_dce"));
    check("copy_prop precedes branchless", has_round_edge(&o3, "copy_prop", "branchless"));
    check("sccp and gvn precede adce", has_round_edge(&o2, "sccp", "adce") &&
          has_round_edge(&o2, "gvn", "adce"));
    check("licm precedes loop_unswitch", has_round_edge(&o3, "licm", "loop_unswitch"));
    check("loop_idiom and loop_delete precede auto_vectorize",
          has_round_edge(&o3, "loop_idiom", "auto_vectorize") &&
          has_round_edge(&o3, "loop_delete", "auto_vectorize"));
    check("branch_simplify precedes loop_peel, peel precedes fusion",
          has_round_edge(&o3, "branch_simplify", "loop_peel") &&
          has_round_edge(&o3, "loop_peel", "loop_fusion"));
    check("promote_locals_late precedes loop_unroll",
          has_round_edge(&o3, "promote_locals_late", "loop_unroll"));

    /* Sprint 530 negative tests: swapping any real declared pair in a
     * copy of the built-in catalog must fail the build at some level
     * where both passes are selected. */
    for (size_t i = 0; i < catalog_count; i++) {
        const char *targets[4];
        size_t ntargets = 0;
        if (catalog[i].must_precede) targets[ntargets++] = catalog[i].must_precede;
        for (const char *const *e = catalog[i].before_in_round; e && *e; e++)
            targets[ntargets++] = *e;
        for (size_t t = 0; t < ntargets; t++) {
            size_t j = catalog_count;
            for (size_t k = 0; k < catalog_count; k++)
                if (strcmp(catalog[k].name, targets[t]) == 0) j = k;
            if (j == catalog_count) {
                printf("  FAIL edge %s -> %s names unknown pass\n", catalog[i].name, targets[t]);
                failures++;
                continue;
            }
            OptPass swapped[64];
            memcpy(swapped, catalog, catalog_count * sizeof *swapped);
            OptPass tmp = swapped[i];
            swapped[i] = swapped[j];
            swapped[j] = tmp;
            int rejected = 0;
            for (int lvl = OPT_LEVEL_O1; lvl <= OPT_LEVEL_O3 && !rejected; lvl++) {
                OptPipeline sp;
                rejected = opt_pipeline_build_from(swapped, catalog_count,
                                                   (OptLevel)lvl, ISA_X86_64, &sp) == -1;
            }
            if (!rejected) {
                printf("  FAIL swapped %s/%s not rejected\n", catalog[i].name, targets[t]);
                failures++;
            }
        }
    }
    printf("  ok every declared pair swap rejected\n");
    if (failures) { printf("opt pipeline tests FAILED: %d\n", failures); return 1; }
    printf("All opt pipeline tests passed!\n");
    return 0;
}
