/* PASS: loop_fusion   FILE: src/zero_cc/opt/opt_loop_fusion.c
 * Merges two adjacent countable loops with the same iteration space into one
 * loop. Runs at -O3, before loop_collapse.
 * REQUIRES:   cfg_build() succeeds with at least 2 loops (first 32 examined);
 *             each loop has a header label, a backedge JMP, an exit test
 *             jump whose exit label lies outside it, an exact unit-step (+1)
 *             induction counter compared directly against the loop bound,
 *             identical comparison/branch condition, equal bounds (same
 *             constant or same invariant bound temp), and equal constant
 *             initial values; loop 1 exits before loop 2 starts.
 * PRESERVES:  rebuilds the IR into a new arena: loop 2's body is spliced into
 *             loop 1 with its counter renamed to loop 1's counter; loop 2's
 *             header, test, step, backedge and loop 1's old exit label are
 *             emitted as OP_NOP. Only one pair is fused per call.
 * REFUSES:    functions with setjmp; pairs where any memory access in loop 1
 *             and loop 2 may alias across WAW, WAR, or RAW (must be proven
 *             disjoint via TBAA, restrict groups, or distinct global/stack
 *             origins); any call, asm, atomic, fence, trap, div/mod, volatile,
 *             stack-slot access, or x87 op; non-pure setup between loops;
 *             cross-loop temp interference; live-out l2 counter.
 * ASSUMES:    ISO C99 6.5p7 strict aliasing and restrict groups hold via
 *             zero_cc_alias_query.
 * GATES:      make test-driver, make test-opt, opt_contracts_diff.py.
 */
/*
 * Loop Fusion / Jamming Optimization Pass (Sprint 215, hardened Sprint 1491)
 *
 * Merges adjacent loops with identical iteration spaces and provably disjoint
 * memory/temp dependencies into a single loop.
 */

#include "zero_cc/opt/opt_loop_fusion.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_alias.h"
#include "zero_cc/opt/opt_profile.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/ir/ir_opcode_class.h"

#define MAX_FUSIBLE_LOOPS 32
#define MAX_FUSION_MEM_OPS 32

typedef struct {
    int header_label;
    int exit_label;
    int start_idx;       /* header OP_LABEL instruction index */
    int test_idx;        /* conditional exit jump instruction index */
    int body_start_idx;  /* first body instruction */
    int body_end_idx;    /* last body instruction (before step) */
    int step_idx;        /* induction variable increment instruction */
    int backedge_idx;    /* unconditional jump back to header */
    int exit_idx;        /* position of exit label in IR */
    uint32_t var_temp;   /* induction variable virtual register */
    uint32_t bound_temp; /* loop bound virtual register */
    int64_t bound_const; /* constant bound if has_const_bound */
    int64_t init_const;  /* constant initial induction value */
    Opcode test_op;      /* exit branch opcode */
    int cmp_cond;        /* OP_COND_SET cond if used, else -1 */
    bool var_is_src1;    /* true if var_temp is OP_CMP temp_src1 */
    bool has_const_bound;
    bool has_const_init;
} FusibleLoopInfo;

static inline bool is_terminal_or_branch(Opcode op) {
    return (op == OP_LABEL || op == OP_JMP || op == OP_JMP_INDIRECT ||
            op == OP_JMP_LABEL || op == OP_JE || op == OP_JNE ||
            op == OP_JL || op == OP_JLE || op == OP_JG || op == OP_JCOND ||
            op == OP_RET || op == OP_EPILOGUE || op == OP_CALL ||
            op == OP_CALL_INDIRECT || op == OP_SYSCALL || op == OP_CLONE ||
            op == OP_ASM || op == OP_SETJMP || op == OP_LONGJMP ||
            op == OP_NONLOCAL_GOTO);
}

static bool fusion_is_load_op(Opcode op) {
    switch (op) {
        case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_LOAD64: case OP_DEREF: case OP_FLOAD:
        case OP_VLOAD: case OP_VLOADSS: case OP_VLOADSD:
        case OP_VLOADSS_RAW: case OP_V256_LOAD: case OP_V512_LOAD:
            return true;
        default:
            return false;
    }
}

