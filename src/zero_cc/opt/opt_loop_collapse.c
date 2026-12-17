/* PASS: loop_collapse   FILE: src/zero_cc/opt/opt_loop_collapse.c
 * Collapses perfectly nested countable loops into one flat loop so
 * the vectorizer sees one long trip count. Runs at -O2/-O3, before
 * auto_vectorize, iterating so sibling and triple nests all flatten
 * before the run-once vectorizer (Sprint 624).
 * REQUIRES:   cfg_build() succeeds with at least 2 loops (first 32 examined);
 *             both loops have a header label, a backedge JMP to it, an exit
 *             jump within 10 instructions of the header, a CMP against a
 *             MOV_IMM positive constant bound, and a UNIT-step counter
 *             (OP_ADD_IMM 1 or ADD with constant 1); the inner loop is
 *             strictly nested inside the outer; the product of the bounds is
 *             in 1..0x7FFFFFFF; the inner body has an index MUL by the inner
 *             bound feeding the outer counter.
 * PRESERVES:  edits in place: the outer bound becomes N*M, inner init, header,
 *             test, step, backedge and exit label are marked OP_NOP.
 * REFUSES:    functions with setjmp; non-unit steps (a vectorized inner loop
 *             steps by the vector width); calls or non-internal jumps in the
 *             inner body (forward diamonds wholly inside the body, e.g. the
 *             float sNaN canonicalization, are fine: they stay internal to
 *             the flat loop); counter final values read after the outer loop
 *             or counter slots address-taken (the flat counter ends at N*M
 *             and the inner counter is never maintained, Sprint 624).
 * ASSUMES:    runs after loop_fusion and before auto_vectorize in the pass table.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff.
 */
/*
 * Loop Collapsing & Outer Loop Auto-Vectorization (Sprint 222)
 *
 * Collapses perfectly nested countable loops into a single flat loop,
 * enabling SIMD auto-vectorization across outer loop boundaries when
 * inner trip counts are small or non-multiple of vector widths.
 */

#include "zero_cc/opt/opt_loop_collapse.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emitter.h"

typedef struct {
    int header_label;
    int exit_label;
    int start_idx;       /* header OP_LABEL instruction index */
    int test_idx;        /* conditional exit jump instruction index */
    int step_start_idx;  /* start of step sequence */
    int step_idx;        /* induction variable increment instruction index */
    int backedge_idx;    /* unconditional jump back to header */
    int exit_idx;        /* position of exit label in IR */
    int bound_imm_idx;   /* instruction index of MOV_IMM bound */
    int64_t bound_const; /* constant loop bound */
    int counter_slot;    /* stack slot if counter is in slot, else 0 */
    uint32_t var_temp;   /* induction variable virtual register */
    int exit_cc;         /* Sprint 646: JCOND cc of the exit test, -1 if not JCOND */
    bool bound_is_src2;  /* Sprint 646: bound is CMP temp_src2 (counter < bound) */
} NestedLoopCandidate;

static int find_label_index(ZeroCCCompiler *c, int label_idx) {
    size_t count = ir_get_count(c);
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LABEL && (int)ins->label_idx == label_idx) {
            return (int)i;
        }
    }
    return -1;
}

