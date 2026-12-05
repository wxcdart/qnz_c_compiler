/* mem2reg slot invalidation regression test.
 *
 * mem2reg forwards a tracked "slot holds temp" mapping across straight-line
 * code and rewrites a later stack load of that slot into OP_MOV_REG. Any
 * store that can alias the slot must invalidate the mapping. The pass's
 * invalidation set used to cover only IR_OPF_MEM_WRITE_BASIC | VL_MASK_STORE,
 * missing the x87 80-bit memory ops (FSTP_M64REAL/M80REAL), the
 * scatter/strided/SVE/RVV extended stores, and OP_STORE64 (store through a
 * pointer) - a load after one of those could forward a stale temp.
 *
 * This test builds the tiny IR sequence
 *     MOV_MEM [fp-8], r16      ; slot 1 <- user temp r16
 *     <clobber>                ; the store under test
 *     MOV r17, [fp-8]          ; stack load of slot 1
 * runs opt_promote_mem2reg, and checks whether the load was forwarded
 * (rewritten to OP_MOV_REG). A plain MOV_MEM store between (same slot)
 * is the positive control: forwarding must still happen.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/opt/opt_mem2reg.h"
#include "zero_cc/opt/cfg.h"

static int failures = 0;

/* Build the sequence, run the pass, return 1 if the load was forwarded. */
static int load_forwarded(Opcode clobber, int emit_clobber) {
    /* ZeroCCCompiler is ~50 MB (embedded arenas/caches): heap-allocate. */
    ZeroCCCompiler *c = calloc(1, sizeof(*c));
    if (!c) return -1;
    if (!ir_arena_init(&c->ir_arena, 64)) {
        fprintf(stderr, "ir_arena_init failed\n");
        free(c);
        return -1;
    }
    ir_emit(c, (Instr){.op = OP_MOV_MEM, .temp_dest = TEMP_NONE,
                       .temp_src1 = 16, .temp_src2 = TEMP_NONE, .imm64 = -8});
    if (emit_clobber) {
        if (clobber == OP_MOV_MEM)
            /* same-slot tracked store of another user temp: re-tracks. */
            ir_emit(c, (Instr){.op = OP_MOV_MEM, .temp_dest = TEMP_NONE,
                               .temp_src1 = 18, .temp_src2 = TEMP_NONE, .imm64 = -8});
        else
            ir_emit(c, (Instr){.op = clobber});
    }
    ir_emit(c, (Instr){.op = OP_MOV, .temp_dest = 17,
                       .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm64 = -8});
    opt_promote_mem2reg(c);
    Instr *ld = ir_get(c, emit_clobber ? 2 : 1);
    int fwd = ld && ld->op == OP_MOV_REG;
    ir_arena_free(&c->ir_arena);
    /* opt_promote_mem2reg builds the cached CFG; release it like
     * compiler_free does so LeakSanitizer stays quiet. */
    zero_cc_cfg_cache_free(&c->cfg_cache);
    free(c);
    return fwd;
}

static void expect(const char *name, Opcode clobber, int emit_clobber, int want_fwd) {
    int got = load_forwarded(clobber, emit_clobber);
    if (got != want_fwd) {
        printf("  FAIL %-28s forwarded=%d want %d\n", name, got, want_fwd);
        failures++;
    } else {
        printf("  ok   %-28s forwarded=%d\n", name, got);
    }
}

int main(void) {
    printf("mem2reg slot invalidation:\n");

    /* Positive control: nothing between store and load -> forward. */
    expect("no clobber", OP_DEAD, 0, 1);
    /* A tracked MOV_MEM store to the same slot re-tracks it -> forward. */
    expect("MOV_MEM same slot", OP_MOV_MEM, 1, 1);

    /* Stores that can alias the slot: forwarding must NOT happen. */
    expect("STORE_64 (basic)", OP_STORE_64, 1, 0);
    expect("STORE64 (pointer)", OP_STORE64, 1, 0);
    expect("FSTP_M64REAL (x87)", OP_FSTP_M64REAL, 1, 0);
    expect("FSTP_M80REAL (x87)", OP_FSTP_M80REAL, 1, 0);
    expect("V128_MASK_STORE (VL)", OP_V128_MASK_STORE, 1, 0);
    expect("V128_SCATTER", OP_V128_SCATTER, 1, 0);
    expect("V128_STORE_STRIDED", OP_V128_STORE_STRIDED, 1, 0);
    expect("SVE_ST1", OP_SVE_ST1, 1, 0);
    expect("RVV_VSE", OP_RVV_VSE, 1, 0);
    expect("VSTORESS_RAW", OP_VSTORESS_RAW, 1, 0);
    expect("STORE128", OP_STORE128, 1, 0);

    if (failures) {
        printf("mem2reg_slot_inval: %d FAILURES\n", failures);
        return 1;
    }
    printf("mem2reg_slot_inval: OK\n");
    return 0;
}
