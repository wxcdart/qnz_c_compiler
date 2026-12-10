/* PASS: pair64 (part of constant_fold)   FILE: src/zero_cc/opt/opt_pair64.c
 * REQUIRES:   64-bit constants come from OP_MOV64_IMM (and ZEXT32_64 or
 *             SEXT32_64 of an OP_MOV_IMM); shift counts are 32-bit
 *             OP_MOV_IMM temps. Temps at or above 4096 are not tracked.
 * PRESERVES:  dest temp id (so its pair register class), instruction order and
 *             count: every rewrite is in place. Results use two's complement
 *             64-bit arithmetic, the semantics of the machine pair ops.
 * REFUSES:    a temp with more than one definition is never a constant; shift
 *             counts outside 0..63; division by zero and INT64_MIN / -1; a
 *             constant fold whose op is followed by OP_OVF_TRAP (the trap must
 *             see the real overflow); non-constant operands (only identities
 *             such as x + 0 and x - x are rewritten).
 * ASSUMES:    OP_MOV64 copies the pair; a rewritten identity op can not
 *             overflow, so its trailing OP_OVF_TRAP is dropped.
 * GATES:      make test, isa_qemu on the 32-bit ISAs, fuzzer, test-verify-ir.
 */
#include "zero_cc/opt/opt_pair64.h"
#include <stdint.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emitter.h"

#define P64_MAP 4096

static int64_t g_c64[P64_MAP];
static bool    g_is64[P64_MAP];
static int64_t g_c32[P64_MAP];
static bool    g_is32[P64_MAP];
static uint8_t g_defs[P64_MAP];

static bool is_c64(uint32_t t, int64_t *v) {
    if (t >= P64_MAP || !g_is64[t] || g_defs[t] != 1) return false;
    *v = g_c64[t];
    return true;
}
static bool is_c32(uint32_t t, int64_t *v) {
    if (t >= P64_MAP || !g_is32[t] || g_defs[t] != 1) return false;
    *v = g_c32[t];
    return true;
}

static bool is_pair_op(unsigned op) {
    switch (op) {
    case OP_ADD64: case OP_SUB64: case OP_MUL64: case OP_AND64: case OP_OR64:
    case OP_XOR64: case OP_NOT64: case OP_NEG64: case OP_SHL64: case OP_SHR64:
    case OP_SAR64: case OP_DIV64: case OP_MOD64: case OP_UDIV64: case OP_UMOD64:
    case OP_MOV64_IMM: case OP_ZEXT32_64: case OP_SEXT32_64:
        return true;
    default:
        return false;
    }
}

static void make_imm(Instr *in, int64_t v) {
    uint32_t d = in->temp_dest;
    in->op = OP_MOV64_IMM;
    in->temp_dest = d;
    in->temp_src1 = TEMP_NONE;
    in->temp_src2 = TEMP_NONE;
    in->cond = 0; in->flags_out = 0xFF; in->flags_in = 0xFF;
    in->imm = 0; in->imm64 = v; in->label_idx = 0;
}

static void make_mov(Instr *in, uint32_t src) {
    uint32_t d = in->temp_dest;
    in->op = OP_MOV64;
    in->temp_dest = d;
    in->temp_src1 = src;
    in->temp_src2 = TEMP_NONE;
    in->cond = 0; in->flags_out = 0xFF; in->flags_in = 0xFF;
    in->imm = 0; in->imm64 = 0; in->label_idx = 0;
}

/* Fold two 64-bit constants. Returns false when the op must not fold. */
static bool fold2(unsigned op, int64_t a, int64_t b, int64_t *out) {
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    switch (op) {
    case OP_ADD64: *out = (int64_t)(ua + ub); return true;
    case OP_SUB64: *out = (int64_t)(ua - ub); return true;
    case OP_MUL64: *out = (int64_t)(ua * ub); return true;
    case OP_AND64: *out = a & b; return true;
    case OP_OR64:  *out = a | b; return true;
    case OP_XOR64: *out = a ^ b; return true;
    case OP_DIV64:  if (b == 0 || (a == INT64_MIN && b == -1)) return false; *out = a / b; return true;
    case OP_MOD64:  if (b == 0 || (a == INT64_MIN && b == -1)) return false; *out = a % b; return true;
    case OP_UDIV64: if (ub == 0) return false; *out = (int64_t)(ua / ub); return true;
    case OP_UMOD64: if (ub == 0) return false; *out = (int64_t)(ua % ub); return true;
    default: return false;
    }
}