static bool analyze_candidate_loop(ZeroCCCompiler *c, int start, int end, NestedLoopCandidate *info) {
    if (end - start < 6) return false;

    Instr *hdr = ir_get(c, start);
    if (!hdr || hdr->op != OP_LABEL) return false;

    Instr *back = ir_get(c, end);
    if (!back || back->op != OP_JMP || (int)back->label_idx != (int)hdr->label_idx) return false;

    info->header_label = (int)hdr->label_idx;
    info->start_idx = start;
    info->backedge_idx = end;
    info->counter_slot = 0;
    info->var_temp = TEMP_NONE;

    /* Find exit jump in header region */
    int test_idx = -1;
    int exit_label = -1;
    for (int i = start + 1; i <= start + 10 && i < end; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_JE || ins->op == OP_JNE || ins->op == OP_JL ||
            ins->op == OP_JLE || ins->op == OP_JG || ins->op == OP_JCOND) {
            test_idx = i;
            exit_label = (int)ins->label_idx;
            break;
        }
    }
    if (test_idx < 0 || exit_label < 0) return false;

    int exit_pos = find_label_index(c, exit_label);
    if (exit_pos < end) return false;

    info->test_idx = test_idx;
    info->exit_label = exit_label;
    info->exit_idx = exit_pos;

    /* Find comparison instruction before test_idx */
    int cmp_idx = -1;
    for (int i = test_idx - 1; i >= start; i--) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_CMP) {
            cmp_idx = i;
            break;
        }
    }
    if (cmp_idx < 0) return false;

    Instr *cmp_ins = ir_get(c, cmp_idx);
    uint32_t op1 = cmp_ins->temp_src1;
    uint32_t op2 = cmp_ins->temp_src2;

    /* Determine bound temp and counter temp */
    uint32_t bound_temp = TEMP_NONE;
    int bound_imm_idx = -1;
    int64_t bound_val = 0;

    for (int i = cmp_idx - 1; i >= 0 && i >= start - 8; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_MOV_IMM && (ins->temp_dest == op1 || ins->temp_dest == op2)) {
            bound_imm_idx = i;
            bound_temp = ins->temp_dest;
            bound_val = ins->imm64 ? ins->imm64 : ins->imm;
            break;
        }
    }
    if (bound_imm_idx < 0 || bound_val <= 0) return false;

    info->bound_imm_idx = bound_imm_idx;
    info->bound_const = bound_val;
    info->bound_is_src2 = (bound_temp == op2);
    {
        Instr *tj = ir_get(c, test_idx);
        info->exit_cc = (tj && tj->op == OP_JCOND) ? (int)tj->cond : -1;
    }

    uint32_t ctr_reg = (bound_temp == op1) ? op2 : op1;

    /* Find counter slot if loaded from memory */
    for (int i = cmp_idx - 1; i >= start; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->temp_dest == ctr_reg && ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && ins->imm < 0) {
            info->counter_slot = ins->imm;
            break;
        }
        if (ins->temp_dest == ctr_reg && (ins->op == OP_SEXT32 || ins->op == OP_ZEXT32)) {
            ctr_reg = ins->temp_src1;
        }
    }
    info->var_temp = ctr_reg;

    /* Find step increment right before backedge */
    int step_idx = -1;
    for (int i = end - 1; i > test_idx; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP) continue;
        if (ins->op == OP_ADD || ins->op == OP_ADD_IMM) {
            step_idx = i;
            break;
        }
        if (ins->op == OP_STORE_32 || ins->op == OP_VSTORE || ins->op == OP_VSTORESS) {
            break;
        }
    }
    if (step_idx < 0) return false;
    info->step_idx = step_idx;

    /* Find start of step sequence */
    int step_start_idx = step_idx;
    for (int i = step_idx - 1; i > test_idx; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP) continue;
        if (ins->op == OP_LABEL) {
            step_start_idx = i;
            break;
        }
        if (ins->op == OP_MOV || ins->op == OP_MOV_IMM || ins->op == OP_SEXT32 || ins->op == OP_ZEXT32) {
            step_start_idx = i;
        } else {
            break;
        }
    }
    info->step_start_idx = step_start_idx;

    /* Only unit-step counters may be collapsed (a vectorized inner loop
     * steps by the vector width and must not be merged). */
    {
        Instr *st = ir_get(c, step_idx);
        if (st->op == OP_ADD_IMM) {
            if ((st->imm64 ? st->imm64 : st->imm) != 1) return false;
        } else {
            bool found1 = false;
            for (int i = step_idx - 1; i >= step_start_idx; i--) {
                Instr *m = ir_get(c, i);
                if (!m || m->op != OP_MOV_IMM) continue;
                if (m->temp_dest == st->temp_src1 || m->temp_dest == st->temp_src2) {
                    int64_t v = m->imm64 ? m->imm64 : m->imm;
                    if (v != 1) return false;
                    found1 = true;
                    break;
                }
            }
            if (!found1) return false;
        }
    }

    return true;
}

