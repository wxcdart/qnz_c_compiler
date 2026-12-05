/* PASS: profile (statistics, not a transform)   FILE: src/zero_cc/opt/opt_profile.c
 * Counters and per-pass timing for the optimizer, printed by
 * opt_profile_dump. Off by default; enabled by --profile-opts.
 * REQUIRES:   opt_profile_enable(1) before any timing is recorded; timing
 *             keeps at most 16 passes, names truncated to 31 characters.
 * PRESERVES:  never reads or changes IR. Counter functions only add to the
 *             global OptProfileStats.
 * REFUSES:    opt_profile_dump prints "[Profiling disabled]" when off.
 * ASSUMES:    single-threaded use of the global stats.
 * GATES:      make test.
 */
#include "zero_cc/opt/opt_profile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * Optimization Profiling Implementation
 */

/* Global profiling state */
static OptProfileStats g_stats;
static int g_profile_enabled = 0;  /* Disabled by default for production */

void opt_profile_reset(void) {
    memset(&g_stats, 0, sizeof(g_stats));
}

const OptProfileStats *opt_profile_get_stats(void) {
    return &g_stats;
}

void opt_profile_enable(int enable) {
    g_profile_enabled = enable;
}

int opt_profile_is_enabled(void) {
    return g_profile_enabled;
}

void opt_profile_time_pass(size_t idx, const char *name, double ms) {
    if (!g_profile_enabled || idx >= 16) return;
    g_stats.pass_ms[idx] += ms;
    if (idx >= g_stats.pass_name_count && name) {
        g_stats.pass_names[idx][0] = '\0';
        g_stats.pass_name_count = idx + 1;
    }
    if (name && g_stats.pass_names[idx][0] == '\0') {
        /* store at most 31 chars */
        size_t n = 0;
        while (name[n] && n < 31) {
            g_stats.pass_names[idx][n] = name[n];
            n++;
        }
        g_stats.pass_names[idx][n] = '\0';
    }
}

void opt_profile_dump(FILE *f) {
    if (!g_profile_enabled) {
        fprintf(f, "[Profiling disabled]\n");
        return;
    }

    fprintf(f, "\n=== Optimization Profile Statistics ===\n");

    /* CSE statistics */
    fprintf(f, "\nCSE (Common Subexpression Elimination):\n");
    fprintf(f, "  Total instructions scanned: %zu\n", g_stats.cse_total_instructions);
    fprintf(f, "  Eliminated (replaced with MOV): %zu\n", g_stats.cse_eliminated);
    fprintf(f, "  Basic blocks processed: %zu\n", g_stats.cse_basic_blocks);
    if (g_stats.cse_total_instructions > 0) {
        double elim_rate = (double)g_stats.cse_eliminated / g_stats.cse_total_instructions * 100.0;
        fprintf(f, "  Elimination rate: %.2f%%\n", elim_rate);
    }

    /* GVN statistics */
    fprintf(f, "\nGVN (Global Value Numbering):\n");
    fprintf(f, "  Total instructions scanned: %zu\n", g_stats.gvn_total_instructions);
    fprintf(f, "  Eliminated (replaced with MOV): %zu\n", g_stats.gvn_eliminated);
    if (g_stats.gvn_total_instructions > 0) {
        double elim_rate = (double)g_stats.gvn_eliminated / g_stats.gvn_total_instructions * 100.0;
        fprintf(f, "  Elimination rate: %.2f%%\n", elim_rate);
    }

    /* Branchless select (Sprint 39) */
    fprintf(f, "\nBranchless select:\n");
    fprintf(f, "  Ternary branches converted: %zu\n", g_stats.branchless_selects);

    /* Copy propagation statistics */
    fprintf(f, "\nCopy Propagation:\n");
    fprintf(f, "  Total instructions scanned: %zu\n", g_stats.copy_prop_instructions);
    fprintf(f, "  Changes made: %zu\n", g_stats.copy_prop_changes);
    if (g_stats.copy_prop_instructions > 0) {
        double change_rate = (double)g_stats.copy_prop_changes / g_stats.copy_prop_instructions * 100.0;
        fprintf(f, "  Change rate: %.2f%%\n", change_rate);
    }

    /* DCE statistics */
    fprintf(f, "\nDCE (Dead Code Elimination):\n");
    fprintf(f, "  Instructions eliminated: %zu\n", g_stats.dce_eliminated);
    fprintf(f, "  Iterations: %zu\n", g_stats.dce_iterations);

    /* LICM statistics */
    fprintf(f, "\nLICM (Loop-Invariant Code Motion):\n");
    fprintf(f, "  Loops detected: %zu\n", g_stats.licm_loops_detected);
    fprintf(f, "  Invariants found: %zu\n", g_stats.licm_invariants_found);
    fprintf(f, "  Instructions moved: %zu\n", g_stats.licm_instructions_moved);

    /* Loop unrolling statistics (Sprint 150) */
    fprintf(f, "\nLoop unrolling:\n");
    fprintf(f, "  Loops fully unrolled: %zu\n", g_stats.loop_unrolls);
    fprintf(f, "  Loops partially unrolled: %zu\n", g_stats.loop_partial_unrolls);

    /* Register allocation statistics */
    fprintf(f, "\nRegister Allocation:\n");
    fprintf(f, "  Total live intervals: %zu\n", g_stats.regalloc_total_intervals);
    fprintf(f, "  Total spills: %zu\n", g_stats.regalloc_spilled);
    fprintf(f, "  Cost-based spills: %zu\n", g_stats.regalloc_cost_based_spills);
    fprintf(f, "  Max loop depth: %zu\n", g_stats.regalloc_max_loop_depth);
    if (g_stats.regalloc_total_intervals > 0) {
        double spill_rate = (double)g_stats.regalloc_spilled / g_stats.regalloc_total_intervals * 100.0;
        fprintf(f, "  Spill rate: %.2f%%\n", spill_rate);
    }

    /* Per-pass wall time (Sprint 35 Phase 4) */
    if (g_stats.pass_name_count > 0) {
        fprintf(f, "\nPer-pass wall time (ms, accumulated over all functions):\n");
        double total = 0.0;
        for (size_t i = 0; i < g_stats.pass_name_count; i++) {
            if (g_stats.pass_names[i][0] == '\0') continue;
            fprintf(f, "  %-20s %9.3f\n", g_stats.pass_names[i], g_stats.pass_ms[i]);
            total += g_stats.pass_ms[i];
        }
        fprintf(f, "  %-20s %9.3f\n", "TOTAL (passes only)", total);
    }

    /* General statistics */
    fprintf(f, "\nGeneral:\n");
    fprintf(f, "  Instructions before optimization: %zu\n", g_stats.total_instructions_before);
    fprintf(f, "  Instructions after optimization: %zu\n", g_stats.total_instructions_after);
    fprintf(f, "  Optimization iterations: %zu\n", g_stats.optimization_iterations);
    if (g_stats.total_instructions_before > 0) {
        double reduction = (double)(g_stats.total_instructions_before - g_stats.total_instructions_after)
                          / g_stats.total_instructions_before * 100.0;
        fprintf(f, "  Instruction reduction: %.2f%%\n", reduction);
    }

    fprintf(f, "\n=======================================\n");
}

