/* Pass-pipeline strategy test (Sprint 314): opt_pipeline_build resolves the
 * passes that run for one (level, ISA) from a catalog, in catalog order, and
 * honors enabled_by_default, min_level and isa_mask (0 = every ISA). The
 * built-in catalog must give every ISA the same pipeline for now, with the
 * known per-level membership. */
#include <stdio.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/isa/isa_backend.h"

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

int main(void) {
    printf("Testing opt pipeline strategy...\n");
    const OptPass cat[] = {
        { "a", nop, 1, 1, OPT_LEVEL_O1, 0 },
        { "b", nop, 1, 2, OPT_LEVEL_O2, 0 },
        { "off", nop, 0, 3, OPT_LEVEL_O1, 0 },
        { "sve_only", nop, 1, 4, OPT_LEVEL_O2, 1u << ISA_AARCH64 },
        { "not_x86", nop, 1, 5, OPT_LEVEL_O1, (1u << ISA_AARCH64) | (1u << ISA_RISCV64) },
        { "z", nop, 1, 6, OPT_LEVEL_O3, 0 },
    };
    OptPipeline p;
    const size_t n = sizeof cat / sizeof cat[0];
    opt_pipeline_build_from(cat, n, OPT_LEVEL_NONE, ISA_X86_64, &p);
    expect("O0 is empty", &p, NULL, 0);
    opt_pipeline_build_from(cat, n, OPT_LEVEL_O1, ISA_X86_64, &p);
    expect("O1 x86", &p, (const char *const[]){ "a" }, 1);
    opt_pipeline_build_from(cat, n, OPT_LEVEL_O2, ISA_X86_64, &p);
    expect("O2 x86 skips isa-limited and disabled", &p, (const char *const[]){ "a", "b" }, 2);
    opt_pipeline_build_from(cat, n, OPT_LEVEL_O2, ISA_AARCH64, &p);
    expect("O2 aarch64 keeps isa-limited, in order", &p, (const char *const[]){ "a", "b", "sve_only", "not_x86" }, 4);
    if (p.index[2] != 3) { printf("  FAIL catalog index of sve_only is %zu\n", p.index[2]); failures++; }
    opt_pipeline_build_from(cat, n, OPT_LEVEL_O3, ISA_RISCV64, &p);
    expect("O3 riscv64", &p, (const char *const[]){ "a", "b", "not_x86", "z" }, 4);

    /* Built-in catalog: no ISA-specific passes yet, so every ISA gets one pipeline. */
    for (int lvl = OPT_LEVEL_NONE; lvl <= OPT_LEVEL_O3; lvl++) {
        OptPipeline base, other;
        opt_pipeline_build((OptLevel)lvl, ISA_X86_64, &base);
        for (int isa = ISA_AARCH64; isa <= ISA_XTENSA; isa++) {
            opt_pipeline_build((OptLevel)lvl, isa, &other);
            int same = base.count == other.count;
            for (size_t i = 0; same && i < base.count; i++) same = base.passes[i] == other.passes[i];
            if (!same) { printf("  FAIL built-in O%d differs for isa %d\n", lvl, isa); failures++; }
        }
    }
    OptPipeline o1, o2, o3;
    opt_pipeline_build(OPT_LEVEL_O1, ISA_X86_64, &o1);
    opt_pipeline_build(OPT_LEVEL_O2, ISA_X86_64, &o2);
    opt_pipeline_build(OPT_LEVEL_O3, ISA_X86_64, &o3);
    if (o1.count != 8 || o2.count != 15 || o3.count != 26) {
        printf("  FAIL built-in pass counts O1=%zu O2=%zu O3=%zu, want 8/15/26\n", o1.count, o2.count, o3.count);
        failures++;
    } else {
        printf("  ok built-in pass counts 8/15/26\n");
    }
    if (strcmp(o3.passes[0]->name, "promote_locals") != 0 || strcmp(o3.passes[o3.count - 1]->name, "loop_unroll") != 0) {
        printf("  FAIL built-in order\n"); failures++;
    }
    if (failures) { printf("opt pipeline tests FAILED: %d\n", failures); return 1; }
    printf("All opt pipeline tests passed!\n");
    return 0;
}