/* Check if instruction is a terminal/jump/call */
static inline bool is_jump_or_call(Opcode op) {
    return (op == OP_LABEL || op == OP_JMP || op == OP_JE || op == OP_JNE ||
            op == OP_JL || op == OP_JLE || op == OP_JG || op == OP_JCOND ||
            op == OP_RET || op == OP_EPILOGUE || op == OP_CALL ||
            op == OP_CALL_INDIRECT || op == OP_SYSCALL || op == OP_CLONE ||
            op == OP_ASM || op == OP_SETJMP || op == OP_LONGJMP);
}

typedef struct {
    int mul_idx;
    int add_idx;
    uint32_t m_const_temp;
    uint32_t add_src_temp; /* mul dest, or offset-add dest (Sprint 624) */
} IndexMatch;

static bool is_counter_reg(ZeroCCCompiler *c, int from_idx, int start_idx, uint32_t t,
                            int counter_slot, uint32_t var_temp) {
    /* Temp ids are recycled: the header counter temp may since have been
     * redefined as a constant (400 + i*5 matched as mul + inner counter,
     * Sprint 624). Trust the id only if no nearer definition intervenes. */
    for (int k = from_idx - 1; k >= start_idx && k >= from_idx - 8; k--) {
        Instr *ins = ir_get(c, k);
        if (!ins) continue;
        if (ins->temp_dest == t) {
            if (ins->op == OP_SEXT32 || ins->op == OP_ZEXT32 ||
                ins->op == OP_MOV_REG || ins->op == OP_FMOV) {
                /* Sprint 646: copies too -- after collapsing i+j the
                 * index temp is a MOV_REG of the flat counter, and the
                 * second iteration must trace it for triple nests. */
                return is_counter_reg(c, k, start_idx, ins->temp_src1, counter_slot, var_temp);
            }
            if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && counter_slot != 0 && ins->imm == counter_slot) {
                return true;
            }
            return false;
        }
    }
    return t == var_temp;
}

