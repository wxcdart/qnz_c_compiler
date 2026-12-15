/* Sprint 549: a live guard keeps its otherwise unused arithmetic and input. */
#include <stdio.h>
#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/opt/opt_dce.h"

static ZeroCCCompiler compiler;

int main(void) {
    Instr body[] = {
        {.op = OP_MOV_IMM, .temp_dest = 16, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
        {.op = OP_MOV_IMM, .temp_dest = 17, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
        {.op = OP_ADD, .temp_dest = 18, .temp_src1 = 16, .temp_src2 = 17, .width = 8},
        {.op = OP_OVF_TRAP, .temp_dest = 18, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE, .width = 8},
        {.op = OP_MOV_IMM, .temp_dest = 19, .temp_src1 = TEMP_NONE,
         .temp_src2 = TEMP_NONE},
    };
    compiler.ir.arena.buffer = body;
    compiler.ir.arena.count = sizeof body / sizeof body[0];
    opt_eliminate_dead_code(&compiler);
    if (compiler.ir.arena.count != 4 || body[0].temp_dest != 16 ||
        body[1].temp_dest != 17 || body[2].op != OP_ADD ||
        body[3].op != OP_OVF_TRAP || body[3].temp_dest != 18) {
        fputs("DCE lost the guard or its operands, or retained the dead control\n", stderr);
        return 1;
    }
    puts("dce_overflow_guard_test OK");
    return 0;
}
