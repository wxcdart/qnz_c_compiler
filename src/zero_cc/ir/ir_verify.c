/* IR verifier (-fverify-ir).  See ir_verify.h. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/vregs.h"

#define VERIFY_MAX_REPORTS 20
/* The flow analysis keeps two bitsets per basic block (block-local defs and
 * reaching definitions), each next_temp_id bits.  Past this budget the
 * definedness check falls back to whole-function definedness (with a note)
 * so a pathological function cannot exhaust memory. */
#define VERIFY_FLOW_MAX_BYTES ((size_t)64 * 1024 * 1024)

int ir_verify_enabled(void) {
    static int cached = -1;
    if (cached < 0) {
        const char *e = getenv("ZC_VERIFY_IR");
        cached = (e && *e && *e != '0') ? 1 : 0;
    }
    return cached;
}

/* Opcodes that pack their argument/operand count into temp_dest (remaining
 * args ride in OP_CALL_ARG / OP_ASM_ARG pseudo-instructions); temp_dest is
 * not a temp there. */
static int dest_is_arg_count(uint16_t op) {
    return op == OP_CALL || op == OP_SYSCALL || op == OP_CLONE || op == OP_ASM;
}

/* Self-xor zeroing idiom (VXORPS v, v, v zeroes the accumulator): a pure
 * definition, the inputs are not semantically read. */
static int is_self_zero(uint16_t op, const Instr *in) {
    if (op != OP_VXORPS && op != OP_V256_VXORPS && op != OP_V512_VXORPS) return 0;
    return in->temp_dest == in->temp_src1 && in->temp_src1 == in->temp_src2;
}

/* OP_ASM_ARG payload semantics (kind in ->cond, operand temp in ->temp_src1):
 * OUT_R defines the temp, IN_R uses it, INOUT_R does both, OUT_M/IN_M carry
 * an address temp that is read. */
static int asm_arg_uses(uint8_t kind) {
    return kind == ZC_ASM_OP_IN_R || kind == ZC_ASM_OP_INOUT_R ||
           kind == ZC_ASM_OP_OUT_M || kind == ZC_ASM_OP_IN_M;
}
static int asm_arg_defines(uint8_t kind) {
    return kind == ZC_ASM_OP_OUT_R || kind == ZC_ASM_OP_INOUT_R;
}

static int op_targets_label(uint16_t op) {
    if (op == OP_JMP_INDIRECT || op == OP_JMP_LABEL) return 0;
    return ir_op_has_flags((Opcode)op, IR_OPF_JMP | IR_OPF_CBRANCH);
}

static int bit_get(const uint64_t *bs, size_t i) { return (int)((bs[i >> 6] >> (i & 63)) & 1u); }
static void bit_set(uint64_t *bs, size_t i) { bs[i >> 6] |= (uint64_t)1 << (i & 63); }

/* SVE operand roles (Sprint 312). Predicates are not temps yet: PTRUE/PFALSE/
 * WHILELT and ST1 define no temp, every other OP_SVE_* defines temp_dest. pred_def
 * and pred_use record the implicit-predicate role for A2; no ordering check is
 * made because svbool_t is a plain value and the emitters materialize P0 themselves. */
static int sve_role(uint16_t op, int *pred_def, int *pred_use) {
    *pred_def = *pred_use = 0;
    switch ((Opcode)op) {
    case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT: *pred_def = 1; return 0;
    case OP_SVE_ST1: *pred_use = 1; return 0;
    case OP_SVE_PSTORE: *pred_use = 1; return 0;
    case OP_SVE_PLOAD: *pred_def = 1; return 0;
    case OP_SVE_LD1: case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV:
    case OP_SVE_CMP: case OP_SVE_ADDV: case OP_SVE_SMINV: case OP_SVE_SMAXV:
    case OP_SVE_FMINV: case OP_SVE_FMAXV: *pred_use = 1; return 1;
    case OP_SVE_CNT: case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR:
    case OP_SVE_QADD: case OP_SVE_QSUB: return 1;
    default: return -1;
    }
}