static bool try_collapse_pair(ZeroCCCompiler *c, NestedLoopCandidate *out, NestedLoopCandidate *in) {
    /* Verify perfect nesting */
    if (!(out->start_idx < out->test_idx &&
          out->test_idx < in->start_idx &&
          in->start_idx < in->test_idx &&
          in->test_idx < in->step_start_idx &&
          in->step_start_idx <= in->step_idx &&
          in->step_idx < in->backedge_idx &&
          in->backedge_idx < out->step_start_idx &&
          out->step_start_idx <= out->step_idx &&
          out->step_idx < out->backedge_idx)) {
        return false;
    }

    /* Sprint 646: the rewrite sets the outer bound to N*M, which is
     * exact only for `for (i = 0; i < N; i++)`. A nonzero outer init
     * (i=5..63 collapsed to flat 5..191 instead of 15..191) and a
     * <= test (bound 189 instead of 192) were live miscompiles.
     * Require the signed counter<bound exit form on both loops and a
     * provable zero outer init. */
    {
        NestedLoopCandidate *both[2] = {out, in};
        for (int q = 0; q < 2; q++) {
            bool lt_form = (both[q]->bound_is_src2 && both[q]->exit_cc == CC_GE) ||
                           (!both[q]->bound_is_src2 && both[q]->exit_cc == CC_LE);
            if (!lt_form) return false;
        }
        bool zero_init = false;
        for (int i = out->start_idx - 1; i >= 0 && i >= out->start_idx - 24; i--) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            if (ins->op == OP_LABEL || ins->op == OP_JMP || ins->op == OP_JE ||
                ins->op == OP_JNE || ins->op == OP_JL || ins->op == OP_JLE ||
                ins->op == OP_JG || ins->op == OP_JCOND || ins->op == OP_CALL ||
                ins->op == OP_CALL_INDIRECT) break;
            if (out->counter_slot != 0 && ins->op == OP_MOV_MEM &&
                ins->imm == out->counter_slot) {
                int64_t v = -1;
                /* resolve via a preceding MOV_IMM of the stored temp */
                for (int k = i - 1; k >= 0 && k >= i - 8; k--) {
                    Instr *m = ir_get(c, k);
                    if (m && m->temp_dest == ins->temp_src1) {
                        if (m->op == OP_MOV_IMM) v = m->imm64 ? m->imm64 : m->imm;
                        break;
                    }
                }
                zero_init = (v == 0);
                break;
            }
            if (out->counter_slot == 0 && ins->temp_dest == out->var_temp &&
                ins->op != OP_LABEL) {
                zero_init = (ins->op == OP_MOV_IMM &&
                             (ins->imm64 ? ins->imm64 : ins->imm) == 0);
                break;
            }
        }
        if (!zero_init) return false;
    }

    /* Verify instructions between out->test_idx and in->start_idx only init inner counter */
    for (int i = out->test_idx + 1; i < in->start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->op == OP_MOV_IMM && (ins->imm == 0 && ins->imm64 == 0)) continue;
        if (ins->op == OP_MOV_MEM && (in->counter_slot != 0 && ins->imm == in->counter_slot)) continue;
        if (ins->op == OP_LABEL) continue;
        return false;
    }

    /* Verify instructions between in->backedge_idx and out->step_start_idx only contain exit/continue labels */
    for (int i = in->backedge_idx + 1; i < out->step_start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->op == OP_LABEL) continue;
        return false;
    }

    /* Verify inner loop body has no calls and no jumps leaving the body.
     * Forward jumps to a label inside the body (conditional diamonds, e.g.
     * float sNaN canonicalization on every load) stay internal to the flat
     * loop and are admitted (Sprint 624: they blocked every float nest).
     * A jump to the inner header/exit/continue, or any backward jump,
     * would change iteration semantics once the inner loop is gone. */
    for (int i = in->test_idx + 1; i < in->step_start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD || ins->op == OP_LABEL) continue;
        /* Sprint 646: a direct write to either counter slot in the
         * body (plausible once internal loops are admitted) has no
         * flat equivalent. */
        if (ins->op == OP_MOV_MEM &&
            ((out->counter_slot != 0 && ins->imm == out->counter_slot) ||
             (in->counter_slot != 0 && ins->imm == in->counter_slot))) return false;
        if (!is_jump_or_call(ins->op)) continue;
        if (ins->op == OP_JMP || ins->op == OP_JE || ins->op == OP_JNE ||
            ins->op == OP_JL || ins->op == OP_JLE || ins->op == OP_JG ||
            ins->op == OP_JCOND) {
            int tgt = find_label_index(c, (int)ins->label_idx);
            /* Sprint 646: any jump wholly inside the inner body --
             * including a nested loop's backedge (triple nests) --
             * executes iteration-for-iteration identically in the flat
             * loop. Jumps to the inner header/test (tgt <= test_idx),
             * continue label (= step_start_idx) or exit/break label
             * (after the backedge) stay refused. */
            if (tgt > in->test_idx && tgt < in->step_start_idx) continue;
        }
        return false;
    }

    /* Final-value legality (Sprint 624): after the collapse the outer
     * counter ends at N*M (not N) and the inner counter slot is never
     * maintained, so reading either counter after the outer loop would
     * observe a wrong value (probe: `for(i..)for(j..)` then printing i,j
     * gave 192,0 instead of 64,3 at -O3). Refuse when a counter slot is
     * loaded after the outer backedge before being overwritten, when a
     * register counter temp is used there before redefinition, or when
     * either counter slot's address is taken anywhere. */
    {
        int slots[2] = {out->counter_slot, in->counter_slot};
        uint32_t vars[2] = {out->var_temp, in->var_temp};
        bool slot_dead[2] = {slots[0] == 0, slots[1] == 0};
        bool var_dead[2] = {slots[0] != 0, slots[1] != 0};
        int total = (int)ir_get_count(c);
        for (int i = 0; i < total; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            for (int q = 0; q < 2; q++) {
                if (slots[q] != 0 && ins->op == OP_LEA && (int)ins->imm64 == slots[q])
                    return false;
            }
            if (i <= out->backedge_idx) continue;
            for (int q = 0; q < 2; q++) {
                if (!slot_dead[q]) {
                    if (ins->op == OP_MOV_MEM && ins->imm == slots[q]) slot_dead[q] = true;
                    else if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE &&
                             ins->imm == slots[q]) return false;
                }
                if (!var_dead[q] && vars[q] != TEMP_NONE) {
                    if (ins->temp_dest == vars[q]) var_dead[q] = true;
                    else if (ins->temp_src1 == vars[q] || ins->temp_src2 == vars[q])
                        return false;
                }
            }
        }
    }

    /* Check product bound fits within signed 32-bit int */
    int64_t total_bound = out->bound_const * in->bound_const;
    if (total_bound <= 0 || total_bound > 0x7FFFFFFF) return false;

    /* Scan inner loop body for 2D index calculations:
     *   t_mul = out_var * M
     *   t_idx = t_mul + in_var  (or in_var + t_mul)
     *   t_idx = (C + t_mul) + in_var  (constant-offset base, Sprint 624:
     *           the C + t_mul add survives as C + flat after the rewrite)
     */
    int match_count = 0;
    IndexMatch matches[16];

    for (int i = in->test_idx + 1; i < in->step_start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op != OP_ADD) continue;
        uint32_t s1 = ins->temp_src1;
        uint32_t s2 = ins->temp_src2;
        /* Candidate MUL producers: direct operand, or operand of a
         * constant-offset ADD feeding this ADD. */
        for (int layer = 0; layer < 2 && match_count < 16; layer++) {
            bool matched = false;
            for (int k = i - 1; k >= in->test_idx && k >= i - 24 && !matched; k--) {
                Instr *d = ir_get(c, k);
                if (!d || d->op != OP_MUL) continue;
                uint32_t other_add_op = TEMP_NONE;
                uint32_t add_src_temp = d->temp_dest;
                if (layer == 0) {
                    if (d->temp_dest == s1) other_add_op = s2;
                    else if (d->temp_dest == s2) other_add_op = s1;
                    else continue;
                } else {
                    /* ins = (C + mul) + in_var: find the offset ADD. */
                    uint32_t off_op = TEMP_NONE;
                    if (is_counter_reg(c, i, in->test_idx, s1, in->counter_slot, in->var_temp)) off_op = s2;
                    else if (is_counter_reg(c, i, in->test_idx, s2, in->counter_slot, in->var_temp)) off_op = s1;
                    else continue;
                    bool off_ok = false;
                    for (int a3 = i - 1; a3 >= in->test_idx && a3 >= i - 24; a3--) {
                        Instr *ad = ir_get(c, a3);
                        if (!ad || ad->temp_dest != off_op) continue;
                        if (ad->op == OP_ADD &&
                            (ad->temp_src1 == d->temp_dest || ad->temp_src2 == d->temp_dest)) {
                            uint32_t c_op = (ad->temp_src1 == d->temp_dest) ? ad->temp_src2 : ad->temp_src1;
                            for (int m = a3 - 1; m >= in->test_idx && m >= a3 - 8; m--) {
                                Instr *mi = ir_get(c, m);
                                if (mi && mi->op == OP_MOV_IMM && mi->temp_dest == c_op) off_ok = true;
                            }
                        }
                        break;
                    }
                    if (!off_ok) continue;
                    other_add_op = (off_op == s1) ? s2 : s1;
                    add_src_temp = off_op;
                }
                if (!is_counter_reg(c, i, in->test_idx, other_add_op, in->counter_slot, in->var_temp))
                    continue;
                uint32_t m1 = d->temp_src1;
                uint32_t m2 = d->temp_src2;
                uint32_t const_temp = TEMP_NONE;
                for (int m = k - 1; m >= in->test_idx && m >= k - 8; m--) {
                    Instr *mi = ir_get(c, m);
                    if (mi && mi->op == OP_MOV_IMM && (mi->temp_dest == m1 || mi->temp_dest == m2)) {
                        int64_t mval = mi->imm64 ? mi->imm64 : mi->imm;
                        if (mval == in->bound_const) { const_temp = mi->temp_dest; break; }
                    }
                }
                if (const_temp == TEMP_NONE) continue;
                uint32_t other_mul_op = (m1 == const_temp) ? m2 : m1;
                if (!is_counter_reg(c, k, in->test_idx, other_mul_op, out->counter_slot, out->var_temp))
                    continue;
                /* Avoid recording the same MUL twice (direct + offset). */
                bool dup = false;
                for (int a2 = 0; a2 < match_count; a2++)
                    if (matches[a2].mul_idx == k && matches[a2].add_idx == i) dup = true;
                if (dup) { matched = true; break; }
                matches[match_count].mul_idx = k;
                matches[match_count].add_idx = i;
                matches[match_count].m_const_temp = const_temp;
                matches[match_count].add_src_temp = add_src_temp;
                match_count++;
                matched = true;
            }
            if (matched) break;
        }
    }

    if (match_count == 0) return false;

    /* Legality: after the collapse neither counter is maintained any more (the
     * inner loop is gone and the outer counter runs over the flat range), so every
     * other use of either counter in the body (a[j], b[i], i+j, ...) would read a
     * stale value. Only the matched out*M and (out*M)+in index computations may
     * consume them. Track copies of both counters through loads of their slots
     * and sext/zext/mov. */
    {
        struct { uint32_t t; int cls; } cp[96];
        int ncp = 0;
        cp[ncp].t = in->var_temp;  cp[ncp++].cls = 1;
        cp[ncp].t = out->var_temp; cp[ncp++].cls = 2;
        for (int i = in->test_idx + 1; i < in->step_start_idx; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            bool is_match_mul = false, is_match_add = false;
            for (int a2 = 0; a2 < match_count; a2++) {
                if (matches[a2].mul_idx == i) is_match_mul = true;
                if (matches[a2].add_idx == i) is_match_add = true;
            }
            int src_cls[2] = {0, 0};
            uint32_t srcs[2] = {ins->temp_src1, ins->temp_src2};
            for (int q = 0; q < 2; q++) {
                if (srcs[q] == TEMP_NONE) continue;
                for (int z = 0; z < ncp; z++) {
                    if (cp[z].t == srcs[q]) { src_cls[q] = cp[z].cls; }
                }
            }
            /* a def of a tracked temp by anything else ends its tracking */
            if (ins->temp_dest != TEMP_NONE) {
                int dcls = 0;
                if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && ins->imm != 0) {
                    if (in->counter_slot != 0 && ins->imm == in->counter_slot) dcls = 1;
                    else if (out->counter_slot != 0 && ins->imm == out->counter_slot) dcls = 2;
                } else if ((ins->op == OP_SEXT32 || ins->op == OP_ZEXT32 || ins->op == OP_MOV_REG) && src_cls[0]) {
                    dcls = src_cls[0];
                }
                int found = -1;
                for (int z = 0; z < ncp; z++) if (cp[z].t == ins->temp_dest) found = z;
                if (dcls) {
                    if (found >= 0) cp[found].cls = dcls;
                    else if (ncp < 96) { cp[ncp].t = ins->temp_dest; cp[ncp++].cls = dcls; }
                    else return false;
                } else if (found >= 0) {
                    cp[found].cls = 0;
                }
                if (dcls) continue; /* pure copy of a counter: its uses are checked below */
            }
            if (!src_cls[0] && !src_cls[1]) continue;
            if (is_match_mul || is_match_add) continue;
            return false;
        }
    }

    /* Perform the loop collapse!
     * 1. Update outer loop bound to total_bound (N * M).
     */
    Instr *b_ins = ir_get(c, out->bound_imm_idx);
    b_ins->imm = (int16_t)total_bound;
    b_ins->imm64 = total_bound;

    /* 2. In inner body, replace 2D index calculations with outer induction var */
    for (int a = 0; a < match_count; a++) {
        int m_idx = matches[a].mul_idx;
        int a_idx = matches[a].add_idx;

        Instr *m_ins = ir_get(c, m_idx);
        Instr *a_ins = ir_get(c, a_idx);

        uint32_t i_temp = (m_ins->temp_src1 == matches[a].m_const_temp) ? m_ins->temp_src2 : m_ins->temp_src1;
        m_ins->op = OP_MOV_REG;
        m_ins->temp_src1 = i_temp;
        m_ins->temp_src2 = TEMP_NONE;

        a_ins->op = OP_MOV_REG;
        a_ins->temp_src1 = matches[a].add_src_temp;
        a_ins->temp_src2 = TEMP_NONE;
    }

    /* 3. NOP out inner loop initialization */
    for (int i = out->test_idx + 1; i < in->start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op != OP_LABEL) ins->op = OP_NOP;
    }

    /* 4. NOP out inner loop header and test */
    for (int i = in->start_idx; i <= in->test_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (ins) ins->op = OP_NOP;
    }

    /* 5. NOP out inner loop step and backedge */
    for (int i = in->step_start_idx; i <= in->backedge_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (ins) ins->op = OP_NOP;
    }

    /* 6. NOP out inner exit label */
    Instr *exit_lbl = ir_get(c, in->exit_idx);
    if (exit_lbl) exit_lbl->op = OP_NOP;

    return true;
}