static bool fusion_is_store_op(Opcode op) {
    switch (op) {
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32:
        case OP_STORE_64: case OP_FSTORE: case OP_VSTORE:
        case OP_VSTORESS: case OP_VSTORESD: case OP_VSTORESS_RAW:
        case OP_V256_STORE: case OP_V512_STORE:
            return true;
        default:
            return false;
    }
}

static uint32_t fusion_mem_addr(const Instr *ins) {
    if (!ins) return TEMP_NONE;
    switch (ins->op) {
        case OP_STORE_BYTE: case OP_STORE_16:
        case OP_STORE_32: case OP_STORE_64:
            return ins->temp_src2;
        default:
            return ins->temp_src1;
    }
}

static bool fusion_is_unsafe_op(const Instr *ins) {
    if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) return false;
    if (is_terminal_or_branch(ins->op)) return true;
    uint32_t f = ir_op_flags(ins->op);
    if (f & (IR_OPF_CALL | IR_OPF_CALL_ARG | IR_OPF_ATOMIC | IR_OPF_MFENCE |
             IR_OPF_TRAP | IR_OPF_OVF_TRAP | IR_OPF_SETJMP | IR_OPF_NLGOTO |
             IR_OPF_ASM | IR_OPF_ASM_PAYLOAD | IR_OPF_VLA | IR_OPF_PUSH_POP |
             IR_OPF_STACK_ALIGN | IR_OPF_PROLOGUE | IR_OPF_EPILOGUE |
             IR_OPF_RET | IR_OPF_KWRITE | IR_OPF_STORE64 | IR_OPF_MOV_MEM |
             IR_OPF_PARAM_SAVE | IR_OPF_CALLEE_SAVE))
        return true;
    if ((f & IR_OPF_MEM_WRITE_EXT) && !fusion_is_store_op(ins->op)) return true;
    if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && ins->imm < 0) return true;
    switch (ins->op) {
        case OP_DIV: case OP_MOD: case OP_DIV64: case OP_MOD64:
        case OP_UDIV64: case OP_UMOD64:
        case OP_LOAD128: case OP_STORE128: case OP_VOLATILE_LOAD128:
        case OP_FLD_M64REAL: case OP_FLD_M80REAL:
        case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL:
        case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return true;
        default:
            return false;
    }
}

static bool fusion_resolve_const_before(ZeroCCCompiler *c, int from, uint32_t t, int64_t *out) {
    if (t == TEMP_NONE) return false;
    for (int i = from - 1; i >= 0; i--) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_dest == t) {
            if (ins->op == OP_MOV_IMM) {
                *out = ins->imm64 ? ins->imm64 : ins->imm;
                return true;
            }
            return false;
        }
        if (is_terminal_or_branch(ins->op)) return false;
    }
    return false;
}

static int find_label_pos(ZeroCCCompiler *c, int label_idx) {
    size_t count = ir_get_count(c);
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LABEL && (int)ins->label_idx == label_idx) {
            return (int)i;
        }
    }
    return -1;
}

/* Trace an address temp back to a single base carrier (global symbol or stack LEA).
 * kind: 0 = unknown, 1 = global symbol, 2 = stack LEA. */
static int fusion_trace_base(ZeroCCCompiler *c, int pos, uint32_t addr,
                             int depth, const char **sym_out) {
    if (depth > 8 || addr == TEMP_NONE) return 0;
    const Instr *d = NULL;
    int def = -1;
    for (int i = pos - 1; i >= 0; i--) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_dest == addr) { d = ins; def = i; break; }
    }
    if (!d) return 0;
    if (d->op == OP_MOV_GLOBAL) {
        const char *sym = (const char *)(intptr_t)d->imm64;
        if (sym && (uintptr_t)sym > 0x10000) { *sym_out = sym; return 1; }
        return 0;
    }
    if (d->op == OP_LEA) return 2;
    if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE)
        return fusion_trace_base(c, def, d->temp_src1, depth + 1, sym_out);
    if (d->op == OP_ADD || d->op == OP_ADD_IMM) {
        const char *s1 = NULL, *s2 = NULL;
        int k1 = (d->temp_src1 != TEMP_NONE)
            ? fusion_trace_base(c, def, d->temp_src1, depth + 1, &s1) : 0;
        int k2 = (d->temp_src2 != TEMP_NONE)
            ? fusion_trace_base(c, def, d->temp_src2, depth + 1, &s2) : 0;
        if (k1 != 0 && k2 != 0) return 0;
        if (k1 != 0) { *sym_out = s1; return k1; }
        if (k2 != 0) { *sym_out = s2; return k2; }
    }
    return 0;
}