void opt_fold_pair64(ZeroCCCompiler *c) {
    int count = (int)ir_get_count(c);
    bool any = false;
    for (int i = 0; i < count && !any; i++) {
        Instr *in = ir_get(c, i);
        if (in && is_pair_op(in->op)) any = true;
    }
    if (!any) return;

    memset(g_is64, 0, sizeof(g_is64));
    memset(g_is32, 0, sizeof(g_is32));
    memset(g_defs, 0, sizeof(g_defs));
    for (int i = 0; i < count; i++) {
        Instr *in = ir_get(c, i);
        if (!in) continue;
        uint32_t d = in->temp_dest;
        if (d == TEMP_NONE || d == 0 || d >= P64_MAP) continue;
        if (g_defs[d] < 255) g_defs[d]++;
    }

    for (int i = 0; i < count; i++) {
        Instr *in = ir_get(c, i);
        if (!in) continue;
        uint32_t d = in->temp_dest;
        bool d_ok = d != TEMP_NONE && d != 0 && d < P64_MAP;
        int64_t a, b, r;
        bool rewrote_identity = false;

        if (in->op == OP_MOV_IMM) {
            if (d_ok) { g_is32[d] = true; g_c32[d] = in->imm64; }
            continue;
        }
        if (in->op == OP_MOV64_IMM) {
            if (d_ok) { g_is64[d] = true; g_c64[d] = in->imm64; }
            continue;
        }
        if (in->op == OP_ZEXT32_64 || in->op == OP_SEXT32_64) {
            if (d_ok && is_c32(in->temp_src1, &a)) {
                g_is64[d] = true;
                g_c64[d] = in->op == OP_ZEXT32_64 ? (int64_t)(uint32_t)a : (int64_t)(int32_t)a;
            }
            continue;
        }
        if (!is_pair_op(in->op)) continue;
        if (!d_ok) continue;

        /* An overflow trap right after the op needs the real operation. */
        bool trap_next = false;
        if (i + 1 < count) {
            Instr *nx = ir_get(c, i + 1);
            if (nx && nx->op == OP_OVF_TRAP && nx->temp_dest == d) trap_next = true;
        }

        unsigned op = in->op;
        uint32_t s1 = in->temp_src1, s2 = in->temp_src2;
        bool c1 = is_c64(s1, &a);

        if (op == OP_NOT64 || op == OP_NEG64) {
            if (c1 && !trap_next) {
                r = op == OP_NOT64 ? ~a : (int64_t)(0 - (uint64_t)a);
                make_imm(in, r);
                if (g_defs[d] == 1) { g_is64[d] = true; g_c64[d] = r; }
            }
            continue;
        }

        if (op == OP_SHL64 || op == OP_SHR64 || op == OP_SAR64) {
            int64_t cnt;
            bool cc = is_c32(s2, &cnt) && cnt >= 0 && cnt <= 63;
            if (cc && cnt == 0) { make_mov(in, s1); rewrote_identity = true; }
            else if (cc && c1) {
                uint64_t ua = (uint64_t)a;
                if (op == OP_SHL64) r = (int64_t)(ua << cnt);
                else if (op == OP_SHR64) r = (int64_t)(ua >> cnt);
                else r = a >> cnt;
                make_imm(in, r);
                if (g_defs[d] == 1) { g_is64[d] = true; g_c64[d] = r; }
            } else if (c1 && a == 0) {
                make_imm(in, 0);
                if (g_defs[d] == 1) { g_is64[d] = true; g_c64[d] = 0; }
            }
            if (rewrote_identity && trap_next) ir_get(c, i + 1)->op = OP_DEAD;
            continue;
        }

        bool c2 = is_c64(s2, &b);
        if (c1 && c2) {
            if (!trap_next && fold2(op, a, b, &r)) {
                make_imm(in, r);
                if (g_defs[d] == 1) { g_is64[d] = true; g_c64[d] = r; }
            }
            continue;
        }

        /* Identities with one constant operand or equal operands. */
        switch (op) {
        case OP_ADD64: case OP_OR64: case OP_XOR64:
            if (c2 && b == 0) { make_mov(in, s1); rewrote_identity = true; }
            else if (c1 && a == 0) { make_mov(in, s2); rewrote_identity = true; }
            else if (op == OP_OR64 && s1 == s2) { make_mov(in, s1); rewrote_identity = true; }
            else if (op == OP_XOR64 && s1 == s2) { make_imm(in, 0); rewrote_identity = true; }
            else if (op == OP_OR64 && ((c2 && b == -1) || (c1 && a == -1))) { make_imm(in, -1); rewrote_identity = true; }
            break;
        case OP_SUB64:
            if (c2 && b == 0) { make_mov(in, s1); rewrote_identity = true; }
            else if (s1 == s2) { make_imm(in, 0); rewrote_identity = true; }
            break;
        case OP_AND64:
            if ((c2 && b == 0) || (c1 && a == 0)) { make_imm(in, 0); rewrote_identity = true; }
            else if (c2 && b == -1) { make_mov(in, s1); rewrote_identity = true; }
            else if (c1 && a == -1) { make_mov(in, s2); rewrote_identity = true; }
            else if (s1 == s2) { make_mov(in, s1); rewrote_identity = true; }
            break;
        case OP_MUL64:
            if ((c2 && b == 0) || (c1 && a == 0)) { make_imm(in, 0); rewrote_identity = true; }
            else if (c2 && b == 1) { make_mov(in, s1); rewrote_identity = true; }
            else if (c1 && a == 1) { make_mov(in, s2); rewrote_identity = true; }
            else if (!trap_next && c2 && b == 2) { in->op = OP_ADD64; in->temp_src2 = s1; }
            else if (!trap_next && c1 && a == 2) { in->op = OP_ADD64; in->temp_src1 = s2; }
            break;
        case OP_DIV64: case OP_UDIV64:
            if (c2 && b == 1) { make_mov(in, s1); rewrote_identity = true; }
            break;
        default:
            break;
        }
        if (rewrote_identity) {
            if (trap_next) ir_get(c, i + 1)->op = OP_DEAD;
            if (in->op == OP_MOV64_IMM && g_defs[d] == 1) { g_is64[d] = true; g_c64[d] = in->imm64; }
        }
    }
}
