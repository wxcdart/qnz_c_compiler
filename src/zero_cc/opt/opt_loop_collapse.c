/* PASS: loop_collapse   FILE: src/zero_cc/opt/opt_loop_collapse.c
 * Collapses perfectly nested countable loops into one flat loop so
 * the vectorizer sees one long trip count. Runs at -O2/-O3, before
 * auto_vectorize, iterating so sibling and triple nests all flatten
 * before the run-once vectorizer (Sprint 624).
 * REQUIRES:   cfg_build() succeeds with at least 2 loops (first 32 examined);
 *             both loops have a header label, a backedge JMP to it, an exit
 *             jump within 10 instructions of the header, a signed counter <
 *             bound CMP (CMP/COND_SET/JE or JCOND shape), and a UNIT-step
 *             counter (OP_ADD_IMM 1 or ADD with constant 1); the inner loop
 *             is strictly nested inside the outer; the inner body has an
 *             index MUL by the inner bound plus the inner counter. Each
 *             bound is a positive MOV_IMM constant or (Sprint 666) a
 *             runtime int loaded from a non-volatile, non-atomic,
 *             non-address-taken stack slot; a constant product must be in
 *             1..0x7FFFFFFF.
 * PRESERVES:  edits in place: the outer bound becomes N*M (a clamped
 *             product computed in the preheader for runtime bounds),
 *             inner init, header, test, step, backedge and exit label are
 *             marked OP_NOP.
 * REFUSES:    functions with setjmp; non-unit steps (a vectorized inner loop
 *             steps by the vector width); calls or non-internal jumps in the
 *             inner body (forward diamonds wholly inside the body, e.g. the
 *             float sNaN canonicalization, are fine: they stay internal to
 *             the flat loop); counter final values read after the outer loop
 *             or counter slots address-taken (the flat counter ends at N*M
 *             and the inner counter is never maintained, Sprint 624);
 *             runtime bounds that are global/computed, written or
 *             address-taken in the nest, or whose index arithmetic is not
 *             unconditional signed-32 (Sprint 666).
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
    int cmp_idx;         /* header OP_CMP instruction index */
    int bound_imm_idx;   /* instruction index of MOV_IMM bound, -1 if runtime */
    int64_t bound_const; /* constant loop bound, 0 if runtime */
    int bound_slot;      /* Sprint 666: stack slot of a runtime bound, else 0 */
    uint32_t bound_temp; /* CMP operand temp holding the bound */
    bool bound_runtime;  /* Sprint 666: bound is a runtime slot load */
    int counter_slot;    /* stack slot if counter is in slot, else 0 */
    uint32_t var_temp;   /* induction variable virtual register */
    bool bound_is_src2;  /* bound is CMP temp_src2 (counter < bound) */
    bool lt_form;        /* exit test is exactly signed counter < bound */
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

/* Sprint 666: trace a header CMP operand back through an in-place
 * SEXT32 / copy chain to the stack slot it was loaded from. Returns the
 * slot offset (negative) or 0. *is_sext records a signed-32 extension on
 * the chain, which is how an int counter/bound reaches the CMP. */
static int trace_operand_slot(ZeroCCCompiler *c, int start, int cmp_idx,
                              uint32_t t, bool *is_sext) {
    *is_sext = false;
    for (int i = cmp_idx - 1; i >= start; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_dest != t) continue;
        if (ins->op == OP_SEXT32) {
            *is_sext = true;
            if (ins->temp_src1 != TEMP_NONE && ins->temp_src1 != t)
                t = ins->temp_src1;
            continue;
        }
        if (ins->op == OP_MOV_REG || ins->op == OP_FMOV) {
            t = ins->temp_src1;
            continue;
        }
        if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && ins->imm < 0)
            return ins->imm;
        return 0;
    }
    return 0;
}

