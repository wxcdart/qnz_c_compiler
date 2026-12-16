/* PASS: fmul_isolate   FILE: src/zero_cc/opt/opt_fmul_isolate.c
 * Renames a proven single-use same-block scalar double load and its
 * scalar multiply first-operand use onto a fresh tagged temp. Runs once
 * per function after the optimizer pipeline and before live-range
 * computation; it is not in the pass table.
 * REQUIRES:   a buildable CFG and supported operand/control-flow forms;
 *             x86-64 -O2/-O3 only.
 * PRESERVES:  instruction order, opcodes and block structure. Only the
 *             destination temp of the proven load and the src1 temp of
 *             its multiply change; unrelated uses of the recycled id
 *             keep it.
 * REFUSES:    any load whose reaching uses are not exactly one same-
 *             block OP_FMUL src1 read observing this definition, whose
 *             multiply redefines the load temp, or an exhausted temp-id
 *             budget (remaining loads are simply left packed).
 * ASSUMES:    a same-block definition that textually precedes its sole
 *             use is re-executed before that use on any block re-entry,
 *             so the renamed value always observes the renamed load.
 * GATES:      make test, make test-opt, test/jit/fmul_src1_hint.c.
 */

#include <stdlib.h>

#include "zero_cc/opt/opt_fmul_isolate.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"

/* The reaching-use walker handles ordinary operands and selected packed
 * operands. Refuse unmodeled control-flow edges, asm effects, and forms
 * whose temp_dest is read where the walker would treat it as a kill. */
static bool fmul_isolate_unsupported(Opcode op) {
    return ir_op_has_flags(op, IR_OPF_SETJMP | IR_OPF_NLGOTO | IR_OPF_ASM) ||
           op == OP_JMP_INDIRECT || op == OP_JMP_LABEL ||
           op == OP_V128_SCATTER || op == OP_RVV_VSSE || op == OP_RVV_VSUXEI;
}

size_t opt_fmul_isolate_single_use_loads(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2)
        return 0;
    const size_t count = ir_get_count(c);
    const uint32_t temp_limit = 65536; /* regalloc temp map and tag table */
    const uint32_t top = (uint32_t)c->ir.next_temp_id;
    if (!count || top <= VREG_USER_START || top >= temp_limit) return 0;

    bool has_mul = false, has_load = false;
    for (size_t i = 0; i < count; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || fmul_isolate_unsupported(ins->op)) return 0;
        has_mul |= ins->op == OP_FMUL;
        has_load |= ins->op == OP_VLOADSD;
    }
    if (!has_mul || !has_load || !cfg_build(c)) return 0;

    /* Only separate a reused ID. A lifetime with one definition can
     * already use the existing hint without changing temp packing. The
     * tally is just a prefilter; the CFG walk is the safety proof. */
    uint8_t *defs = calloc(top, sizeof(*defs));
    if (!defs) return 0;
    for (size_t i = 0; i < count; i++) {
        const Instr *ins = ir_get(c, i);
        uint32_t t = ins->temp_dest;
        if (t >= VREG_USER_START && t < top &&
            ins->op != OP_NOP && ins->op != OP_DEAD && ins->op != OP_OVF_TRAP &&
            !ir_op_has_flags(ins->op, IR_OPF_CALL) &&
            defs[t] < UINT8_MAX) defs[t]++;
    }

    size_t rewrites = 0;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    for (int b = 0; b < cfg->block_count; b++) {
        const ZeroCCBlock *blk = &cfg->blocks[b];
        if (!blk->reachable) continue;
        for (size_t i = blk->start; i < blk->end; i++) {
            Instr *load = ir_get(c, i);
            if (load->op != OP_VLOADSD) continue;
            uint32_t t = load->temp_dest;
            if (t < VREG_USER_START || t >= top || defs[t] < 2) continue;

            /* Find the only allowed first ordinary reference locally.
             * Then check all paths, including packed uses and backedges. */
            size_t j = i + 1;
            for (; j < blk->end; j++) {
                const Instr *ins = ir_get(c, j);
                if (ins->op != OP_NOP && ins->op != OP_DEAD &&
                    (ins->temp_dest == t || ins->temp_src1 == t || ins->temp_src2 == t)) break;
            }
            if (j == blk->end) continue;
            Instr *mul = ir_get(c, j);
            if (mul->op != OP_FMUL || mul->temp_src1 != t ||
                mul->temp_src2 == t || mul->temp_dest == t) continue;
            size_t use_idx;
            if (cfg_temp_reaching_use_count(c, i, t, &use_idx, NULL) != 1 || use_idx != j)
                continue;

            if ((uint32_t)c->ir.next_temp_id >= temp_limit) goto done;
            uint32_t fresh = (uint32_t)zc_alloc_temp(c);
            zc_temp_tag_set(c, fresh, ZC_TAG_FLOAT(ZC_TAGW_8));
            load->temp_dest = fresh;
            mul->temp_src1 = fresh;
            defs[t]--;
            rewrites++;
        }
    }
done:
    free(defs);
    return rewrites;
}
