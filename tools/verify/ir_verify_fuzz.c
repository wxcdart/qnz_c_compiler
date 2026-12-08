/* Mutation fuzz for zc_ir_verify (Sprint 415, V6).  Builds random and mutated
 * IR buffers, runs the verifier in every mode with random limits, and checks
 * what must hold for any input: no crash or sanitizer report, a return of -1,
 * 0 or 1, records within the list capacity, total_errors at least the stored
 * count, and the same answer when the same buffer is verified twice.  Built
 * and run by tools/verify/ir_verify_fuzz.sh under ASan and UBSan.
 * Usage: ir_verify_fuzz [iterations] [seed] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"

/* The verifier file also holds the compiler-facing entry point, which needs
 * these; the fuzzer never reaches them. */
Instr *ir_get(ZeroCCCompiler *c, size_t i) { (void)c; (void)i; return NULL; }
const Instr *ir_get_buffer(const ZeroCCCompiler *c) { (void)c; return NULL; }
size_t ir_get_count(const ZeroCCCompiler *c) { (void)c; return 0; }
void ir_dump(const ZeroCCCompiler *c, FILE *f) { (void)c; (void)f; }
void opt_profile_count_regalloc_interval(void) {}
void opt_profile_count_regalloc_spill(void) {}

static uint64_t rs;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static uint32_t pick(uint32_t n) { return n ? (uint32_t)(rnd() % n) : 0; }

#define MAXN 48
#define NT 64

static uint32_t rtemp(void) {
    switch (pick(8)) {
    case 0: return TEMP_NONE;
    case 1: return NT + pick(4);
    case 2: return 0xFFFFFFFFu - pick(3);
    default: return 16 + pick(40);
    }
}

static void rinstr(Instr *in) {
    memset(in, 0, sizeof *in);
    uint32_t k = pick(10);
    if (k == 0) in->op = (uint16_t)(OP__COUNT + pick(8));
    else if (k == 1) in->op = (uint16_t)pick(65535);
    else in->op = (uint16_t)pick(OP__COUNT);
    in->temp_dest = rtemp();
    in->temp_src1 = rtemp();
    in->temp_src2 = rtemp();
    in->label_idx = (uint16_t)(pick(4) == 0 ? pick(65536) : pick(8));
    in->imm = (int32_t)rnd();
    in->width = (uint8_t)pick(20);
    in->cond = (uint8_t)pick(4);
    in->flags_out = 0xFF;
    in->flags_in = 0xFF;
}

/* A well-formed seed program that the mutations start from. */
static int seed_program(Instr *b) {
    int n = 0;
    b[n++] = (Instr){ .op = OP_MOV_IMM, .temp_dest = 20, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF };
    b[n++] = (Instr){ .op = OP_LABEL, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .label_idx = 1, .flags_out = 0xFF, .flags_in = 0xFF };
    b[n++] = (Instr){ .op = OP_ADD, .temp_dest = 21, .temp_src1 = 20, .temp_src2 = 20, .flags_out = 0xFF, .flags_in = 0xFF };
    b[n++] = (Instr){ .op = OP_JE, .temp_dest = TEMP_NONE, .temp_src1 = 21, .temp_src2 = TEMP_NONE, .label_idx = 1, .flags_out = 0xFF, .flags_in = 0xFF };
    b[n++] = (Instr){ .op = OP_RET, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF };
    return n;
}

int main(int argc, char **argv) {
    long iters = argc > 1 ? atol(argv[1]) : 100000;
    rs = argc > 2 ? strtoull(argv[2], NULL, 10) : 88172645463325252ull;
    if (!rs) rs = 1;
    static uint8_t marks[65536];
    long bad = 0, rc_count[3] = {0, 0, 0};
    for (long it = 0; it < iters; it++) {
        Instr buf[MAXN];
        int n;
        if (pick(2)) {
            n = seed_program(buf);
            int muts = 1 + (int)pick(4);
            for (int m = 0; m < muts; m++) {
                int at = (int)pick((uint32_t)n);
                switch (pick(6)) {
                case 0: buf[at].op = (uint16_t)(pick(2) ? pick(OP__COUNT) : OP__COUNT + pick(4)); break;
                case 1: buf[at].temp_dest = rtemp(); break;
                case 2: buf[at].temp_src1 = rtemp(); break;
                case 3: buf[at].temp_src2 = rtemp(); break;
                case 4: buf[at].label_idx = (uint16_t)pick(6); break;
                default: if (n < MAXN) { rinstr(&buf[n]); n++; } break;
                }
            }
        } else {
            n = (int)pick(MAXN + 1);
            for (int i = 0; i < n; i++) rinstr(&buf[i]);
        }
        ZcIrDiag items[8];
        ZcIrVerifyOpts o = { NT, (ZcIrMode)pick(3), pick(8) == 0 ? pick(30) : 0, pick(8) == 0 ? pick(60) : 0,
                             pick(8) == 0 ? pick(10) : 0, pick(4) == 0 ? pick(5) : 0, NULL };
        if (pick(3) == 0) {
            memset(marks, 0, sizeof marks);
            for (int i = 0; i < 4; i++) marks[pick(8)] = 1;
            o.addr_taken = marks;
        }
        size_t cap = 1 + pick(8);
        ZcIrDiagList l = { items, cap, 0, 0, 0, 0, 0, 0 };
        int rc = zc_ir_verify(buf, (size_t)n, &o, &l);
        ZcIrDiag items2[8];
        ZcIrDiagList l2 = { items2, cap, 0, 0, 0, 0 };
        int rc2 = zc_ir_verify(buf, (size_t)n, &o, &l2);
        if (rc < -1 || rc > 1) bad++;
        else rc_count[rc + 1]++;
        if (l.count > cap || l.total_errors < l.count) bad++;
        if (rc != rc2 || l.count != l2.count || l.total_errors != l2.total_errors) bad++;
        if (rc == 0 && l.count != 0) bad++;
        if (bad) { printf("FAIL at iteration %ld (seed %llu): rc %d/%d count %zu total %zu\n", it,
                          (unsigned long long)rs, rc, rc2, l.count, l.total_errors); return 1; }
    }
    printf("ir_verify_fuzz: %ld inputs, internal failures %ld, clean %ld, errors %ld, no violations\n",
           iters, rc_count[0], rc_count[1], rc_count[2]);
    return 0;
}
