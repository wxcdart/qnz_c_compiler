/* Sprint 548: an overflow/UB guard reads temp_dest. It neither kills the
 * reaching definition nor permits a later use to hide from the count. */
#include <stdio.h>
#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/opt/cfg.h"

static ZeroCCCompiler compiler;

int main(void) {
    Instr body[] = {
        {.op = OP_MOV_IMM, .temp_dest = 16, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
        {.op = OP_OVF_TRAP, .temp_dest = 16, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
        {.op = OP_MOV_REG, .temp_dest = 17, .temp_src1 = 16,
         .temp_src2 = TEMP_NONE},
        {.op = OP_MOV_IMM, .temp_dest = 16, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
        {.op = OP_MOV_REG, .temp_dest = 18, .temp_src1 = 16,
         .temp_src2 = TEMP_NONE},
    };
    compiler.ir.arena.buffer = body;
    compiler.ir.arena.count = sizeof body / sizeof body[0];

    size_t first = 0;
    int as_src1 = 1;
    int reaching = cfg_temp_reaching_use_count(&compiler, 0, 16, &first, &as_src1);
    ZeroCCIRTempCounts counts;
    if (!zero_cc_ir_temp_counts(&compiler, &counts)) {
        zero_cc_cfg_cache_free(&compiler.ir.cfg);
        return 1;
    }
    unsigned reads = zero_cc_ir_temp_uses(&counts, 16);
    unsigned defs = zero_cc_ir_temp_defs(&counts, 16);
    zero_cc_ir_temp_counts_free(&counts);
    zero_cc_cfg_cache_free(&compiler.ir.cfg);
    if (reaching != 2 || first != 1 || as_src1 || reads != 3 || defs != 2) {
        fprintf(stderr, "guard use accounting: reaching=%d first=%zu src1=%d reads=%u defs=%u\n",
                reaching, first, as_src1, reads, defs);
        return 1;
    }
    puts("cfg_guard_use_test OK");
    return 0;
}