void opt_loop_collapse(ZeroCCCompiler *c) {
    if (!c || c->lowering.has_setjmp) return;
    /* Iterate (Sprint 624): sibling nests and triple nests flatten one
     * pair at a time, all before the run-once vectorizer in the same
     * round; previously only the first pair collapsed and later pairs
     * flattened in a fixpoint round the vectorizer never revisited.
     * Each collapse NOPs an inner header, so progress is guaranteed;
     * the cap only bounds pathological candidate counts. */
    for (int iter = 0; iter < 16; iter++) {
        if (!cfg_build(c)) return;
        ZeroCCCFG *cfg = &c->ir.cfg;
        if (cfg->loop_count < 2) return;
        NestedLoopCandidate candidates[32];
        int cand_count = 0;
        int nloops = cfg->loop_count > 32 ? 32 : cfg->loop_count;
        for (int l = 0; l < nloops; l++) {
            int h = cfg->loops[l].header;
            int u = cfg->loops[l].backedge_from;
            if (h < 0 || h >= cfg->block_count || u < 0 || u >= cfg->block_count) continue;
            int start = (int)cfg->blocks[h].start;
            int end = (int)cfg->blocks[u].end - 1;
            NestedLoopCandidate cand;
            if (analyze_candidate_loop(c, start, end, &cand)) {
                candidates[cand_count++] = cand;
            }
        }
        if (cand_count < 2) return;
        bool collapsed = false;
        for (int i = 0; i < cand_count && !collapsed; i++) {
            for (int j = 0; j < cand_count; j++) {
                if (i == j) continue;
                if (candidates[i].start_idx < candidates[j].start_idx &&
                    candidates[j].backedge_idx < candidates[i].backedge_idx) {
                    if (try_collapse_pair(c, &candidates[i], &candidates[j])) {
                        collapsed = true;
                        break;
                    }
                }
            }
        }
        if (!collapsed) return;
    }
}