/* Sprint 666: a slot whose value the collapse snapshots in the
 * preheader (a runtime bound) or stops maintaining (a counter) must be
 * an ordinary local/parameter int: volatile/atomic accesses are
 * observable, an address-taken or capture-mirror slot can be written
 * through a pointer in the body, and a static-local mirror aliases the
 * data-section object. Fail closed when no symbol matches the slot. */
static bool slot_snapshot_safe(ZeroCCCompiler *c, int slot) {
    if (slot >= 0) return false;
    bool found = false;
    for (size_t i = 0; i < c->loc.count; i++) {
        ZeroCCSym *sym = &c->loc.syms[i];
        if (sym->stack_offset != -slot) continue;
        /* Every symbol ever assigned this offset must be safe: slot
         * reuse across scopes must not let an ordinary first match
         * vouch for a volatile/atomic/address-taken later one. */
        if (sym->is_volatile || sym->is_atomic || sym->addr_taken ||
            sym->is_static_local || sym->is_capture_mirror || sym->is_vla ||
            sym->is_vla_struct || sym->is_sroa || sym->is_label_value)
            return false;
        found = true;
    }
    return found;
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
    if (op1 == TEMP_NONE || op2 == TEMP_NONE) return false;
    info->cmp_idx = cmp_idx;
    info->bound_imm_idx = -1;
    info->bound_const = 0;
    info->bound_slot = 0;
    info->bound_temp = TEMP_NONE;
    info->bound_runtime = false;
    info->bound_is_src2 = false;
    info->lt_form = false;

    /* Find step increment right before backedge. This runs before bound
     * classification (Sprint 666): with a runtime bound both CMP
     * operands are slot loads, and the slot the step stores back is
     * what identifies the counter operand. */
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

    /* Slot the step stores the incremented counter back to, if any. */
    int step_counter_slot = 0;
    for (int i = step_idx; i < end; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_MOV_MEM && ins->imm < 0) {
            step_counter_slot = ins->imm;
            break;
        }
    }

    /* Constant bound: a MOV_IMM defining one CMP operand. The nearest
     * definition wins; a MOV_IMM for a recycled temp id that the header
     * reloads from a slot is not the bound. */
    uint32_t bound_temp = TEMP_NONE;
    int bound_imm_idx = -1;
    int64_t bound_val = 0;
    {
        uint32_t ops[2] = {op1, op2};
        for (int q = 0; q < 2; q++) {
            for (int i = cmp_idx - 1; i >= 0 && i >= start - 8; i--) {
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->temp_dest != ops[q]) continue;
                if (ins->op == OP_MOV_IMM) {
                    if (bound_imm_idx >= 0) return false; /* const vs const */
                    bound_imm_idx = i;
                    bound_temp = ops[q];
                    bound_val = ins->imm64 ? ins->imm64 : ins->imm;
                }
                break;
            }
        }
    }

    uint32_t ctr_reg;
    if (bound_imm_idx >= 0) {
        if (bound_val <= 0) return false;
        info->bound_imm_idx = bound_imm_idx;
        info->bound_const = bound_val;
        info->bound_temp = bound_temp;
        info->bound_is_src2 = (bound_temp == op2);
        ctr_reg = (bound_temp == op1) ? op2 : op1;
        bool ctr_sext = false;
        info->counter_slot = trace_operand_slot(c, start, cmp_idx, ctr_reg, &ctr_sext);
    } else {
        /* Runtime bound (Sprint 666): both operands are int slot loads
         * with a SEXT32 chain; the counter is the operand whose slot
         * the step stores back, the other operand is the bound. */
        bool sext1 = false, sext2 = false;
        int slot1 = trace_operand_slot(c, start, cmp_idx, op1, &sext1);
        int slot2 = trace_operand_slot(c, start, cmp_idx, op2, &sext2);
        if (!sext1 || !sext2 || slot1 == 0 || slot2 == 0 || slot1 == slot2)
            return false;
        if (step_counter_slot == slot1 && step_counter_slot != slot2) {
            ctr_reg = op1;
            info->counter_slot = slot1;
            info->bound_slot = slot2;
            info->bound_temp = op2;
            info->bound_is_src2 = true;
        } else if (step_counter_slot == slot2 && step_counter_slot != slot1) {
            ctr_reg = op2;
            info->counter_slot = slot2;
            info->bound_slot = slot1;
            info->bound_temp = op1;
            info->bound_is_src2 = false;
        } else {
            return false;
        }
        /* Signed-32 counter and bound only: the clamp/product argument
         * in try_collapse_pair is stated for int bounds. */
        if (zc_temp_tag(c, ctr_reg) != ZC_TAG_INT(ZC_TAGW_4) ||
            zc_temp_tag(c, info->bound_temp) != ZC_TAG_INT(ZC_TAGW_4))
            return false;
        if (!slot_snapshot_safe(c, info->bound_slot)) return false;
        info->bound_runtime = true;
    }
    info->var_temp = ctr_reg;

    /* Exit-test form. The header shape at this point in the pipeline is
     * CMP + COND_SET + JE/JNE (the JCOND fusion runs after regalloc);
     * Sprint 646 read only a JCOND cond, which refused every such
     * header and silently disabled collapse. Derive the exit condition
     * from either shape: JE exits when the COND_SET cc is false, JNE
     * when it is true, JCOND carries the exit cc directly. */
    {
        Instr *tj = ir_get(c, test_idx);
        int exit_cc = -1;
        if (tj->op == OP_JCOND) {
            exit_cc = (int)tj->cond;
        } else if (tj->op == OP_JE || tj->op == OP_JNE) {
            for (int i = test_idx - 1; i > cmp_idx; i--) {
                Instr *cs = ir_get(c, i);
                if (!cs || cs->op == OP_NOP || cs->op == OP_DEAD) continue;
                if (cs->op == OP_COND_SET && cs->temp_dest == tj->temp_src1) {
                    static const int invert_cc[6] = {CC_GE, CC_GT, CC_LE,
                                                     CC_LT, CC_NE, CC_EQ};
                    if (cs->cond <= CC_NE)
                        exit_cc = (tj->op == OP_JE) ? invert_cc[cs->cond]
                                                    : (int)cs->cond;
                }
                break;
            }
        }
        info->lt_form = info->bound_is_src2 ? (exit_cc == CC_GE)
                                            : (exit_cc == CC_LE);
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
        if (!out->lt_form || !in->lt_form) return false;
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
        /* Sprint 666: a zero_san overflow trap in the body checks the
         * index arithmetic the rewrite removes; keep sanitizer shapes
         * scalar-nested so trap points are preserved. */
        if (ins->op == OP_OVF_TRAP) return false;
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

    /* Sprint 666 runtime-bound alias guards. The flat bound snapshots
     * each runtime bound once in the preheader, so a bound slot must
     * not be written anywhere in the nest (directly, or through a
     * pointer: slot_snapshot_safe already refused address-taken,
     * volatile, atomic, static-mirror and capture-mirror slots, and a
     * body store through an unrelated pointer cannot legally reach a
     * slot whose address was never taken; calls in the body are
     * refused above). It must also differ from both counter slots.
     * Counter slots get the same snapshot check: a volatile/atomic
     * counter's accesses are observable and the flat loop does not
     * reproduce the inner counter's. */
    {
        NestedLoopCandidate *both[2] = {out, in};
        for (int q = 0; q < 2; q++) {
            if (both[q]->counter_slot != 0 &&
                !slot_snapshot_safe(c, both[q]->counter_slot))
                return false;
            if (!both[q]->bound_runtime) continue;
            int bs = both[q]->bound_slot;
            if (bs == out->counter_slot || bs == in->counter_slot)
                return false;
            int total = (int)ir_get_count(c);
            for (int i = 0; i < total; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->op == OP_LEA && (int)ins->imm64 == bs) return false;
                if (i >= out->start_idx && i <= out->backedge_idx &&
                    ins->op == OP_MOV_MEM && ins->imm == bs)
                    return false;
            }
        }
        /* The preheader product sequence is inserted immediately before
         * the outer header label and must dominate it: no jump other
         * than the outer backedge may target that label. */
        if (out->bound_runtime || in->bound_runtime) {
            int total = (int)ir_get_count(c);
            for (int i = 0; i < total; i++) {
                if (i == out->backedge_idx) continue;
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if ((ins->op == OP_JMP || ins->op == OP_JE ||
                     ins->op == OP_JNE || ins->op == OP_JL ||
                     ins->op == OP_JLE || ins->op == OP_JG ||
                     ins->op == OP_JCOND) &&
                    (int)ins->label_idx == out->header_label)
                    return false;
            }
            if (c->ir.next_temp_id > 60000) return false;
        }
    }

    /* Constant product must fit within signed 32-bit int. A runtime
     * product is clamped per factor in the preheader (negative bounds
     * give a zero flat trip, matching the nest) and the signed-32
     * index check below bounds the positive case. */
    int64_t total_bound = out->bound_const * in->bound_const;
    if (!out->bound_runtime && !in->bound_runtime &&
        (total_bound <= 0 || total_bound > 0x7FFFFFFF))
        return false;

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
                if (in->bound_runtime) {
                    /* Sprint 666: the MUL factor must be a fresh load of
                     * the inner bound slot (i*m+j), traced through its
                     * SEXT32/copy chain; any other factor (a constant
                     * stride, a different variable) is not the row
                     * length and does not flatten. */
                    uint32_t ops[2] = {m1, m2};
                    for (int q = 0; q < 2; q++) {
                        bool fsext = false;
                        int fslot = trace_operand_slot(c, in->test_idx + 1, k,
                                                       ops[q], &fsext);
                        if (fsext && fslot == in->bound_slot)
                            const_temp = ops[q];
                    }
                    if (const_temp == TEMP_NONE) continue;
                } else {
                    for (int m = k - 1; m >= in->test_idx && m >= k - 8; m--) {
                        Instr *mi = ir_get(c, m);
                        if (mi && mi->op == OP_MOV_IMM && (mi->temp_dest == m1 || mi->temp_dest == m2)) {
                            int64_t mval = mi->imm64 ? mi->imm64 : mi->imm;
                            if (mval == in->bound_const) { const_temp = mi->temp_dest; break; }
                        }
                    }
                    if (const_temp == TEMP_NONE) continue;
                }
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

    /* Sprint 666: inner-header temps die with the inner header. A body
     * use of a temp defined in the inner header, before any body
     * redefinition of that temp id, would read an undefined value in
     * the flat loop (the runtime inner bound temp and the header
     * COND_SET boolean are the plausible cases). Matched index uses
     * are rewritten away below and are exempt. */
    {
        uint32_t hdr_temps[16];
        int nhdr = 0;
        for (int i = in->start_idx; i <= in->test_idx && nhdr < 16; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->temp_dest == TEMP_NONE) continue;
            bool seen = false;
            for (int q = 0; q < nhdr; q++)
                if (hdr_temps[q] == ins->temp_dest) seen = true;
            if (!seen) hdr_temps[nhdr++] = ins->temp_dest;
        }
        bool redefined[16] = {false};
        for (int i = in->test_idx + 1; i < in->step_start_idx; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            bool is_match = false;
            for (int a2 = 0; a2 < match_count; a2++)
                if (matches[a2].mul_idx == i || matches[a2].add_idx == i)
                    is_match = true;
            if (!is_match) {
                uint32_t srcs[2] = {ins->temp_src1, ins->temp_src2};
                for (int q = 0; q < nhdr; q++) {
                    if (redefined[q]) continue;
                    if (srcs[0] == hdr_temps[q] || srcs[1] == hdr_temps[q])
                        return false;
                }
            }
            for (int q = 0; q < nhdr; q++)
                if (ins->temp_dest == hdr_temps[q]) redefined[q] = true;
        }
    }

    /* Sprint 666 overflow basis for a runtime product. The flat
     * counter is the outer int counter, so a product above INT_MAX
     * would wrap it. That case is already undefined in the nest when
     * every iteration unconditionally computes the signed-32 index
     * i*M+j (or i*m+j): the index itself overflows signed int before
     * the nest can finish. Require exactly that shape -- width-4
     * (sign-extending) MUL and ADD with int tags, and no body jump
     * that skips a matched index computation or loops around it
     * (an internal loop could run zero times and never compute the
     * index). Diamond jumps that converge before the index, like the
     * float sNaN canonicalization, do not skip it. */
    if (out->bound_runtime || in->bound_runtime) {
        for (int a = 0; a < match_count; a++) {
            Instr *m_ins = ir_get(c, matches[a].mul_idx);
            Instr *a_ins = ir_get(c, matches[a].add_idx);
            if (m_ins->width != 4 || a_ins->width != 4) return false;
            if (zc_temp_tag(c, m_ins->temp_dest) != ZC_TAG_INT(ZC_TAGW_4) ||
                zc_temp_tag(c, a_ins->temp_dest) != ZC_TAG_INT(ZC_TAGW_4))
                return false;
        }
        for (int i = in->test_idx + 1; i < in->step_start_idx; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            if (ins->op != OP_JMP && ins->op != OP_JE && ins->op != OP_JNE &&
                ins->op != OP_JL && ins->op != OP_JLE && ins->op != OP_JG &&
                ins->op != OP_JCOND)
                continue;
            int tgt = find_label_index(c, (int)ins->label_idx);
            for (int a = 0; a < match_count; a++) {
                int lo = matches[a].mul_idx;
                int hi = matches[a].add_idx;
                if (i < lo && tgt > hi) return false;  /* skips the index */
                if (i > hi && tgt <= lo) return false; /* loops around it */
                if (i > lo && i < hi) return false;    /* inside it */
            }
        }
    }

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
     * 1. Update the outer loop bound to N * M. A constant product
     *    rewrites the bound MOV_IMM in place. A runtime product
     *    (Sprint 666) is computed once in the preheader, immediately
     *    before the outer header label, and the header CMP is pointed
     *    at it; the product temp is never redefined in the flat loop,
     *    so the vectorizer sees an invariant runtime bound and its
     *    whole-chunk + scalar-remainder transform keeps sub-width and
     *    negative totals scalar-exact (the cost guard for runtime
     *    trips). Each runtime factor is clamped to max(bound, 0) with
     *    a mask (bound & -(bound > 0)): a negative outer or inner
     *    bound makes the nest zero-trip, and the clamped product is
     *    then zero instead of the positive product of two negatives
     *    or a 32-bit-wrapped negative product on ILP32 targets.
     */
    if (!out->bound_runtime && !in->bound_runtime) {
        Instr *b_ins = ir_get(c, out->bound_imm_idx);
        b_ins->imm = (int16_t)total_bound;
        b_ins->imm64 = total_bound;
    } else {
        Instr seq[20];
        int seq_n = 0;
        uint32_t factor[2];
        NestedLoopCandidate *both[2] = {out, in};
        for (int q = 0; q < 2; q++) {
            if (!both[q]->bound_runtime) {
                int tc = zc_alloc_temp(c);
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM,
                    .temp_dest = (uint32_t)tc, .temp_src1 = TEMP_NONE,
                    .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                    .flags_in = 0xFF, .imm = (int16_t)both[q]->bound_const,
                    .imm64 = both[q]->bound_const, .label_idx = 0};
                factor[q] = (uint32_t)tc;
                continue;
            }
            int t_load = zc_alloc_temp(c);
            int t_zero = zc_alloc_temp(c);
            int t_gt = zc_alloc_temp(c);
            int t_mask = zc_alloc_temp(c);
            int t_clamp = zc_alloc_temp(c);
            seq[seq_n++] = (Instr){.op = OP_MOV,
                .temp_dest = (uint32_t)t_load, .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                .flags_in = 0xFF, .imm = (int16_t)both[q]->bound_slot,
                .imm64 = both[q]->bound_slot, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_SEXT32,
                .temp_dest = (uint32_t)t_load, .temp_src1 = (uint32_t)t_load,
                .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                .flags_in = 0xFF, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_MOV_IMM,
                .temp_dest = (uint32_t)t_zero, .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_CMP,
                .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)t_load,
                .temp_src2 = (uint32_t)t_zero, .flags_out = 0xFF,
                .flags_in = 0xFF, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_COND_SET,
                .temp_dest = (uint32_t)t_gt, .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE, .cond = CC_GT,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_SUB,
                .temp_dest = (uint32_t)t_mask, .temp_src1 = (uint32_t)t_zero,
                .temp_src2 = (uint32_t)t_gt, .flags_out = 0xFF,
                .flags_in = 0xFF, .label_idx = 0};
            seq[seq_n++] = (Instr){.op = OP_AND,
                .temp_dest = (uint32_t)t_clamp, .temp_src1 = (uint32_t)t_load,
                .temp_src2 = (uint32_t)t_mask, .flags_out = 0xFF,
                .flags_in = 0xFF, .label_idx = 0};
            factor[q] = (uint32_t)t_clamp;
        }
        int t_prod = zc_alloc_temp(c);
        seq[seq_n++] = (Instr){.op = OP_MUL,
            .temp_dest = (uint32_t)t_prod, .temp_src1 = factor[0],
            .temp_src2 = factor[1], .flags_out = 0xFF, .flags_in = 0xFF,
            .label_idx = 0};
        int insert_at = out->start_idx;
        for (int q = 0; q < seq_n; q++)
            ir_insert_at(c, (size_t)(insert_at + q), seq[q]);
        /* Every recorded index at or after the insertion point shifts. */
        int *idx_fields[2][9] = {
            {&out->start_idx, &out->test_idx, &out->step_start_idx,
             &out->step_idx, &out->backedge_idx, &out->exit_idx,
             &out->cmp_idx, &out->bound_imm_idx, NULL},
            {&in->start_idx, &in->test_idx, &in->step_start_idx,
             &in->step_idx, &in->backedge_idx, &in->exit_idx,
             &in->cmp_idx, &in->bound_imm_idx, NULL},
        };
        for (int q = 0; q < 2; q++)
            for (int f = 0; idx_fields[q][f]; f++)
                if (*idx_fields[q][f] >= insert_at)
                    *idx_fields[q][f] += seq_n;
        for (int a = 0; a < match_count; a++) {
            if (matches[a].mul_idx >= insert_at) matches[a].mul_idx += seq_n;
            if (matches[a].add_idx >= insert_at) matches[a].add_idx += seq_n;
        }
        Instr *cmp_ins = ir_get(c, out->cmp_idx);
        if (out->bound_is_src2) cmp_ins->temp_src2 = (uint32_t)t_prod;
        else cmp_ins->temp_src1 = (uint32_t)t_prod;
        c->ir.cfg.valid = false;
    }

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
        m_ins->cond = 0;
        m_ins->width = 0;
        m_ins->imm = 0;
        m_ins->imm64 = 0;

        a_ins->op = OP_MOV_REG;
        a_ins->temp_src1 = matches[a].add_src_temp;
        a_ins->temp_src2 = TEMP_NONE;
        a_ins->cond = 0;
        a_ins->width = 0;
        a_ins->imm = 0;
        a_ins->imm64 = 0;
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