int ir_verify_instrs(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage) {
    if (!buf || n == 0) return 0;
    const size_t ntemps = next_temp_id > 0 ? (size_t)next_temp_id : 0;

    int bad = 0;
#define REPORT(i, ...) do { \
        if (bad < VERIFY_MAX_REPORTS) { \
            fprintf(stderr, "ir-verify[%s]: instr %zu (line %u): ", stage, (size_t)(i), buf[i].line); \
            fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
        bad++; } while (0)

    unsigned char *label_seen = calloc(65536, 1);
    int *label_block = malloc(65536 * sizeof(int));
    unsigned char *leader = calloc(n, 1);
    int *block_of = malloc(n * sizeof(int));
    if (!label_seen || !label_block || !leader || !block_of) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (size_t i = 0; i < 65536; i++) label_block[i] = -1;

    /* Pass 1: duplicate labels, block leaders. */
    leader[0] = 1;
    for (size_t i = 0; i < n; i++) {
        int pd, pu, r = sve_role(buf[i].op, &pd, &pu);
        if (r < 0) continue;
        int has = buf[i].temp_dest != TEMP_NONE;
        if (r && !has) REPORT(i, "%s: SVE op must define temp_dest", ir_opcode_name((Opcode)buf[i].op));
        if (!r && has) REPORT(i, "%s: SVE op defines no temp but temp_dest is set", ir_opcode_name((Opcode)buf[i].op));
    }
    for (size_t i = 0; i < n; i++) {
        const Instr *in = &buf[i];
        if (in->op == OP_DEAD) continue;
        if (in->op == OP_LABEL) {
            if (label_seen[in->label_idx]) REPORT(i, "label L%u defined twice", in->label_idx);
            label_seen[in->label_idx] = 1;
            leader[i] = 1;
        }
        if (i + 1 < n &&
            (in->op == OP_JMP_INDIRECT ||
             ir_op_has_flags((Opcode)in->op, IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_RET)))
            leader[i + 1] = 1;
    }

    int nblocks = 0;
    for (size_t i = 0; i < n; i++) {
        if (leader[i]) nblocks++;
        block_of[i] = nblocks - 1;
    }
    free(leader);

    size_t *blk_start = malloc((size_t)nblocks * sizeof(size_t));
    size_t *blk_end = malloc((size_t)nblocks * sizeof(size_t));
    if (!blk_start || !blk_end) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (size_t i = 0; i < n; i++) {
        if (i == 0 || block_of[i] != block_of[i - 1]) blk_start[block_of[i]] = i;
        blk_end[block_of[i]] = i;
    }
    for (size_t i = 0; i < n; i++)
        if (buf[i].op == OP_LABEL && label_block[buf[i].label_idx] < 0)
            label_block[buf[i].label_idx] = block_of[i];

    /* Successor edges (CSR).  An indirect jump may target any label. */
    int n_label_blocks = 0;
    for (size_t i = 0; i < n; i++)
        if (buf[i].op == OP_LABEL) n_label_blocks++;
    int *label_blocks = malloc((size_t)(n_label_blocks ? n_label_blocks : 1) * sizeof(int));
    if (!label_blocks) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    n_label_blocks = 0;
    for (size_t i = 0; i < n; i++)
        if (buf[i].op == OP_LABEL) label_blocks[n_label_blocks++] = block_of[i];

    size_t *succ_off = calloc((size_t)nblocks + 1, sizeof(size_t));
    if (!succ_off) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (int b = 0; b < nblocks; b++) {
        const Instr *e = &buf[blk_end[b]];
        size_t cnt = 0;
        if (e->op == OP_JMP_INDIRECT) cnt = (size_t)n_label_blocks;
        else if (ir_op_has_flags((Opcode)e->op, IR_OPF_CBRANCH)) {
            cnt = (label_block[e->label_idx] >= 0) ? 1 : 0;
            if (b + 1 < nblocks) cnt++;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_JMP)) {
            cnt = (label_block[e->label_idx] >= 0) ? 1 : 0;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_RET)) {
            cnt = 0;
        } else if (b + 1 < nblocks) cnt = 1;
        /* asm-goto: edges to each OP_ASM_LABEL target mid-block */
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *a = &buf[i];
            if (a->op != OP_ASM || !((a->cond >> 1) & 1)) continue;
            size_t ops = a->temp_dest > 16 ? 16 : a->temp_dest;
            size_t nlbl = a->width > 8 ? 8 : a->width;
            for (size_t g = 0; g < nlbl; g++) {
                size_t idx = i + 1 + ops + g;
                if (idx < n && buf[idx].op == OP_ASM_LABEL &&
                    label_block[buf[idx].label_idx] >= 0) cnt++;
            }
        }
        succ_off[b + 1] = succ_off[b] + cnt;
    }
    int *succ = malloc((succ_off[nblocks] ? succ_off[nblocks] : 1) * sizeof(int));
    if (!succ) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (int b = 0; b < nblocks; b++) {
        const Instr *e = &buf[blk_end[b]];
        size_t at = succ_off[b];
        if (e->op == OP_JMP_INDIRECT) {
            for (int k = 0; k < n_label_blocks; k++) succ[at++] = label_blocks[k];
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_CBRANCH)) {
            if (label_block[e->label_idx] >= 0) succ[at++] = label_block[e->label_idx];
            if (b + 1 < nblocks) succ[at++] = b + 1;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_JMP)) {
            if (label_block[e->label_idx] >= 0) succ[at++] = label_block[e->label_idx];
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_RET)) {
            /* no successors */
        } else if (b + 1 < nblocks) succ[at++] = b + 1;
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *a = &buf[i];
            if (a->op != OP_ASM || !((a->cond >> 1) & 1)) continue;
            size_t ops = a->temp_dest > 16 ? 16 : a->temp_dest;
            size_t nlbl = a->width > 8 ? 8 : a->width;
            for (size_t g = 0; g < nlbl; g++) {
                size_t idx = i + 1 + ops + g;
                if (idx < n && buf[idx].op == OP_ASM_LABEL &&
                    label_block[buf[idx].label_idx] >= 0)
                    succ[at++] = label_block[buf[idx].label_idx];
            }
        }
    }

    /* Reachability from the entry block; unreachable code is not checked for
     * definedness (it cannot execute) and does not constrain reachable code. */
    unsigned char *reach = calloc((size_t)nblocks, 1);
    int *queue = malloc((size_t)nblocks * sizeof(int));
    if (!reach || !queue) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    size_t qh = 0, qt = 0;
    reach[0] = 1; queue[qt++] = 0;
    while (qh < qt) {
        int b = queue[qh++];
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (!reach[succ[s]]) { reach[succ[s]] = 1; queue[qt++] = succ[s]; }
    }
    free(queue);

    /* Predecessor lists (reachable endpoints only). */
    size_t *pred_off = calloc((size_t)nblocks + 1, sizeof(size_t));
    if (!pred_off) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (reach[succ[s]]) pred_off[succ[s] + 1]++;
    }
    for (int b = 0; b < nblocks; b++) pred_off[b + 1] += pred_off[b];
    int *pred = malloc((pred_off[nblocks] ? pred_off[nblocks] : 1) * sizeof(int));
    size_t *pred_fill = calloc((size_t)nblocks, sizeof(size_t));
    if (!pred || !pred_fill) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (reach[succ[s]]) pred[pred_off[succ[s]] + pred_fill[succ[s]]++] = b;
    }
    free(pred_fill);

    /* Definite-assignment analysis: OUT[b] = defs[b] u intersection of
     * OUT[pred]; a read of a temp not in the reaching set is reported. */
    const size_t nwords = (ntemps + 63) / 64;
    const int flow_ok = nwords > 0 &&
        (size_t)nblocks * nwords * 2 * sizeof(uint64_t) <= VERIFY_FLOW_MAX_BYTES;
    uint64_t *defs = NULL, *out = NULL, *anydef = NULL, *local = NULL;
    if (flow_ok) {
        defs = calloc((size_t)nblocks * nwords, sizeof(uint64_t));
        out = malloc((size_t)nblocks * nwords * sizeof(uint64_t));
        local = malloc(nwords * sizeof(uint64_t));
        /* Definite assignment is a must-analysis: iterate DOWN from TOP
         * (everything defined) to the greatest fixed point.  Starting from
         * empty would drop loop-carried definitions at back-edge merges. */
        if (out) memset(out, 0xFF, (size_t)nblocks * nwords * sizeof(uint64_t));
    }
    anydef = calloc(nwords ? nwords : 1, sizeof(uint64_t));
    if ((flow_ok && (!defs || !out || !local)) || !anydef) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    if (!flow_ok && nwords > 0)
        fprintf(stderr, "ir-verify-note[%s]: function too large for flow analysis; "
                "definedness check is whole-function only\n", stage);

    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_DEAD || in->op == OP_NOP) continue;
            if (in->op == OP_ASM_ARG && asm_arg_defines(in->cond) &&
                zc_temp_is_user(in->temp_src1) && in->temp_src1 < ntemps) {
                bit_set(anydef, in->temp_src1);
                if (flow_ok) bit_set(defs + (size_t)b * nwords, in->temp_src1);
            }
            uint32_t t = in->temp_dest;
            if (zc_temp_is_user(t) && !dest_is_arg_count(in->op) && t < ntemps) {
                bit_set(anydef, t);
                if (flow_ok) bit_set(defs + (size_t)b * nwords, t);
            }
        }
    }

    if (flow_ok) {
        int changed = 1;
        while (changed) {
            changed = 0;
            for (int b = 0; b < nblocks; b++) {
                if (!reach[b]) continue;
                uint64_t *outb = out + (size_t)b * nwords;
                /* local = intersection of reachable preds' OUT; the entry
                 * block has an implicit empty incoming set (first entry
                 * provides no definitions). */
                int first = (b == 0) ? 0 : 1;
                if (b == 0) memset(local, 0, nwords * sizeof(uint64_t));
                for (size_t p = pred_off[b]; p < pred_off[b + 1]; p++) {
                    const uint64_t *outp = out + (size_t)pred[p] * nwords;
                    if (first) { memcpy(local, outp, nwords * sizeof(uint64_t)); first = 0; }
                    else for (size_t w = 0; w < nwords; w++) local[w] &= outp[w];
                }
                if (first) memset(local, 0, nwords * sizeof(uint64_t));
                const uint64_t *defsb = defs + (size_t)b * nwords;
                for (size_t w = 0; w < nwords; w++) {
                    uint64_t v = local[w] | defsb[w];
                    if (v != outb[w]) { outb[w] = v; changed = 1; }
                }
            }
        }
    }

    /* Per-instruction checks. */
    for (int b = 0; b < nblocks; b++) {
        if (flow_ok) {
            if (!reach[b]) continue;
            int first = (b == 0) ? 0 : 1;
            if (b == 0) memset(local, 0, nwords * sizeof(uint64_t));
            for (size_t p = pred_off[b]; p < pred_off[b + 1]; p++) {
                const uint64_t *outp = out + (size_t)pred[p] * nwords;
                if (first) { memcpy(local, outp, nwords * sizeof(uint64_t)); first = 0; }
                else for (size_t w = 0; w < nwords; w++) local[w] &= outp[w];
            }
            if (first) memset(local, 0, nwords * sizeof(uint64_t));
        }
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_DEAD || in->op == OP_NOP) continue;
            if (op_targets_label(in->op) && !label_seen[in->label_idx])
                REPORT(i, "%s targets undefined label L%u", ir_opcode_name((Opcode)in->op), in->label_idx);
            if (in->op == OP_ASM_ARG) {
                /* kind-carrying payload: temp_src1 semantics depend on kind */
                uint32_t t = in->temp_src1;
                if (zc_temp_is_user(t)) {
                    if (t >= ntemps)
                        REPORT(i, "ASM_ARG: temp t%u is beyond next_temp_id %zu", t, ntemps);
                    else if (asm_arg_uses(in->cond) && flow_ok && !bit_get(local, t)) {
                        if (bit_get(anydef, t))
                            REPORT(i, "ASM_ARG: temp t%u is read before being written on every path", t);
                        else
                            REPORT(i, "ASM_ARG: temp t%u is read but never written", t);
                    } else if (asm_arg_uses(in->cond) && !flow_ok && !bit_get(anydef, t)) {
                        REPORT(i, "ASM_ARG: temp t%u is read but never written", t);
                    }
                    if (asm_arg_defines(in->cond) && t < ntemps && flow_ok) bit_set(local, t);
                }
                continue;
            }
            const uint32_t srcs[2] = { in->temp_src1, in->temp_src2 };
            for (int k = 0; k < 2 && !is_self_zero(in->op, in); k++) {
                uint32_t t = srcs[k];
                if (!zc_temp_is_user(t)) continue;
                if (t >= ntemps) { REPORT(i, "%s: temp t%u is beyond next_temp_id %zu", ir_opcode_name((Opcode)in->op), t, ntemps); continue; }
                if (flow_ok) {
                    if (!bit_get(local, t)) {
                        if (bit_get(anydef, t))
                            REPORT(i, "%s: temp t%u is read before being written on every path", ir_opcode_name((Opcode)in->op), t);
                        else
                            REPORT(i, "%s: temp t%u is read but never written", ir_opcode_name((Opcode)in->op), t);
                    }
                } else if (!bit_get(anydef, t)) {
                    REPORT(i, "%s: temp t%u is read but never written", ir_opcode_name((Opcode)in->op), t);
                }
            }
            uint32_t t = in->temp_dest;
            if (!zc_temp_is_user(t) || dest_is_arg_count(in->op)) continue;
            if (t >= ntemps) { REPORT(i, "%s: temp t%u is beyond next_temp_id %zu", ir_opcode_name((Opcode)in->op), t, ntemps); continue; }
            if (flow_ok) bit_set(local, t);
        }
    }
#undef REPORT
    free(label_seen);
    free(label_block);
    free(block_of);
    free(blk_start);
    free(blk_end);
    free(label_blocks);
    free(succ_off);
    free(succ);
    free(reach);
    free(pred_off);
    free(pred);
    free(defs);
    free(out);
    free(anydef);
    free(local);
    return bad;
}

int ir_verify(ZeroCCCompiler *c, const char *stage) {
    const Instr *buf = ir_get_buffer(c);
    size_t n = ir_get_count(c);
    if (!buf || n == 0) return 0;
    uint32_t ntemps = c->ir.next_temp_id > 0 ? (uint32_t)c->ir.next_temp_id : 0;
    int bad = ir_verify_instrs(buf, n, ntemps, stage);
    if (bad) {
        fprintf(stderr, "ir-verify[%s]: %d problem(s)\n", stage, bad);
        if (getenv("ZC_VERIFY_IR_DUMP")) ir_dump(c, stderr);
        exit(70);
    }
    return 0;
}