static bool fusion_mem_disjoint(ZeroCCCompiler *c, int pos1, const Instr *i1,
                                int pos2, const Instr *i2) {
    uint32_t a1 = fusion_mem_addr(i1);
    uint32_t a2 = fusion_mem_addr(i2);
    if (zero_cc_alias_query(c, i1->op, a1, i1->alias_group,
                            i2->op, a2, i2->alias_group) == ALIAS_NO)
        return true;
    const char *s1 = NULL, *s2 = NULL;
    int k1 = fusion_trace_base(c, pos1, a1, 0, &s1);
    int k2 = fusion_trace_base(c, pos2, a2, 0, &s2);
    if (k1 == 1 && k2 == 1 && s1 && s2 && strcmp(s1, s2) != 0) return true;
    if ((k1 == 1 && k2 == 2) || (k1 == 2 && k2 == 1)) return true;
    return false;
}

static bool analyze_fusible_loop(ZeroCCCompiler *c, int start, int end, FusibleLoopInfo *info) {
    if (end - start < 4) return false;
    memset(info, 0, sizeof(*info));

    Instr *hdr = ir_get(c, start);
    if (!hdr || hdr->op != OP_LABEL) return false;

    Instr *back = ir_get(c, end);
    if (!back || back->op != OP_JMP || (int)back->label_idx != (int)hdr->label_idx) return false;

    info->header_label = (int)hdr->label_idx;
    info->start_idx = start;
    info->backedge_idx = end;

    int test_idx = -1;
    int exit_label = -1;
    for (int i = start + 1; i <= start + 8 && i < end; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_JE || ins->op == OP_JNE || ins->op == OP_JL ||
            ins->op == OP_JLE || ins->op == OP_JG || ins->op == OP_JCOND) {
            test_idx = i;
            exit_label = (int)ins->label_idx;
            info->test_op = ins->op;
            break;
        }
    }
    if (test_idx < 0 || exit_label < 0) return false;

    int exit_pos = find_label_pos(c, exit_label);
    if (exit_pos < end) return false;

    info->test_idx = test_idx;
    info->exit_label = exit_label;
    info->exit_idx = exit_pos;

    /* Identify an exact +1 induction increment right before the backedge. */
    int step_idx = -1;
    uint32_t var_temp = TEMP_NONE;
    for (int i = end - 1; i > test_idx; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->op == OP_INC && ins->temp_dest != TEMP_NONE) {
            step_idx = i;
            var_temp = ins->temp_dest;
            break;
        }
        if (ins->op == OP_ADD_IMM && ins->temp_dest != TEMP_NONE &&
            ins->temp_src1 == ins->temp_dest &&
            ((ins->imm64 == 1) || (ins->imm64 == 0 && ins->imm == 1))) {
            step_idx = i;
            var_temp = ins->temp_dest;
            break;
        }
        if (ins->op == OP_ADD && ins->temp_dest != TEMP_NONE) {
            uint32_t other = TEMP_NONE;
            if (ins->temp_src1 == ins->temp_dest) other = ins->temp_src2;
            else if (ins->temp_src2 == ins->temp_dest) other = ins->temp_src1;
            int64_t step_v = 0;
            if (other != TEMP_NONE && fusion_resolve_const_before(c, i, other, &step_v) &&
                step_v == 1) {
                step_idx = i;
                var_temp = ins->temp_dest;
                break;
            }
        }
        break; /* Step must be the last non-NOP instruction before the backedge. */
    }
    if (step_idx < 0 || var_temp == TEMP_NONE) return false;

    info->step_idx = step_idx;
    info->var_temp = var_temp;
    info->body_start_idx = test_idx + 1;
    info->body_end_idx = step_idx - 1;
    if (info->body_end_idx < info->body_start_idx) return false;

    int cmp_idx = -1;
    info->cmp_cond = -1;
    for (int i = test_idx - 1; i > start; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->op == OP_COND_SET && info->cmp_cond < 0) {
            info->cmp_cond = (int)ins->cond;
            continue;
        }
        if (ins->op == OP_CMP) {
            cmp_idx = i;
            break;
        }
    }
    if (cmp_idx < 0) return false;

    Instr *cmp_ins = ir_get(c, cmp_idx);
    uint32_t op1 = cmp_ins->temp_src1;
    uint32_t op2 = cmp_ins->temp_src2;
    if (op1 == var_temp && op2 != TEMP_NONE && op2 != var_temp) {
        info->bound_temp = op2;
        info->var_is_src1 = true;
    } else if (op2 == var_temp && op1 != TEMP_NONE && op1 != var_temp) {
        info->bound_temp = op1;
        info->var_is_src1 = false;
    } else {
        return false;
    }

    info->has_const_bound = fusion_resolve_const_before(c, start, info->bound_temp, &info->bound_const);
    info->has_const_init = fusion_resolve_const_before(c, start, var_temp, &info->init_const);
    if (!info->has_const_init) return false;

    /* Verify body purity and invariance of var_temp / bound_temp inside the body. */
    for (int i = info->body_start_idx; i <= info->body_end_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (fusion_is_unsafe_op(ins)) return false;
        if (ins->temp_dest == var_temp || ins->temp_dest == info->bound_temp) return false;
    }

    return true;
}