/* Inline implementations */
void opt_profile_count_cse_instruction(void) {
    if (g_profile_enabled) g_stats.cse_total_instructions++;
}

void opt_profile_count_cse_eliminated(void) {
    if (g_profile_enabled) g_stats.cse_eliminated++;
}

void opt_profile_count_cse_basic_block(void) {
    if (g_profile_enabled) g_stats.cse_basic_blocks++;
}

void opt_profile_count_dce_eliminated(void) {
    if (g_profile_enabled) g_stats.dce_eliminated++;
}

void opt_profile_count_dce_iteration(void) {
    if (g_profile_enabled) g_stats.dce_iterations++;
}

void opt_profile_count_licm_loop(void) {
    if (g_profile_enabled) g_stats.licm_loops_detected++;
}

void opt_profile_count_licm_invariant(void) {
    if (g_profile_enabled) g_stats.licm_invariants_found++;
}

void opt_profile_count_licm_moved(void) {
    if (g_profile_enabled) g_stats.licm_instructions_moved++;
}

void opt_profile_count_loop_unroll(void) {
    if (g_profile_enabled) g_stats.loop_unrolls++;
}

void opt_profile_count_loop_partial_unroll(void) {
    if (g_profile_enabled) g_stats.loop_partial_unrolls++;
}

void opt_profile_count_regalloc_interval(void) {
    if (g_profile_enabled) g_stats.regalloc_total_intervals++;
}

void opt_profile_count_regalloc_spill(int cost_based) {
    if (g_profile_enabled) {
        g_stats.regalloc_spilled++;
        if (cost_based) g_stats.regalloc_cost_based_spills++;
    }
}

void opt_profile_set_regalloc_max_depth(size_t depth) {
    if (g_profile_enabled && depth > g_stats.regalloc_max_loop_depth) {
        g_stats.regalloc_max_loop_depth = depth;
    }
}

void opt_profile_set_instructions_before(size_t count) {
    if (g_profile_enabled) g_stats.total_instructions_before = count;
}

void opt_profile_set_instructions_after(size_t count) {
    if (g_profile_enabled) g_stats.total_instructions_after = count;
}

void opt_profile_count_iteration(void) {
    if (g_profile_enabled) g_stats.optimization_iterations++;
}

/* GVN profiling */
void opt_profile_count_gvn_instruction(void) {
    if (g_profile_enabled) g_stats.gvn_total_instructions++;
}
void opt_profile_count_gvn_eliminated(void) {
    if (g_profile_enabled) g_stats.gvn_eliminated++;
}

/* Branchless select (Sprint 39) */
void opt_profile_count_branchless(void) {
    if (g_profile_enabled) g_stats.branchless_selects++;
}

void opt_profile_print_gvn(void) {
    printf("\nGVN (Global Value Numbering):\n");
    printf("  Total instructions scanned: %zu\n", g_stats.gvn_total_instructions);
    printf("  Eliminated (replaced with MOV): %zu\n", g_stats.gvn_eliminated);
    if (g_stats.gvn_total_instructions > 0) {
        printf("  Elimination rate: %.2f%%\n", (100.0 * g_stats.gvn_eliminated) / g_stats.gvn_total_instructions);
    } else {
        printf("  Elimination rate: 0.00%%\n");
    }
}

/* Copy propagation profiling */
void opt_profile_count_copy_prop_instruction(void) {
    if (g_profile_enabled) g_stats.copy_prop_instructions++;
}
void opt_profile_count_copy_prop_changed(void) {
    if (g_profile_enabled) g_stats.copy_prop_changes++;
}
void opt_profile_set_copy_prop_changes(size_t changes) {
    if (g_profile_enabled) g_stats.copy_prop_changes = changes;
}

void opt_profile_print_copy_prop(void) {
    printf("\nCopy Propagation:\n");
    printf("  Total instructions scanned: %zu\n", g_stats.copy_prop_instructions);
    printf("  Changes made: %zu\n", g_stats.copy_prop_changes);
    if (g_stats.copy_prop_instructions > 0) {
        printf("  Change rate: %.2f%%\n", (100.0 * g_stats.copy_prop_changes) / g_stats.copy_prop_instructions);
    } else {
        printf("  Change rate: 0.00%%\n");
    }
}
