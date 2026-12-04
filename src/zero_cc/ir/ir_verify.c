/* IR verifier (-fverify-ir).  See ir_verify.h. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/vregs.h"

#define VERIFY_MAX_REPORTS 20

int ir_verify_enabled(void) {
    static int cached = -1;
    if (cached < 0) {
        const char *e = getenv("ZC_VERIFY_IR");
        cached = (e && *e && *e != '0') ? 1 : 0;
    }
    return cached;
}

/* A user temp (not a physical-register token, not the TEMP_NONE sentinel). */
static int is_user_temp(uint32_t t) {
    return t != TEMP_NONE && (t & 0x40000000u) == 0;
}

static int op_targets_label(uint16_t op) {
    if (op == OP_JMP_INDIRECT || op == OP_JMP_LABEL) return 0;
    return ir_op_has_flags((Opcode)op, IR_OPF_JMP | IR_OPF_CBRANCH);
}

int ir_verify(ZeroCCCompiler *c, const char *stage) {
    const Instr *buf = ir_get_buffer(c);
    size_t n = ir_get_count(c);
    if (!buf || n == 0) return 0;

    size_t ntemps = c->next_temp_id > 0 ? (size_t)c->next_temp_id : 0;
    unsigned char *defined = calloc(ntemps + 1, 1);
    unsigned char *label_seen = calloc(65536, 1);
    if (!defined || !label_seen) { free(defined); free(label_seen); return 0; }

    int bad = 0;
#define REPORT(i, ...) do { \
        if (bad < VERIFY_MAX_REPORTS) { \
            fprintf(stderr, "ir-verify[%s]: instr %zu (line %u): ", stage, (size_t)(i), buf[i].line); \
            fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
        bad++; } while (0)

    for (size_t i = 0; i < n; i++) {
        const Instr *in = &buf[i];
        if (in->op == OP_DEAD) continue;
        if (is_user_temp(in->temp_dest) && in->temp_dest < ntemps) defined[in->temp_dest] = 1;
        if (in->op == OP_LABEL) {
            if (label_seen[in->label_idx] == 1) REPORT(i, "label L%u defined twice", in->label_idx);
            label_seen[in->label_idx] = 1;
        }
    }
    for (size_t i = 0; i < n; i++) {
        const Instr *in = &buf[i];
        if (in->op == OP_DEAD || in->op == OP_NOP) continue;
        if (op_targets_label(in->op) && !label_seen[in->label_idx])
            REPORT(i, "%s targets undefined label L%u", ir_opcode_name((Opcode)in->op), in->label_idx);
        const uint32_t srcs[3] = { in->temp_src1, in->temp_src2, in->temp_dest };
        for (int k = 0; k < 3; k++) {
            uint32_t t = srcs[k];
            if (!is_user_temp(t)) continue;
            if (t >= ntemps) { REPORT(i, "%s: temp t%u is beyond next_temp_id %zu", ir_opcode_name((Opcode)in->op), t, ntemps); continue; }
            if (k < 2 && !defined[t]) REPORT(i, "%s: temp t%u is read but never written", ir_opcode_name((Opcode)in->op), t);
        }
    }
#undef REPORT
    free(defined);
    free(label_seen);
    if (bad) {
        fprintf(stderr, "ir-verify[%s]: %d problem(s)\n", stage, bad);
        if (getenv("ZC_VERIFY_IR_DUMP")) ir_dump(c, stderr);
        exit(70);
    }
    return 0;
}