static bool check_fusion_safety(ZeroCCCompiler *c, FusibleLoopInfo *l1, FusibleLoopInfo *l2) {
    /* Must have identical iteration-space shape: init, comparison, bound. */
    if (!l1->has_const_init || !l2->has_const_init || l1->init_const != l2->init_const)
        return false;
    if (l1->test_op != l2->test_op || l1->cmp_cond != l2->cmp_cond ||
        l1->var_is_src1 != l2->var_is_src1)
        return false;
    if (l1->has_const_bound && l2->has_const_bound) {
        if (l1->bound_const != l2->bound_const) return false;
    } else if (!l1->has_const_bound && !l2->has_const_bound) {
        if (l1->bound_temp != l2->bound_temp) return false;
    } else {
        return false;
    }

    /* Loop 1's exit label must only be targeted by Loop 1's exit branch. */
    size_t count = ir_get_count(c);
    for (size_t i = 0; i < count; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || (int)i == l1->test_idx) continue;
        if ((ins->op == OP_JMP || ins->op == OP_JE || ins->op == OP_JNE ||
             ins->op == OP_JL || ins->op == OP_JLE || ins->op == OP_JG ||
             ins->op == OP_JCOND) && (int)ins->label_idx == l1->exit_label)
            return false;
    }

    /* Between L1 exit and L2 start, allow only pure constant/address setup
     * (never loads, stores, calls, traps, or uses of temps defined in L1). */
    for (int i = l1->exit_idx + 1; i < l2->start_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->op != OP_MOV_IMM && ins->op != OP_FMOV_IMM &&
            ins->op != OP_MOV_GLOBAL && ins->op != OP_LEA && ins->op != OP_LEA_RIP)
            return false;
        if (ins->temp_dest == l1->var_temp || ins->temp_dest == l1->bound_temp)
            return false;
    }

    /* l2->var_temp is eliminated by fusion, so it must not be read after L2. */
    for (size_t i = (size_t)l2->backedge_idx + 1; i < count; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_src1 == l2->var_temp || ins->temp_src2 == l2->var_temp)
            return false;
        if (ins->temp_dest == l2->var_temp) break;
    }

    /* Reject cross-loop temp interference (any temp written by one body and
     * read or written by the other). */
    for (int i = l1->body_start_idx; i <= l1->body_end_idx; i++) {
        const Instr *i1 = ir_get(c, i);
        if (!i1 || i1->op == OP_NOP || i1->op == OP_DEAD) continue;
        for (int j = l2->body_start_idx; j <= l2->body_end_idx; j++) {
            const Instr *i2 = ir_get(c, j);
            if (!i2 || i2->op == OP_NOP || i2->op == OP_DEAD) continue;
            if (i1->temp_dest != TEMP_NONE &&
                (i2->temp_dest == i1->temp_dest || i2->temp_src1 == i1->temp_dest ||
                 i2->temp_src2 == i1->temp_dest))
                return false;
            if (i2->temp_dest != TEMP_NONE &&
                (i1->temp_src1 == i2->temp_dest || i1->temp_src2 == i2->temp_dest))
                return false;
        }
    }

    /* Collect all loads and stores in Loop 1 and Loop 2. */
    int l1_loads[MAX_FUSION_MEM_OPS], l1_load_n = 0;
    int l1_stores[MAX_FUSION_MEM_OPS], l1_store_n = 0;
    int l2_loads[MAX_FUSION_MEM_OPS], l2_load_n = 0;
    int l2_stores[MAX_FUSION_MEM_OPS], l2_store_n = 0;

    for (int i = l1->body_start_idx; i <= l1->body_end_idx; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (fusion_is_load_op(ins->op)) {
            if (l1_load_n >= MAX_FUSION_MEM_OPS) return false;
            l1_loads[l1_load_n++] = i;
        } else if (fusion_is_store_op(ins->op)) {
            if (l1_store_n >= MAX_FUSION_MEM_OPS) return false;
            l1_stores[l1_store_n++] = i;
        }
    }
    for (int i = l2->body_start_idx; i <= l2->body_end_idx; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (fusion_is_load_op(ins->op)) {
            if (l2_load_n >= MAX_FUSION_MEM_OPS) return false;
            l2_loads[l2_load_n++] = i;
        } else if (fusion_is_store_op(ins->op)) {
            if (l2_store_n >= MAX_FUSION_MEM_OPS) return false;
            l2_stores[l2_store_n++] = i;
        }
    }

    /* Require proven disjointness for all WAW (S1,S2), WAR (L1,S2), and RAW (S1,L2). */
    for (int s1 = 0; s1 < l1_store_n; s1++) {
        const Instr *is1 = ir_get(c, l1_stores[s1]);
        for (int s2 = 0; s2 < l2_store_n; s2++) {
            if (!fusion_mem_disjoint(c, l1_stores[s1], is1,
                                     l2_stores[s2], ir_get(c, l2_stores[s2])))
                return false;
        }
        for (int r2 = 0; r2 < l2_load_n; r2++) {
            if (!fusion_mem_disjoint(c, l1_stores[s1], is1,
                                     l2_loads[r2], ir_get(c, l2_loads[r2])))
                return false;
        }
    }
    for (int r1 = 0; r1 < l1_load_n; r1++) {
        const Instr *ir1 = ir_get(c, l1_loads[r1]);
        for (int s2 = 0; s2 < l2_store_n; s2++) {
            if (!fusion_mem_disjoint(c, l1_loads[r1], ir1,
                                     l2_stores[s2], ir_get(c, l2_stores[s2])))
                return false;
        }
    }

    return true;
}

