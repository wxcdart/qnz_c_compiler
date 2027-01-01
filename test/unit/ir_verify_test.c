/* IR verifier checks: canonical user-temp predicate, packed CALL arg-count
 * dests, and flow-sensitive (definite-assignment) definedness. */
#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/opt/opt_dce.h"
#include "zero_cc/types/types.h"

#define NTEMPS 64

static int failures = 0;

static void vcheck(const char *name, int ok) {
    if (!ok) { printf("  FAIL %s\n", name); failures++; }
    else printf("  ok %s\n", name);
}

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

    /* zc_ir_verify (Sprint 406): records instead of printing or exiting. */
    {
        ZcIrDiag items[8];
        ZcIrDiagList l = { items, 8, 0, 0, 0, 0, 0, 0 };
        ZcIrVerifyOpts o = { NTEMPS, ZC_VMODE_INTERNAL, 0, 0, 0, 0 };
        Instr clean[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_ADD, 21, 20, 20, 0) };
        vcheck("zc_ir_verify rejects NULL options", zc_ir_verify(clean, 2, NULL, &l) < 0);
        vcheck("zc_ir_verify clean returns 0", zc_ir_verify(clean, 2, &o, &l) == 0 && l.count == 0 && l.total_errors == 0);

        Instr undef[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_JMP, TEMP_NONE, TEMP_NONE, TEMP_NONE, 9) };
        undef[1].line = 42;
        int r = zc_ir_verify(undef, 2, &o, &l);
        vcheck("undefined label: rc 1, one record", r == 1 && l.count == 1 && l.total_errors == 1);
        vcheck("undefined label: check_id", l.items[0].check_id == ZC_V_LABEL_UNDEFINED);
        vcheck("undefined label: index, opcode, line", l.items[0].instr_index == 1 && l.items[0].opcode_id == OP_JMP &&
               l.items[0].opcode_name && strcmp(l.items[0].opcode_name, "JMP") == 0 && l.items[0].line == 42);
        vcheck("undefined label: message", strstr(l.items[0].message, "undefined label L9") != NULL);

        Instr dup[] = { mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 3), mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 3) };
        r = zc_ir_verify(dup, 2, &o, &l);
        vcheck("duplicate label: check_id and index", r == 1 && l.items[0].check_id == ZC_V_LABEL_DUP && l.items[0].instr_index == 1);

        Instr nw[] = { mk(OP_ADD, 21, 30, 31, 0) };
        r = zc_ir_verify(nw, 1, &o, &l);
        vcheck("never written: two records, slots src1 and src2", r == 1 && l.count == 2 &&
               l.items[0].check_id == ZC_V_TEMP_NEVER_WRITTEN && l.items[0].slot == ZC_VSLOT_SRC1 &&
               l.items[1].check_id == ZC_V_TEMP_NEVER_WRITTEN && l.items[1].slot == ZC_VSLOT_SRC2);

        Instr bey[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_MOV, NTEMPS + 5, 20, TEMP_NONE, 0) };
        r = zc_ir_verify(bey, 2, &o, &l);
        vcheck("temp beyond next_temp_id: dest slot", r == 1 && l.items[0].check_id == ZC_V_TEMP_BEYOND && l.items[0].slot == ZC_VSLOT_DEST);

        Instr sve[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_SVE_LD1, TEMP_NONE, 20, TEMP_NONE, 0) };
        r = zc_ir_verify(sve, 2, &o, &l);
        vcheck("SVE must define: check_id", r == 1 && l.items[0].check_id == ZC_V_SVE_MUST_DEFINE);

        /* Many errors: total counts all, storage stops at max_errors. */
        Instr many[10];
        for (int i = 0; i < 10; i++) many[i] = mk(OP_ADD, 21, 30 + i, TEMP_NONE, 0);
        o.max_errors = 3;
        r = zc_ir_verify(many, 10, &o, &l);
        vcheck("max_errors caps storage, not the count", r == 1 && l.count == 3 && l.total_errors == 10);
        o.max_errors = 0;
        ZcIrDiagList small = { items, 2, 0, 0, 0, 0, 0, 0 };
        r = zc_ir_verify(many, 10, &o, &small);
        vcheck("list capacity caps storage", r == 1 && small.count == 2 && small.total_errors == 10);

        /* Limits are internal failures (-1) with one record, not errors. */
        o.max_instrs = 5;
        r = zc_ir_verify(many, 10, &o, &l);
        vcheck("max_instrs: rc -1, ZC_V_LIMIT", r == -1 && l.count == 1 && l.items[0].check_id == ZC_V_LIMIT);
        o.max_instrs = 0; o.max_temps = 10;
        r = zc_ir_verify(clean, 2, &o, &l);
        vcheck("max_temps: rc -1, ZC_V_LIMIT", r == -1 && l.items[0].check_id == ZC_V_LIMIT);
        o.max_temps = 0; o.max_labels = 4;
        Instr lr[] = { mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 7) };
        r = zc_ir_verify(lr, 1, &o, &l);
        vcheck("max_labels: label beyond limit", r == 1 && l.items[0].check_id == ZC_V_LABEL_RANGE);

        /* The wrapper agrees with the core on the count. */
        o.max_labels = 0;
        vcheck("wrapper count equals core total", (size_t)ir_verify_instrs(many, 10, NTEMPS, "test") == 10);
    }

    /* Operand shape (Sprint 408): AOT_FULL checks the signature table,
     * INTERNAL does not. */
    {
        ZcIrDiag items[8];
        ZcIrDiagList l = { items, 8, 0, 0, 0, 0, 0, 0 };
        ZcIrVerifyOpts in = { NTEMPS, ZC_VMODE_INTERNAL, 0, 0, 0, 0 };
        ZcIrVerifyOpts aot = { NTEMPS, ZC_VMODE_AOT_FULL, 0, 0, 0, 0 };
        ZcIrVerifyOpts hv1 = { NTEMPS, ZC_VMODE_HOSTED_V1, 0, 0, 0, 0 };
        Instr miss[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_ADD, 21, 20, TEMP_NONE, 0) };
        vcheck("shape: ADD without src2 passes in INTERNAL", zc_ir_verify(miss, 2, &in, &l) == 0);
        int r = zc_ir_verify(miss, 2, &aot, &l);
        vcheck("shape: ADD without src2 fails in AOT_FULL", r == 1 && l.count == 1 &&
               l.items[0].check_id == ZC_V_OPERAND_MISSING && l.items[0].slot == ZC_VSLOT_SRC2 &&
               l.items[0].instr_index == 1 && strcmp(l.items[0].opcode_name, "ADD") == 0);
        Instr extra[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_ADD, 21, 20, 20, 0),
                          mk(OP_NEG, 22, 20, 20, 0) };
        r = zc_ir_verify(extra, 3, &aot, &l);
        vcheck("shape: NEG with a src2 fails in AOT_FULL", r == 1 && l.items[0].check_id == ZC_V_OPERAND_UNEXPECTED &&
               l.items[0].slot == ZC_VSLOT_SRC2 && l.items[0].instr_index == 2);
        Instr bad[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0) };
        bad[0].op = 60000;
        r = zc_ir_verify(bad, 1, &aot, &l);
        vcheck("shape: opcode id beyond OP__COUNT", r == 1 && l.items[0].check_id == ZC_V_OP_RANGE && l.items[0].opcode_name == NULL);
        Instr c3[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_CALL, 3, 20, 20, 0) };
        r = zc_ir_verify(c3, 2, &aot, &l);
        vcheck("call: 3 args with no CALL_ARG fails", r == 1 && l.items[0].check_id == ZC_V_CALL_ARGS && l.items[0].instr_index == 1);
        Instr c3ok[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_CALL, 3, 20, 20, 0),
                         mk(OP_CALL_ARG, TEMP_NONE, 20, TEMP_NONE, 0) };
        vcheck("call: 3 args with one CALL_ARG passes", zc_ir_verify(c3ok, 3, &aot, &l) == 0);
        Instr orph[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_CALL_ARG, TEMP_NONE, 20, TEMP_NONE, 0) };
        r = zc_ir_verify(orph, 2, &aot, &l);
        vcheck("call: orphan CALL_ARG fails", r == 1 && l.items[0].check_id == ZC_V_CALL_ARG_ORPHAN && l.items[0].instr_index == 1);
        vcheck("call: orphan CALL_ARG passes in INTERNAL", zc_ir_verify(orph, 2, &in, &l) == 0);
        Instr pu[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_PUSH, TEMP_NONE, 20, TEMP_NONE, 0), mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        vcheck("hosted: PUSH is allowed in AOT_FULL", zc_ir_verify(pu, 3, &aot, &l) == 0);
        r = zc_ir_verify(pu, 3, &hv1, &l);
        vcheck("hosted: PUSH is outside the HOSTED_V1 subset", r == 1 && l.items[0].check_id == ZC_V_OP_NOT_IN_MODE && l.items[0].instr_index == 1);
        Instr fo[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0) };
        r = zc_ir_verify(fo, 1, &hv1, &l);
        vcheck("hosted: falling off the end fails", r == 1 && l.items[0].check_id == ZC_V_FALLS_OFF_END);
        vcheck("hosted: falling off the end passes in AOT_FULL", zc_ir_verify(fo, 1, &aot, &l) == 0);
        Instr fo2[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        vcheck("hosted: MOV_IMM then RET passes", zc_ir_verify(fo2, 2, &hv1, &l) == 0);
        Instr movreg[] = { mk(OP_MOV_REG, 20, TEMP_NONE, TEMP_NONE, 0) };
        vcheck("shape: MOV_REG without src1 is allowed (pr68249)", zc_ir_verify(movreg, 1, &aot, &l) == 0);
        Instr okc[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0), mk(OP_ADD, 21, 20, 20, 0) };
        vcheck("shape: well-formed code passes in AOT_FULL", zc_ir_verify(okc, 2, &aot, &l) == 0);
        /* Sprint 641: HOSTED_V1 payload encodings. */
        Instr badcc[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
                          mk(OP_CMP_ZERO, TEMP_NONE, 20, TEMP_NONE, 0),
                          mk(OP_COND_SET, 21, TEMP_NONE, TEMP_NONE, 0),
                          mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        badcc[2].cond = 9;
        r = zc_ir_verify(badcc, 4, &hv1, &l);
        vcheck("hosted: COND_SET cond out of range", r == 1 && l.items[0].check_id == ZC_V_COND_RANGE);
        Instr badwidth[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
                             mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        badwidth[0].width = 4;
        r = zc_ir_verify(badwidth, 2, &hv1, &l);
        vcheck("hosted: width mark on MOV_IMM", r == 1 && l.items[0].check_id == ZC_V_WIDTH_RANGE);
        Instr badcall[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
                            mk(OP_CALL, 3, 20, 20, 0),
                            mk(OP_CALL_ARG, TEMP_NONE, 20, TEMP_NONE, 0),
                            mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        badcall[1].imm = 3;
        badcall[1].imm64 = (int64_t)(uintptr_t)"helper";
        badcall[2].imm = 7;
        r = zc_ir_verify(badcall, 4, &hv1, &l);
        vcheck("hosted: CALL_ARG stream index out of sequence",
               r == 1 && l.items[0].check_id == ZC_V_IMM_RANGE && l.items[0].instr_index == 2);
        badcall[2].imm = 2;
        badcall[1].alias_group = 1;
        r = zc_ir_verify(badcall, 4, &hv1, &l);
        vcheck("hosted: alias_group on CALL is an internal flag, not noalias",
               r == 1 && l.items[0].check_id == ZC_V_IMM_RANGE);
        badcall[1].alias_group = 0;
        badcall[1].imm64 = 0;
        r = zc_ir_verify(badcall, 4, &hv1, &l);
        vcheck("hosted: CALL symbol immediate must be a name",
               r == 1 && l.items[0].check_id == ZC_V_SYMBOL);
    }

    /* Address-taken labels (Sprint 413): an indirect jump reaches only labels whose
     * address is taken, not every label. */
    {
        ZcIrDiag items[8];
        ZcIrDiagList l = { items, 8, 0, 0, 0, 0, 0, 0 };
        static uint8_t marks[65536];
        ZcIrVerifyOpts all = { NTEMPS, ZC_VMODE_AOT_FULL, 0, 0, 0, 0, NULL };
        ZcIrVerifyOpts at = { NTEMPS, ZC_VMODE_AOT_FULL, 0, 0, 0, 0, marks };
        Instr ai[] = {
            mk(OP_LEA_LABEL, 20, TEMP_NONE, TEMP_NONE, 1), mk(OP_JMP_INDIRECT, TEMP_NONE, 20, TEMP_NONE, 0),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 1), mk(OP_MOV_IMM, 21, TEMP_NONE, TEMP_NONE, 0),
            mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 2), mk(OP_ADD, 22, 21, 21, 0),
            mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0),
        };
        int r = zc_ir_verify(ai, 7, &all, &l);
        vcheck("indirect jump: no table, every label is a target (L2 entered with t21 unset)",
               r == 1 && l.items[0].check_id == ZC_V_TEMP_READ_BEFORE_WRITE);
        vcheck("indirect jump: only the LEA_LABEL target is entered, so L2 is clean", zc_ir_verify(ai, 7, &at, &l) == 0);
        marks[2] = 1;
        r = zc_ir_verify(ai, 7, &at, &l);
        vcheck("indirect jump: a marked label (static table) is a target again", r == 1 && l.items[0].check_id == ZC_V_TEMP_READ_BEFORE_WRITE);
    }

    /* Sprint 1506 (Joint 6.2): REG_FLAGS != FLAGS_NONE, verifier flags range,
     * and flag_dce killing dead CMP across intervening FLAGS_NONE ops while
     * keeping live CMP before COND_SET / JCOND. */
    {
        vcheck("REG_FLAGS is distinct from FLAGS_NONE and zero",
               REG_FLAGS != FLAGS_NONE && REG_FLAGS != 0 && REG_FLAGS != 0xFE);
        ZcIrDiag items[8];
        ZcIrDiagList l = { items, 8, 0, 0, 0, 0, 0, 0 };
        ZcIrVerifyOpts aot = { NTEMPS, ZC_VMODE_AOT_FULL, 0, 0, 0, 0, NULL };
        ZcIrVerifyOpts hv1 = { NTEMPS, ZC_VMODE_HOSTED_V1, 0, 0, 0, 0, NULL };
        Instr badf[] = { mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0),
                         mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0) };
        badf[0].flags_out = 42;
        vcheck("flags: invalid sentinel rejected in AOT_FULL",
               zc_ir_verify(badf, 2, &aot, &l) == 1 && l.items[0].check_id == ZC_V_FLAGS_RANGE);
        badf[0].flags_out = 0xFE;
        vcheck("flags: legacy 0xFE rejected in AOT_FULL (retired Sprint 1541)",
               zc_ir_verify(badf, 2, &aot, &l) == 1 && l.items[0].check_id == ZC_V_FLAGS_RANGE);
        vcheck("flags: legacy 0xFE rejected in HOSTED_V1",
               zc_ir_verify(badf, 2, &hv1, &l) == 1 && l.items[0].check_id == ZC_V_FLAGS_RANGE);
        badf[0].flags_out = REG_FLAGS;
        vcheck("flags: REG_FLAGS accepted in HOSTED_V1",
               zc_ir_verify(badf, 2, &hv1, &l) == 0);

        ZeroCCCompiler *cc = (ZeroCCCompiler *)calloc(1, sizeof(*cc));
        vcheck("alloc compiler for flag_dce test", cc != NULL);
        if (cc) {
            ir_arena_init(&cc->ir.arena, 32);
            ir_emit(cc, mk(OP_MOV_IMM, 20, TEMP_NONE, TEMP_NONE, 0));
            Instr cmp_dead = mk(OP_CMP_ZERO, TEMP_NONE, 20, TEMP_NONE, 0);
            cmp_dead.flags_out = REG_FLAGS;
            ir_emit(cc, cmp_dead);
            ir_emit(cc, mk(OP_ADD, 21, 20, 20, 0));
            Instr cmp_live = mk(OP_CMP_ZERO, TEMP_NONE, 21, TEMP_NONE, 0);
            cmp_live.flags_out = REG_FLAGS;
            ir_emit(cc, cmp_live);
            ir_emit(cc, mk(OP_ADD, 22, 21, 21, 0));
            Instr jc = mk(OP_JCOND, TEMP_NONE, TEMP_NONE, TEMP_NONE, 1);
            jc.flags_in = REG_FLAGS;
            ir_emit(cc, jc);
            ir_emit(cc, mk(OP_LABEL, TEMP_NONE, TEMP_NONE, TEMP_NONE, 1));
            ir_emit(cc, mk(OP_RET, TEMP_NONE, TEMP_NONE, TEMP_NONE, 0));
            opt_flag_dce(cc);
            vcheck("flag_dce kills dead CMP before intervening FLAGS_NONE op",
                   ir_get(cc, 1)->op == OP_DEAD);
            vcheck("flag_dce preserves live CMP reaching JCOND across FLAGS_NONE op",
                   ir_get(cc, 3)->op == OP_CMP_ZERO);
            ir_arena_free(&cc->ir.arena);
            free(cc);
        }
    }

    if (failures) {
        printf("IR verifier tests FAILED: %d\n", failures);
        return 1;
    }
    printf("All IR verifier tests passed!\n");
    return 0;
}
