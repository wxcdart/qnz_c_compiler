/* IR verifier checks: canonical user-temp predicate, packed CALL arg-count
 * dests, and flow-sensitive (definite-assignment) definedness. */
#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"

#define NTEMPS 64

static int failures = 0;

static Instr mk(uint16_t op, uint32_t d, uint32_t s1, uint32_t s2, uint16_t lbl) {
    Instr in;
    memset(&in, 0, sizeof in);
    in.op = op;
    in.temp_dest = d;
    in.temp_src1 = s1;
    in.temp_src2 = s2;
    in.label_idx = lbl;
    in.flags_out = 0xFF;
    in.flags_in = 0xFF;
    return in;
}

static void check(const char *name, const Instr *buf, size_t n, int want) {
    int got = ir_verify_instrs(buf, n, NTEMPS, "test");
    if (got != want) {
        printf("  FAIL %s: want %d problem(s), got %d\n", name, want, got);
        failures++;
    } else {
        printf("  ok %s (%d)\n", name, got);
    }
}

int main(void) {
    printf("Testing IR verifier...\n");

    /* Temp ids 0-15 are not user temps (canonical zc_temp_is_user). */
    {
        Instr b[] = { mk(OP_ADD, 20, 8, TEMP_NONE, 0) };
        check("ids 0-15 are not user temps", b, 1, 0);
    }

    /* A CALL's packed arg count must not mark temp 16 "defined". */
    {
        Instr b[] = {
            mk(OP_CALL, 16, TEMP_NONE, TEMP_NONE, 0), /* 16-arg call */
            mk(OP_ADD, 21, 16, TEMP_NONE, 0),         /* reads never-written t16 */
        };
        check("CALL arg count is not a temp def", b, 2, 1);
    }
    {
        Instr b[] = {
            mk(OP_SYSCALL, 16, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_ADD, 21, 16, TEMP_NONE, 0),
        };
        check("SYSCALL arg count is not a temp def", b, 2, 1);
    }

    /* Flow-sensitive definedness: def later in linear order is not enough. */
    {
        Instr b[] = {
            mk(OP_ADD, 20, 21, TEMP_NONE, 0), /* reads t21 before its def */
            mk(OP_MOV_IMM, 21, TEMP_NONE, TEMP_NONE, 0),
        };
        check("read before write (linear)", b, 2, 1);
    }

    /* Loop with the init before the loop: no finding. */
    {
        Instr b[] = {
            mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 5),
            mk(OP_MOV_IMM, 22, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_ADD, 20, 20, 22, 0),
            mk(OP_JCOND, TEMP_NONE, 20, TEMP_NONE, 5),
        };
        check("loop with dominating init", b, 5, 0);
    }

    /* Loop whose only def is inside the body: first iteration reads an
     * undefined temp. */
    {
        Instr b[] = {
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 5),
            mk(OP_ADD, 20, 20, TEMP_NONE, 0),
            mk(OP_JCOND, TEMP_NONE, TEMP_NONE, TEMP_NONE, 5),
        };
        check("loop-carried def without init", b, 3, 1);
    }

    /* Def on only one branch path. */
    {
        Instr b[] = {
            mk(OP_MOV_IMM, 22, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_JCOND, TEMP_NONE, 22, TEMP_NONE, 7),
            mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 7),
            mk(OP_ADD, 21, 20, TEMP_NONE, 0),
        };
        check("def on one branch only", b, 5, 1);
    }

    /* Def on both branch paths: no finding. */
    {
        Instr b[] = {
            mk(OP_MOV_IMM, 22, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_JCOND, TEMP_NONE, 22, TEMP_NONE, 7),
            mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_JMP, TEMP_NONE, TEMP_NONE, TEMP_NONE, 9),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 7),
            mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 9),
            mk(OP_ADD, 21, 20, TEMP_NONE, 0),
        };
        check("def on both branches", b, 8, 0);
    }

    /* Unreachable code cannot execute; its reads are not findings. */
    {
        Instr b[] = {
            mk(OP_JMP, TEMP_NONE, TEMP_NONE, TEMP_NONE, 5),
            mk(OP_ADD, 21, 22, TEMP_NONE, 0), /* unreachable: reads t22 */
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 5),
            mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0),
        };
        check("unreachable block ignored", b, 4, 0);
    }

    /* OP_ASM packs its operand count into temp_dest (not a temp), and an
     * OP_ASM_ARG output operand defines its temp. */
    {
        Instr b[] = {
            mk(OP_ASM, 1, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_ASM_ARG, TEMP_NONE, 20, TEMP_NONE, 0), /* kind 0 = OUT_R */
            mk(OP_ADD, 21, 20, TEMP_NONE, 0),
        };
        check("asm output defines its temp", b, 3, 0);
    }
    {
        Instr b[] = {
            mk(OP_ASM, 1, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_ASM_ARG, TEMP_NONE, 20, TEMP_NONE, 0),
        };
        b[1].cond = 1; /* ZC_ASM_OP_IN_R: reads an undefined temp */
        check("asm input uses its temp", b, 2, 1);
    }

    /* Self-xor zeroing idiom: VXORPS v, v, v defines v without reading it. */
    {
        Instr b[] = {
            mk(OP_VXORPS, 23, 23, 23, 0),
            mk(OP_ADD, 21, 23, TEMP_NONE, 0),
        };
        check("self-xor zeroing is a pure def", b, 2, 0);
    }
    {
        Instr b[] = {
            mk(OP_VXORPS, 23, 23, TEMP_NONE, 0), /* not the idiom: reads t23 */
        };
        check("non-self xor still checked", b, 1, 1);
    }

    /* Bounds check still applies. */
    {
        Instr b[] = { mk(OP_ADD, 21, 9999, TEMP_NONE, 0) };
        check("temp beyond next_temp_id", b, 1, 1);
    }

    /* Duplicate and undefined labels still reported. */
    {
        Instr b[] = {
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 3),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 3),
        };
        check("duplicate label", b, 2, 1);
    }
    {
        Instr b[] = {
            mk(OP_MOV_IMM, 22, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_JCOND, TEMP_NONE, 22, TEMP_NONE, 12),
        };
        check("undefined label target", b, 2, 1);
    }

    /* SVE operand roles (Sprint 312): ST1/WHILELT define no temp; LD1/ADD define temp_dest. */
    {
        Instr b[] = {
            mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_MOV_IMM, 21, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_SVE_WHILELT, TEMP_NONE, 20, 21, 0), mk(OP_SVE_LD1, 22, 20, TEMP_NONE, 0),
            mk(OP_SVE_ADD, 23, 22, 22, 0), mk(OP_SVE_ST1, TEMP_NONE, 20, 23, 0),
        };
        check("well-formed SVE ops", b, 6, 0);
    }
    {
        Instr b[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_SVE_ST1, 30, 20, 20, 0) };
        check("SVE ST1 with a temp_dest", b, 2, 1);
    }
    {
        Instr b[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_SVE_LD1, TEMP_NONE, 20, TEMP_NONE, 0) };
        check("SVE LD1 without a temp_dest", b, 2, 1);
    }

    if (failures) {
        printf("IR verifier tests FAILED: %d\n", failures);
        return 1;
    }
    printf("All IR verifier tests passed!\n");
    return 0;
}