/* Execute loop fusion transformation */
static bool fuse_loops(ZeroCCCompiler *c, FusibleLoopInfo *l1, FusibleLoopInfo *l2) {
    size_t count = ir_get_count(c);
    int l2_body_len = l2->body_end_idx - l2->body_start_idx + 1;

    IRArena new_arena;
    if (!ir_arena_init(&new_arena, count + l2_body_len + 16)) {
        return false;
    }

    /* Build combined IR stream */
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;

        if ((int)i == l1->start_idx) {
            /* Hoist pure setup instructions between L1 and L2 before L1 starts */
            for (int k = l1->exit_idx + 1; k < l2->start_idx; k++) {
                Instr *setup = ir_get(c, k);
                if (!setup || setup->op == OP_NOP) continue;
                if (setup->temp_dest != l2->var_temp) {
                    ir_arena_emit(&new_arena, *setup);
                }
            }
        }

        if ((int)i == l1->test_idx) {
            /* Redirect Loop 1 exit jump directly to Loop 2's exit label */
            Instr redirected_test = *ins;
            redirected_test.label_idx = (uint16_t)l2->exit_label;
            ir_arena_emit(&new_arena, redirected_test);
            continue;
        }

        if ((int)i == l1->step_idx) {
            /* Splice Loop 2's body right before Loop 1's induction step */
            for (int k = l2->body_start_idx; k <= l2->body_end_idx; k++) {
                Instr *l2_ins = ir_get(c, k);
                if (!l2_ins || l2_ins->op == OP_NOP) continue;
                Instr spliced = *l2_ins;
                /* Remap Loop 2's induction variable uses to Loop 1's induction variable */
                if (spliced.temp_src1 == l2->var_temp) spliced.temp_src1 = l1->var_temp;
                if (spliced.temp_src2 == l2->var_temp) spliced.temp_src2 = l1->var_temp;
                ir_arena_emit(&new_arena, spliced);
            }
            /* Emit Loop 1's step */
            ir_arena_emit(&new_arena, *ins);
            continue;
        }

        /* NOP out hoisted setup instructions between L1 and L2 */
        if ((int)i > l1->exit_idx && (int)i < l2->start_idx) {
            Instr nop = {
                .op = OP_NOP,
                .temp_dest = TEMP_NONE,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = 0,
                .imm64 = 0,
                .label_idx = 0
            };
            ir_arena_emit(&new_arena, nop);
            continue;
        }

        /* NOP out Loop 2's instructions (header through backedge) */
        if ((int)i >= l2->start_idx && (int)i <= l2->backedge_idx) {
            Instr nop = {
                .op = OP_NOP,
                .temp_dest = TEMP_NONE,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = 0,
                .imm64 = 0,
                .label_idx = 0
            };
            ir_arena_emit(&new_arena, nop);
            continue;
        }

        /* NOP out Loop 1's old exit label */
        if ((int)i == l1->exit_idx) {
            Instr nop = {
                .op = OP_NOP,
                .temp_dest = TEMP_NONE,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = 0,
                .imm64 = 0,
                .label_idx = 0
            };
            ir_arena_emit(&new_arena, nop);
            continue;
        }

        /* Emit original instruction */
        ir_arena_emit(&new_arena, *ins);
    }

    ir_arena_free(&c->ir.arena);
    c->ir.arena = new_arena;
    c->ir.cfg_version++;
    return true;
}

/* Public entry point: Loop Fusion Optimization Pass */
void opt_loop_fusion(ZeroCCCompiler *c) {
    if (!c || c->lowering.has_setjmp) return;
    if (!cfg_build(c)) return;

    ZeroCCCFG *cfg = &c->ir.cfg;
    if (cfg->loop_count < 2) return;

    FusibleLoopInfo loops[MAX_FUSIBLE_LOOPS];
    int fusible_count = 0;

    int nloops = cfg->loop_count > MAX_FUSIBLE_LOOPS ? MAX_FUSIBLE_LOOPS : cfg->loop_count;
    for (int l = 0; l < nloops; l++) {
        int h = cfg->loops[l].header;
        int u = cfg->loops[l].backedge_from;
        if (h < 0 || h >= cfg->block_count || u < 0 || u >= cfg->block_count) continue;

        int start = (int)cfg->blocks[h].start;
        int end = (int)cfg->blocks[u].end - 1;

        if (analyze_fusible_loop(c, start, end, &loops[fusible_count])) {
            fusible_count++;
        }
    }

    if (fusible_count < 2) return;

    /* Scan adjacent pairs for fusion */
    for (int i = 0; i < fusible_count - 1; i++) {
        FusibleLoopInfo *l1 = &loops[i];
        FusibleLoopInfo *l2 = &loops[i + 1];

        if (l1->exit_idx <= l2->start_idx && check_fusion_safety(c, l1, l2)) {
            if (fuse_loops(c, l1, l2)) {
                break;
            }
        }
    }
}
