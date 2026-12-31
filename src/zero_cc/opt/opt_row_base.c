/* PASS: row_base, late x86-64 LICM for scalar double array addresses.
 * Hoist a proven row base and, for the matching dot-product shape only,
 * the second load's invariant column base. Use fresh IDs for new lifetimes.
 * Keep plain loads, ordered FP, the varying stride and the original CFG. */
#include "zero_cc/opt/opt_row_base.h"

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/isa/x86/x86_64_common.h"

#define ROW_BASE_OPS 5
#define ROW_LOAD_OPS 10

typedef struct {
    size_t header;
    size_t at[ROW_LOAD_OPS];
} RowBasePlan;

static bool row_constituents(const ZeroCCType *t) {
    return t && !t->is_volatile && !t->is_atomic;
}

static bool row_static_stride(ZeroCCCompiler *c, const Instr *addr, int64_t stride) {
    if (stride <= 8 || !addr->imm64) return false;
    const ZeroCCGlobalVar *g = find_global_var(c, (const char *)(intptr_t)addr->imm64);
    if (!g || !g->is_static || !zc_global_binds_locally(c, g) || g->is_tls || g->alias_target[0] ||
        g->section[0] || g->type.tag != TYPE_ARRAY || !g->type.array_len)
        return false;
    const ZeroCCType *row = g->type.base;
    return row_constituents(&g->type) && row_constituents(row) &&
           row->tag == TYPE_ARRAY && row->array_len && row->size == (uint64_t)stride &&
           row_constituents(row->base) && row->base->tag == TYPE_DOUBLE && row->base->size == 8;
}

static bool row_unsupported(Opcode op) {
    return ir_op_has_flags(op, IR_OPF_SETJMP | IR_OPF_NLGOTO | IR_OPF_ASM) ||
           op == OP_JMP_INDIRECT || op == OP_LEA_LABEL || op == OP_JMP_LABEL ||
           op == OP_V128_SCATTER || op == OP_RVV_VSSE || op == OP_RVV_VSUXEI;
}

static bool row_loop_shape(ZeroCCCompiler *c, int h, int latch) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    if (h <= 0 || latch != h + 2) return false;
    const ZeroCCBlock *p = &cfg->blocks[h - 1], *a = &cfg->blocks[h];
    const ZeroCCBlock *b = &cfg->blocks[h + 1], *z = &cfg->blocks[latch];
    if (!p->reachable || p->end != a->start || p->succ_count != 1 || p->succ[0] != h ||
        !a->reachable || a->pred_count != 2 || a->succ_count != 2 ||
        !b->reachable || b->pred_count != 1 || b->preds[0] != h ||
        b->succ_count != 1 || b->succ[0] != latch || z->pred_count != 1 ||
        z->preds[0] != h + 1 || z->succ_count != 1 || z->succ[0] != h)
        return false;
    if (!((a->preds[0] == h - 1 && a->preds[1] == latch) ||
          (a->preds[1] == h - 1 && a->preds[0] == latch))) return false;
    if (!((a->succ[0] == h + 1 && a->succ[1] > latch) ||
          (a->succ[1] == h + 1 && a->succ[0] > latch))) return false;
    if (ir_get(c, a->start)->op != OP_LABEL || ir_get(c, z->end - 1)->op != OP_JMP ||
        ir_op_has_flags(ir_get(c, p->end - 1)->op, IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_RET))
        return false;

    /* New arithmetic may clobber machine flags. The header must set its
     * own, with no flag-reading op before CMP. At the old site the next
     * ops are a sign-extend, immediate, and a nonzero shift, so there too
     * no consumer can observe the removed address arithmetic's flags. */
    bool compared = false, nested = false;
    for (size_t i = a->start; i < a->end; i++) {
        const Instr *x = ir_get(c, i);
        if (x->op == OP_NOP || x->op == OP_DEAD || x->op == OP_LABEL) continue;
        if (!compared && (x->op == OP_SEXT32 || x->op == OP_MOV_IMM || x->op == OP_MOV_REG))
            continue;
        if (!compared && x->op == OP_CMP) { compared = true; continue; }
        if (compared && (x->op == OP_COND_SET || x->op == OP_JE || x->op == OP_JNE)) continue;
        return false;
    }
    for (size_t i = b->start; i < z->end; i++) {
        const Instr *x = ir_get(c, i);
        if (ir_op_has_flags(x->op, IR_OPF_CALL | IR_OPF_TRAP) ||
            x->op == OP_SYSCALL || x->op == OP_CLONE) return false;
    }
    for (int i = 0; i < cfg->loop_count; i++) {
        const ZeroCCLoop *l = &cfg->loops[i];
        if (l->header < h && l->backedge_from > latch &&
            cfg_block_dominates(cfg, l->header, h)) nested = true;
    }
    return compared && nested;
}

static bool row_index_available(ZeroCCCompiler *c, int h, int latch, uint32_t index) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    if (!zc_temp_is_user(index)) return false;
    for (size_t i = cfg->blocks[h].start; i < cfg->blocks[latch].end; i++) {
        const Instr *x = ir_get(c, i);
        if (x->op != OP_NOP && x->op != OP_DEAD && x->temp_dest == index) return false;
    }
    for (int b = h - 1; b >= 0; b--) {
        if (!cfg_block_dominates(cfg, b, h - 1)) continue;
        for (size_t i = cfg->blocks[b].start; i < cfg->blocks[b].end; i++) {
            const Instr *x = ir_get(c, i);
            if (x->temp_dest == index && (x->op == OP_MOV_IMM || x->op == OP_MOV_REG ||
                 x->op == OP_ADD || x->op == OP_SEXT32)) return true;
        }
    }
    return false;
}

static bool row_single_use(ZeroCCCompiler *c, size_t def, size_t use) {
    size_t first;
    uint32_t t = ir_get(c, def)->temp_dest;
    return cfg_temp_reaching_use_count(c, def, t, &first, NULL) == 1 && first == use;
}

static bool row_scan_load(ZeroCCCompiler *c, size_t start, size_t end, size_t at[ROW_LOAD_OPS]) {
    static const Opcode ops[ROW_LOAD_OPS] = {
        OP_MOV_GLOBAL, OP_SEXT32, OP_MOV_IMM, OP_MUL, OP_ADD,
        OP_SEXT32, OP_MOV_IMM, OP_SHL, OP_ADD, OP_VLOADSD
    };
    const Instr *x[ROW_LOAD_OPS];
    size_t n = 0;
    for (size_t i = start; i < end && n < ROW_LOAD_OPS; i++) {
        const Instr *ins = ir_get(c, i);
        if (ins->op == OP_NOP || ins->op == OP_DEAD || ins->op == OP_LABEL) continue;
        if (ins->op != ops[n] || !zc_temp_is_user(ins->temp_dest) ||
            (n != 1 && n != 5 && ins->width)) return false;
        at[n] = i;
        x[n++] = ins;
    }
    return n == ROW_LOAD_OPS && x[3]->temp_src1 == x[1]->temp_dest &&
           x[3]->temp_src2 == x[2]->temp_dest && x[4]->temp_src1 == x[0]->temp_dest &&
           x[4]->temp_src2 == x[3]->temp_dest && x[7]->temp_src1 == x[5]->temp_dest &&
           x[7]->temp_src2 == x[6]->temp_dest && x[8]->temp_src1 == x[4]->temp_dest &&
           x[8]->temp_src2 == x[7]->temp_dest && x[9]->temp_src1 == x[8]->temp_dest &&
           x[6]->imm64 == 3 && x[5]->temp_src1 != x[1]->temp_src1 &&
           row_static_stride(c, x[0], x[2]->imm64);
}

static bool row_match(ZeroCCCompiler *c, int h, int latch, RowBasePlan *plan) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    const ZeroCCBlock *body = &cfg->blocks[h + 1];
    if (!row_scan_load(c, body->start, body->end, plan->at) ||
        !row_index_available(c, h, latch, ir_get(c, plan->at[1])->temp_src1)) return false;
    static const size_t uses[ROW_BASE_OPS] = {4, 3, 3, 4, 8};
    for (size_t i = 0; i < ROW_BASE_OPS; i++)
        if (!row_single_use(c, plan->at[i], plan->at[uses[i]])) return false;
    plan->header = cfg->blocks[h].start;
    return true;
}

/* Match the complementary B[k][j] immediately after a proven A[i][k].
 * The same k feeds both loads; only B's column j is loop-invariant.
 * Restrict the rest of the body to the scalar multiply/add, so no reader
 * can see flags from the reassociated address. The latch recomputes its
 * counter; the header overwrites flags at the next comparison. */
static bool column_match(ZeroCCCompiler *c, int h, int latch, const RowBasePlan *row,
                         size_t at[ROW_LOAD_OPS]) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    const ZeroCCBlock *body = &cfg->blocks[h + 1], *tail = &cfg->blocks[latch];
    if (!row_scan_load(c, row->at[9] + 1, body->end, at)) return false;
    const uint32_t ak = ir_get(c, row->at[5])->temp_src1;
    const uint32_t bk = ir_get(c, at[1])->temp_src1;
    const uint32_t bj = ir_get(c, at[5])->temp_src1;
    if (ak != bk || !row_index_available(c, h, latch, bj)) return false;
    const uint32_t lhs = ir_get(c, row->at[9])->temp_dest;
    const uint32_t rhs = ir_get(c, at[9])->temp_dest;
    uint32_t product = TEMP_NONE;
    bool add = false;
    for (size_t i = at[9] + 1; i < body->end; i++) {
        const Instr *x = ir_get(c, i);
        if (x->op == OP_NOP || x->op == OP_DEAD) continue;
        if (product == TEMP_NONE && x->op == OP_FMUL && x->temp_src1 == lhs && x->temp_src2 == rhs &&
            zc_temp_is_user(x->temp_dest)) product = x->temp_dest;
        else if (!add && product != TEMP_NONE && x->op == OP_FADD && x->temp_src2 == product) add = true;
        else return false;
    }
    if (!add) return false;
    for (size_t i = tail->start; i < tail->end; i++) {
        Opcode op = ir_get(c, i)->op;
        if (op != OP_LABEL && op != OP_NOP && op != OP_DEAD && op != OP_MOV_IMM &&
            op != OP_MOV_REG && op != OP_SEXT32 && op != OP_ADD && op != OP_JMP)
            return false;
    }
    static const size_t uses[ROW_LOAD_OPS - 1] = {4, 3, 3, 4, 8, 7, 7, 8, 9};
    for (size_t i = 0; i < ROW_LOAD_OPS - 1; i++)
        if (!row_single_use(c, at[i], at[uses[i]])) return false;
    return true;
}

static uint32_t row_temp(ZeroCCCompiler *c, uint8_t tag) {
    uint32_t t = (uint32_t)zc_alloc_temp(c);
    zc_temp_tag_set(c, t, tag);
    return t;
}

static void column_preheader(ZeroCCCompiler *c, const size_t *at, Instr *col) {
    static const size_t moved[ROW_BASE_OPS] = {0, 5, 6, 7, 8};
    for (size_t i = 0; i < ROW_BASE_OPS; i++) {
        col[i] = *ir_get(c, at[moved[i]]);
        col[i].temp_dest = row_temp(c, i == 0 || i == 4 ? ZC_TAG_PTR : ZC_TAG_INT(ZC_TAGW_8));
    }
    col[3].temp_src1 = col[1].temp_dest;
    col[3].temp_src2 = col[2].temp_dest;
    col[4].temp_src1 = col[0].temp_dest;
    col[4].temp_src2 = col[3].temp_dest;
}

static bool column_rewrite(size_t i, const size_t *at, uint32_t base, uint32_t off, Instr *x) {
    if (i == at[0] || i == at[5] || i == at[6] || i == at[7] || i == at[8]) return false;
    if (i == at[3]) x->temp_dest = off;
    if (i == at[4]) {
        x->temp_dest = off;
        x->temp_src1 = off;
        x->temp_src2 = base;
        /* column_match proved there is no observer of the old address
         * flags: scalar load/FP only, then the closed latch and CMP. */
        x->imm64 = X86_COLUMN_LOAD_ADD;
    }
    if (i == at[9]) x->temp_src1 = off;
    return true;
}

static void row_apply(ZeroCCCompiler *c, const RowBasePlan *p, const size_t *column) {
    const size_t count = ir_get_count(c);
    IRArena arena;
    if (!ir_arena_init(&arena, count + 2 * ROW_BASE_OPS)) return;
    Instr row[ROW_BASE_OPS];
    for (size_t i = 0; i < ROW_BASE_OPS; i++) {
        row[i] = *ir_get(c, p->at[i]);
        row[i].temp_dest = row_temp(c, i == 0 || i == 4 ? ZC_TAG_PTR : ZC_TAG_INT(ZC_TAGW_8));
    }
    row[3].temp_src1 = row[1].temp_dest;
    row[3].temp_src2 = row[2].temp_dest;
    row[4].temp_src1 = row[0].temp_dest;
    row[4].temp_src2 = row[3].temp_dest;
    Instr col[ROW_BASE_OPS];
    uint32_t off = TEMP_NONE;
    if (column) {
        column_preheader(c, column, col);
        /* The old scaled-row value has exactly one use, at the address
         * add. The new lifetime is local, with a plain load as its only
         * final use. Keeping the ADD in-place needs no allocator hint. */
        off = row_temp(c, ZC_TAG_PTR);
    }
    size_t omit = 0;
    for (size_t i = 0; i < count; i++) {
        if (i == p->header) {
            for (size_t j = 0; j < ROW_BASE_OPS; j++) ir_arena_emit(&arena, row[j]);
            if (column)
                for (size_t j = 0; j < ROW_BASE_OPS; j++) ir_arena_emit(&arena, col[j]);
        }
        if (omit < ROW_BASE_OPS && i == p->at[omit]) {
            omit++;
            continue;
        }
        Instr x = *ir_get(c, i);
        if (i == p->at[8]) {
            x.temp_src1 = row[4].temp_dest;
            /* Restrict scaled loads to the closed two-load dot product. */
            if (column) x.imm64 = X86_ROW_LOAD_ADD;
        }
        if (column && !column_rewrite(i, column, col[4].temp_dest, off, &x)) continue;
        ir_arena_emit(&arena, x);
    }
    ir_arena_free(&c->ir.arena);
    c->ir.arena = arena;
    cfg_invalidate(c);
}

void opt_hoist_static_row_base(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->lowering.has_setjmp || (uint32_t)c->ir.next_temp_id >= 65535 - ROW_BASE_OPS)
        return;
    bool load = false;
    for (size_t i = 0; i < ir_get_count(c); i++) {
        Opcode op = ir_get(c, i)->op;
        if (row_unsupported(op)) return;
        load |= op == OP_VLOADSD;
    }
    if (!load || !cfg_build(c) || c->ir.cfg.loop_count < 2 || !cfg_idom(c)) return;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    for (int i = 0; i < cfg->loop_count; i++) {
        int h = cfg->loops[i].header, latch = cfg->loops[i].backedge_from;
        RowBasePlan p;
        if (row_loop_shape(c, h, latch) && row_match(c, h, latch, &p)) {
            size_t column[ROW_LOAD_OPS];
            const bool pair = (uint32_t)c->ir.next_temp_id < 65535 - (2 * ROW_BASE_OPS + 1) &&
                              column_match(c, h, latch, &p, column);
            row_apply(c, &p, pair ? column : NULL);
            return;
        }
    }
}

/* Unlike regalloc_get_reg_for_temp, do not substitute a default physical
 * register for a missing/spilled interval. Index/base/dest must fit as-is. */
static int column_phys(const RegAllocator *ra, uint32_t t, RegClass klass) {
    if (!zc_temp_is_user(t) || t >= 65536) return -1;
    const int32_t i = ra->temp_to_interval[t];
    if (i < 0 || (size_t)i >= ra->interval_count) return -1;
    const LiveInterval *iv = &ra->intervals[i];
    return !iv->is_spilled && iv->reg_class == klass &&
           iv->assigned_reg >= 0 && iv->assigned_reg < 16 ? iv->assigned_reg : -1;
}

/* The marker already proves the backedge returns to a fresh compare.
 * Recheck the intervening allocated tail so a later pass cannot insert
 * a flag consumer between the folded load and that backedge. */
static bool column_tail_no_flags(ZeroCCCompiler *c, size_t j, size_t n) {
    for (size_t i = j + 1; i < n; i++) {
        switch (ir_get(c, i)->op) {
            case OP_NOP: case OP_DEAD: case OP_LABEL:
            case OP_FMUL: case OP_FADD:
            case OP_MOV_IMM: case OP_MOV_REG: case OP_ADD: case OP_SEXT32:
                break;
            case OP_JMP: return true;
            default: return false;
        }
    }
    return false;
}

void opt_finalize_x86_column_loads(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2) return;
    const size_t n = ir_get_count(c);
    for (size_t i = 0; i < n; i++) {
        Instr *add = ir_get(c, i);
        if (add->op != OP_ADD || add->imm64 != X86_COLUMN_LOAD_ADD || add->width ||
            add->temp_src1 != add->temp_dest || add->temp_src2 == TEMP_NONE) continue;
        /* A fallthrough-only edge: no label or emitted instruction may
         * intervene after allocation. This is where the two inputs are
         * both live, and the XMM destination cannot clobber a GPR. */
        size_t j = i + 1;
        while (j < n && (ir_get(c, j)->op == OP_NOP || ir_get(c, j)->op == OP_DEAD)) j++;
        if (j == n) continue;
        Instr *load = ir_get(c, j);
        if (load->op != OP_VLOADSD || load->imm || load->temp_src1 != add->temp_dest ||
            load->temp_src2 != TEMP_NONE || !column_tail_no_flags(c, j, n)) continue;
        const int base = column_phys(&c->regalloc, add->temp_src2, REG_CLASS_GPR);
        const int index = column_phys(&c->regalloc, add->temp_src1, REG_CLASS_GPR);
        const int dest = column_phys(&c->regalloc, load->temp_dest, REG_CLASS_XMM);
        if (base < 0 || index < 0 || dest < 0 || base == index || index == X86_RSP) continue;
        size_t use;
        if (cfg_temp_reaching_use_count(c, i, add->temp_dest, &use, NULL) != 1 || use != j) continue;
        /* The late x86 emitter uses src2 as byte index for this finalized
         * VLOADSD only. All optimizer passes and register allocation saw
         * the plain load plus ADD, so the fallback remains identical. */
        load->temp_src1 = add->temp_src2;
        load->temp_src2 = add->temp_src1;
        add->op = OP_DEAD;
    }
}

/* Sprint 648: prove a counted int loop stays in range, then mark only its
 * latch-increment and header-compare sign-extends. The loop keeps its
 * original branch structure, addresses and allocation; the marked ops are
 * resolved after allocation with a plain-codegen fallback. */
static size_t counter_prev(ZeroCCCompiler *c, size_t i) {
    while (i > 0) {
        i--;
        const Opcode op = ir_get(c, i)->op;
        if (op != OP_NOP && op != OP_DEAD) return i;
    }
    return SIZE_MAX;
}

static size_t counter_next(ZeroCCCompiler *c, size_t i) {
    const size_t n = ir_get_count(c);
    for (i++; i < n; i++) {
        const Opcode op = ir_get(c, i)->op;
        if (op != OP_NOP && op != OP_DEAD) return i;
    }
    return SIZE_MAX;
}

static int counter_block_of(const ZeroCCCFG *cfg, size_t i) {
    for (int b = 0; b < cfg->block_count; b++)
        if (cfg->blocks[b].start <= i && i < cfg->blocks[b].end) return b;
    return -1;
}

static bool counter_only_defs(ZeroCCCompiler *c, uint32_t t, size_t a, size_t b) {
    const size_t n = ir_get_count(c);
    for (size_t i = 0; i < n; i++) {
        const Instr *x = ir_get(c, i);
        if (x->op != OP_NOP && x->op != OP_DEAD && x->temp_dest == t &&
            i != a && i != b) return false;
    }
    return true;
}

/* init is the non-latch def of ctr and must produce constant 0. */
static bool counter_init_zero(ZeroCCCompiler *c, uint32_t ctr, size_t latch_mov,
                              size_t *init) {
    const size_t n = ir_get_count(c);
    for (size_t i = 0; i < n; i++) {
        const Instr *x = ir_get(c, i);
        if (x->op == OP_NOP || x->op == OP_DEAD || x->temp_dest != ctr ||
            i == latch_mov) continue;
        if (x->op == OP_MOV_IMM && x->imm64 == 0) { *init = i; return true; }
        if (x->op == OP_MOV_REG) {
            /* Adjacent def: the copied temp holds 0 at the move, on every
             * path, whatever value it had before. */
            const size_t d = counter_prev(c, i);
            if (d == SIZE_MAX) return false;
            const Instr *u = ir_get(c, d);
            if (u->op != OP_MOV_IMM || u->temp_dest != x->temp_src1 || u->imm64 != 0)
                return false;
            *init = i; return true;
        }
        return false;
    }
    return false;
}

static void counter_mark_loop(ZeroCCCompiler *c, size_t lpos, size_t jpos,
                              size_t *marked) {
    /* Latch: MOV_IMM t1,1; ADD tinc,ctr,t1; SEXT32 tinc; MOV_REG ctr,tinc;
     * JMP header. The compare at the header exits on ctr >= bound. */
    size_t at[4];
    size_t p = jpos;
    for (int k = 3; k >= 0; k--) {
        p = counter_prev(c, p);
        if (p == SIZE_MAX) return;
        at[k] = p;
    }
    const Instr *mi = ir_get(c, at[0]), *add = ir_get(c, at[1]);
    const Instr *sx = ir_get(c, at[2]), *mv = ir_get(c, at[3]);
    if (mi->op != OP_MOV_IMM || mi->imm64 != 1 || mi->width ||
        add->op != OP_ADD || add->width || add->temp_src2 != mi->temp_dest ||
        sx->op != OP_SEXT32 || sx->width || sx->imm64 ||
        sx->temp_dest != add->temp_dest || sx->temp_src1 != add->temp_dest ||
        mv->op != OP_MOV_REG || mv->width || mv->temp_src1 != add->temp_dest ||
        mv->temp_dest != add->temp_src1) return;
    const uint32_t ctr = add->temp_src1;
    if (!zc_temp_is_user(ctr)) return;
    /* Header: LABEL; SEXT32 tcmp,ctr; MOV_IMM tb,bound; CMP tcmp,tb;
     * COND_SET r,CC_GE; JE r,exit with exit past the latch. */
    static const Opcode hdr[6] = {OP_SEXT32, OP_MOV_IMM, OP_CMP, OP_COND_SET, OP_JE};
    size_t h[5];
    size_t q = lpos;
    for (int k = 0; k < 5; k++) {
        q = counter_next(c, q);
        if (q == SIZE_MAX) return;
        h[k] = q;
        const Instr *x = ir_get(c, q);
        if (x->op != hdr[k] || (k < 2 && x->width)) return;
    }
    const Instr *csx = ir_get(c, h[0]), *cb = ir_get(c, h[1]);
    const Instr *ccmp = ir_get(c, h[2]), *ccs = ir_get(c, h[3]), *cje = ir_get(c, h[4]);
    /* Continue-while-less shape: COND_SET boolean is CC_LT and JE exits
     * when it is false, so the loop exits exactly on ctr >= bound. */
    if (csx->temp_src1 != ctr || csx->imm64 || !zc_temp_is_user(csx->temp_dest) ||
        cb->imm64 < 1 || cb->imm64 > INT32_MAX - 1 ||
        ccmp->temp_src1 != csx->temp_dest || ccmp->temp_src2 != cb->temp_dest ||
        ccmp->width || ccs->cond != CC_LT || cje->temp_src1 != ccs->temp_dest) return;
    size_t exit = SIZE_MAX;
    const size_t n = ir_get_count(c);
    for (size_t i = 0; i < n; i++)
        if (ir_get(c, i)->op == OP_LABEL && ir_get(c, i)->label_idx == cje->label_idx) exit = i;
    if (exit == SIZE_MAX || exit <= jpos) return;
    /* Value proof: ctr starts at 0 from a dominating def, is written only
     * by the latch move, and the header admits no other entry. Then every
     * iteration runs with 0 <= ctr <= bound <= INT32_MAX-1, so ctr+1 never
     * wraps and sign-extending ctr or ctr+1 is the identity. */
    /* Only the counter itself needs globally unique defs: the scratch
     * temps are reused elsewhere, and their reaching uses are re-checked
     * against the CFG at finalization. The compare sext must write a
     * distinct temp so the counter's other uses are untouched. */
    size_t init;
    if (csx->temp_dest == ctr ||
        !counter_init_zero(c, ctr, at[3], &init) ||
        !counter_only_defs(c, ctr, init, at[3])) return;
    if (!cfg_build(c)) return;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    if (!cfg_idom(c)) return;
    const int hb = counter_block_of(cfg, lpos), ib = counter_block_of(cfg, init);
    const int lb = counter_block_of(cfg, at[3]);
    if (hb < 0 || ib < 0 || lb < 0 || !cfg_block_dominates(cfg, ib, hb)) return;
    const ZeroCCBlock *blk = &cfg->blocks[hb];
    if (blk->pred_count != 2 || !(blk->preds[0] == lb || blk->preds[1] == lb)) return;
    ir_get(c, at[2])->imm64 = X86_COUNTER_INC;
    ir_get(c, h[0])->imm64 = X86_COUNTER_CMP;
    (*marked)++;
}

void opt_mark_x86_loop_counters(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->lowering.has_setjmp) return;
    const size_t n = ir_get_count(c);
    bool jumps = false;
    for (size_t i = 0; i < n; i++) {
        const Opcode op = ir_get(c, i)->op;
        if (row_unsupported(op)) return;
        jumps |= op == OP_JMP;
    }
    if (!jumps) return;
    /* Candidate backedge: JMP to an earlier label. */
    size_t marked = 0;
    for (size_t j = 0; j < n; j++) {
        const Instr *jmp = ir_get(c, j);
        if (jmp->op != OP_JMP) continue;
        size_t lpos = SIZE_MAX;
        for (size_t i = 0; i < j; i++)
            if (ir_get(c, i)->op == OP_LABEL && ir_get(c, i)->label_idx == jmp->label_idx)
                lpos = i;
        if (lpos != SIZE_MAX) counter_mark_loop(c, lpos, j, &marked);
    }
    if (marked && c->opts.dump_ir)
        fprintf(stderr, "counter-mark: %zu loops proven in range\n", marked);
}

static bool counter_reg_ok(ZeroCCCompiler *c, uint32_t ctr) {
    return column_phys(&c->regalloc, ctr, REG_CLASS_GPR) >= 0;
}

/* Remove a marked increment's SEXT32 and copy-back: the ADD writes the
 * counter directly. With a register counter this emits one addq. */
static bool counter_fold_inc(ZeroCCCompiler *c, Instr *sx, size_t i) {
    const size_t a = counter_prev(c, i), m = counter_next(c, i);
    if (a == SIZE_MAX || m == SIZE_MAX) return false;
    Instr *add = ir_get(c, a), *mv = ir_get(c, m);
    if (add->op != OP_ADD || add->temp_dest != sx->temp_src1 ||
        add->temp_src1 == add->temp_dest || mv->op != OP_MOV_REG ||
        mv->temp_dest != add->temp_src1 || mv->temp_src1 != add->temp_dest) return false;
    size_t one = SIZE_MAX;
    if (add->temp_src2 == TEMP_NONE) {
        if (add->imm64 != 1) return false;
    } else {
        for (size_t d = 0; d < ir_get_count(c); d++) {
            const Instr *u = ir_get(c, d);
            if (u->op != OP_NOP && u->op != OP_DEAD && u->temp_dest == add->temp_src2) {
                if (one != SIZE_MAX || u->op != OP_MOV_IMM || u->imm64 != 1) return false;
                one = d;
            }
        }
        if (one == SIZE_MAX || !row_single_use(c, one, a)) return false;
    }
    if (sx->temp_dest != sx->temp_src1) return false;
    /* The copy-back must be the increment temp's last reaching use: the
     * ADD no longer writes it. */
    if (cfg_temp_reaching_use_count(c, m, add->temp_dest, NULL, NULL) != 0) return false;
    size_t init;
    if (!counter_init_zero(c, add->temp_src1, m, &init) ||
        !counter_only_defs(c, add->temp_src1, init, m)) return false;
    if (!counter_reg_ok(c, add->temp_src1)) return false;
    add->temp_dest = add->temp_src1;
    if (one != SIZE_MAX) {
        add->temp_src2 = TEMP_NONE;
        add->imm64 = 1;
        ir_get(c, one)->op = OP_DEAD;
    }
    sx->op = OP_DEAD;
    sx->imm64 = 0;
    mv->op = OP_DEAD;
    return true;
}

/* Remove a marked compare sign-extend: the fused CMP/JCOND reads the
 * counter directly. Both must carry the same operands, or emission would
 * print a second compare. */
static bool counter_fold_cmp(ZeroCCCompiler *c, Instr *sx, size_t i) {
    const uint32_t t = sx->temp_dest, ctr = sx->temp_src1;
    size_t cmpi = counter_next(c, i);
    if (cmpi == SIZE_MAX) return false;
    Instr *cmp = ir_get(c, cmpi);
    if (cmp->op == OP_MOV_IMM) {  /* imm not folded yet: bound move, then CMP */
        cmpi = counter_next(c, cmpi);
        if (cmpi == SIZE_MAX) return false;
        cmp = ir_get(c, cmpi);
    }
    if (cmp->op != OP_CMP || cmp->temp_src1 != t) return false;
    const size_t ji = counter_next(c, cmpi);
    if (ji == SIZE_MAX) return false;
    Instr *j = ir_get(c, ji);
    if (j->op != OP_JCOND || j->temp_src1 != t || j->temp_src2 != cmp->temp_src2 ||
        (j->temp_src2 == TEMP_NONE && j->imm64 != cmp->imm64)) return false;
    /* Exactly the compare and its fused branch may read the sext result;
     * anything else would observe the removed write. */
    size_t first;
    if (cfg_temp_reaching_use_count(c, i, t, &first, NULL) != 2 || first != cmpi)
        return false;
    if (!counter_reg_ok(c, ctr)) return false;
    cmp->temp_src1 = ctr;
    j->temp_src1 = ctr;
    sx->op = OP_DEAD;
    sx->imm64 = 0;
    return true;
}

void opt_finalize_x86_loop_counters(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2) return;
    const size_t n = ir_get_count(c);
    for (size_t i = 0; i < n; i++) {
        Instr *x = ir_get(c, i);
        if (x->op != OP_SEXT32) continue;
        if (x->imm64 == X86_COUNTER_INC) counter_fold_inc(c, x, i);
        else if (x->imm64 == X86_COUNTER_CMP) counter_fold_cmp(c, x, i);
    }
}

/* The 648 proof must apply to this exact counter and header. Only the
 * immediate, fused compare followed by the straight-line load is accepted. */
static bool scaled_row_header(ZeroCCCompiler *c, size_t sext, uint16_t *label) {
    size_t j = counter_prev(c, sext);
    if (j == SIZE_MAX) return false;
    const Instr *branch = ir_get(c, j);
    if (branch->op != OP_JCOND || branch->cond != CC_GE ||
        branch->temp_src2 != TEMP_NONE || branch->imm64 < 1 || branch->imm64 >= INT32_MAX)
        return false;
    size_t p = counter_prev(c, j);
    if (p == SIZE_MAX) return false;
    const Instr *cmp = ir_get(c, p);
    if (cmp->op != OP_CMP || cmp->temp_src1 != branch->temp_src1 ||
        cmp->temp_src2 != TEMP_NONE || cmp->imm64 != branch->imm64) return false;
    p = counter_prev(c, p);
    if (p == SIZE_MAX) return false;
    const Instr *proof = ir_get(c, p);
    if (proof->op != OP_SEXT32 || proof->imm64 != X86_COUNTER_CMP ||
        proof->temp_dest != cmp->temp_src1 || proof->temp_src1 != ir_get(c, sext)->temp_src1)
        return false;
    p = counter_prev(c, p);
    if (p == SIZE_MAX || ir_get(c, p)->op != OP_LABEL) return false;
    *label = ir_get(c, p)->label_idx;
    return true;
}

/* No reader of the removed SHL/ADD flags before the fresh header CMP.
 * The row marker already proves the CFG (no side entry or alternate exit). */
static bool scaled_row_flag_safe(ZeroCCCompiler *c, size_t load, uint16_t header) {
    for (size_t i = load + 1; i < ir_get_count(c); i++) {
        const Instr *x = ir_get(c, i);
        switch (x->op) {
            case OP_NOP: case OP_DEAD: case OP_LABEL:
            case OP_SEXT32: case OP_MOV_IMM: case OP_MOV_REG:
            case OP_MUL: case OP_ADD: case OP_VLOADSD: case OP_FMUL: case OP_FADD:
                break;
            case OP_JMP: return x->label_idx == header;
            default: return false;
        }
    }
    return false;
}

static void scaled_row_fold(ZeroCCCompiler *c, size_t add_at) {
    Instr *add = ir_get(c, add_at);
    const size_t load_at = counter_next(c, add_at), shift_at = counter_prev(c, add_at);
    if (load_at == SIZE_MAX || shift_at == SIZE_MAX || add->width) return;
    Instr *load = ir_get(c, load_at), *shift = ir_get(c, shift_at);
    if (load->op != OP_VLOADSD || load->imm || load->imm64 ||
        load->temp_src1 != add->temp_dest || load->temp_src2 != TEMP_NONE ||
        shift->op != OP_SHL || shift->width || shift->temp_dest != add->temp_src2) return;
    size_t sext_at = counter_prev(c, shift_at), three_at = SIZE_MAX;
    if (sext_at == SIZE_MAX) return;
    if (shift->temp_src2 == TEMP_NONE) {
        if (shift->imm64 != 3) return;
    } else {
        three_at = sext_at;
        const Instr *three = ir_get(c, three_at);
        if (three->op != OP_MOV_IMM || three->imm64 != 3 ||
            three->temp_dest != shift->temp_src2 || !row_single_use(c, three_at, shift_at)) return;
        sext_at = counter_prev(c, three_at);
        if (sext_at == SIZE_MAX) return;
    }
    Instr *sext = ir_get(c, sext_at);
    uint16_t header;
    if (sext->op != OP_SEXT32 || sext->imm64 || sext->temp_dest != shift->temp_src1 ||
        !scaled_row_header(c, sext_at, &header) || !scaled_row_flag_safe(c, load_at, header) ||
        !row_single_use(c, sext_at, shift_at) || !row_single_use(c, shift_at, add_at) ||
        !row_single_use(c, add_at, load_at)) return;
    const RegAllocator *ra = &c->regalloc;
    const int base = column_phys(ra, add->temp_src1, REG_CLASS_GPR);
    const int index = column_phys(ra, sext->temp_src1, REG_CLASS_GPR);
    if (base < 0 || index < 0 || base == index || index == X86_RSP ||
        column_phys(ra, load->temp_dest, REG_CLASS_XMM) < 0) return;
    load->temp_src1 = add->temp_src1;
    load->temp_src2 = sext->temp_src1;
    load->imm64 = 3;  /* SIB scale bits: element index times eight. */
    sext->op = shift->op = add->op = OP_DEAD;
    if (three_at != SIZE_MAX) ir_get(c, three_at)->op = OP_DEAD;
}

void opt_finalize_x86_scaled_row_loads(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2) return;
    for (size_t i = 0; i < ir_get_count(c); i++) {
        const Instr *x = ir_get(c, i);
        if (x->op == OP_ADD && x->imm64 == X86_ROW_LOAD_ADD) scaled_row_fold(c, i);
    }
}

/* Sprint 650: retain the sign extension and parameter loads. Only turn
 * the single-use scale-four shift+add into an allocated memory operand. */
typedef struct {
    size_t shift, add, mem;
    uint32_t base, counter;
    int index;
} ScaledCopyAddr;

static bool scaled_copy_addr(ZeroCCCompiler *c, size_t at, bool store, ScaledCopyAddr *p) {
    const Instr *mem = ir_get(c, at);
    if (mem->imm || mem->imm64 || mem->width) return false;
    size_t ai = counter_prev(c, at);
    if (ai == SIZE_MAX) return false;
    size_t si = counter_prev(c, ai);
    if (si == SIZE_MAX) return false;
    const Instr *add = ir_get(c, ai), *shift = ir_get(c, si);
    if (add->op != OP_ADD || add->width || add->imm64 ||
        add->temp_dest != (store ? mem->temp_src2 : mem->temp_src1) ||
        shift->op != OP_SHL || shift->width || shift->temp_src2 != TEMP_NONE ||
        shift->imm64 != 2 || shift->temp_dest != add->temp_src2) return false;
    size_t sx = counter_prev(c, si);
    if (sx == SIZE_MAX) return false;
    size_t bi = counter_prev(c, sx);
    if (bi == SIZE_MAX) return false;
    const Instr *sext = ir_get(c, sx), *base = ir_get(c, bi);
    if (sext->op != OP_SEXT32 || sext->temp_dest != shift->temp_src1 ||
        base->op != OP_MOV || base->temp_dest != add->temp_src1 ||
        !row_single_use(c, si, ai) || !row_single_use(c, ai, at)) return false;
    /* The base and sign-extended index already coexist at the shift.
     * Only removed instructions separate that point from the memory op. */
    const RegAllocator *ra = &c->regalloc;
    const int breg = column_phys(ra, add->temp_src1, REG_CLASS_GPR);
    const int index = column_phys(ra, sext->temp_dest, REG_CLASS_GPR);
    const int value = column_phys(ra, store ? mem->temp_src1 : mem->temp_dest, REG_CLASS_GPR);
    if (breg < 0 || index < 0 || value < 0 || breg == index || index == X86_RSP ||
        (store && (value == breg || value == index))) return false;
    *p = (ScaledCopyAddr){si, ai, at, add->temp_src1, sext->temp_src1, index};
    return true;
}

static bool scaled_copy_body(ZeroCCCompiler *c, const ZeroCCBlock *body, ScaledCopyAddr p[2]) {
    int stage = 0;
    size_t mul = SIZE_MAX, plus = SIZE_MAX;
    for (size_t i = body->start; i < body->end; i++) {
        const Instr *x = ir_get(c, i);
        switch (x->op) {
            case OP_NOP: case OP_DEAD: case OP_MOV: case OP_MOV_IMM:
            case OP_MOV_REG: case OP_SEXT32: case OP_SHL:
                break;
            case OP_ADD:
                if (stage == 2 && x->width == 4) {
                    if (plus != SIZE_MAX || x->temp_src1 != ir_get(c, mul)->temp_dest ||
                        x->temp_src2 != TEMP_NONE || x->imm64 != 1) return false;
                    plus = i;
                }
                break;
            case OP_LOAD_32:
                if (stage != 0 || !scaled_copy_addr(c, i, false, p)) return false;
                stage = 1;
                break;
            case OP_MUL:
                if (stage != 1 || x->width != 4) return false;
                const size_t extend = counter_next(c, p[0].mem);
                if (extend == SIZE_MAX || extend >= i) return false;
                const Instr *sx = ir_get(c, extend);
                if (sx->op != OP_SEXT32 || sx->temp_src1 != ir_get(c, p[0].mem)->temp_dest ||
                    sx->temp_dest != x->temp_src1 || !row_single_use(c, extend, i)) return false;
                mul = i;
                stage = 2;
                break;
            case OP_STORE_32:
                if (stage != 2 || plus == SIZE_MAX || x->temp_src1 != ir_get(c, plus)->temp_dest ||
                    !row_single_use(c, plus, i) || !scaled_copy_addr(c, i, true, p + 1)) return false;
                stage = 3;
                break;
            default: return false;
        }
    }
    return stage == 3 && p[0].counter == p[1].counter;
}

static bool scaled_copy_loop(ZeroCCCompiler *c, int h, int latch, ScaledCopyAddr p[2]) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    if (h < 1 || latch != h + 2) return false;
    const ZeroCCBlock *head = &cfg->blocks[h], *body = &cfg->blocks[h + 1];
    const ZeroCCBlock *tail = &cfg->blocks[latch];
    if (!head->reachable || head->succ_count != 2 || body->pred_count != 1 ||
        body->preds[0] != h || body->succ_count != 1 || body->succ[0] != latch ||
        tail->pred_count != 1 || tail->preds[0] != h + 1 || tail->succ_count != 1 ||
        tail->succ[0] != h) return false;
    const Instr *j = ir_get(c, head->end - 1);
    const size_t cmpi = counter_prev(c, head->end - 1);
    if (j->op != OP_JCOND || j->cond != CC_GE || cmpi == SIZE_MAX || cmpi < head->start)
        return false;
    const Instr *cmp = ir_get(c, cmpi);
    if (cmp->op != OP_CMP || cmp->temp_src1 != j->temp_src1 || cmp->temp_src2 != j->temp_src2 ||
        (cmp->temp_src2 == TEMP_NONE && cmp->imm64 != j->imm64)) return false;
    /* Closed body/latch, no flags consumers until the header compare.
     * The prefix to that compare must not read stale flags either. */
    for (size_t i = head->start; i < cmpi; i++) {
        Opcode op = ir_get(c, i)->op;
        if (op != OP_LABEL && op != OP_NOP && op != OP_DEAD && op != OP_SEXT32 &&
            op != OP_MOV && op != OP_MOV_IMM && op != OP_MOV_REG) return false;
    }
    for (size_t i = tail->start; i + 1 < tail->end; i++) {
        Opcode op = ir_get(c, i)->op;
        if (op != OP_LABEL && op != OP_NOP && op != OP_DEAD && op != OP_SEXT32 &&
            op != OP_MOV_IMM && op != OP_MOV_REG && op != OP_ADD) return false;
    }
    return ir_get(c, tail->end - 1)->op == OP_JMP && scaled_copy_body(c, body, p);
}

/* Sprint 653: the scaled copy matcher already proves one straight-line
 * body, one latch and a fresh signed compare. Further require one zero
 * initialization and no side entry or counter writes. The bound is the
 * result of a sign extension from 32 bits, even when loaded at runtime.
 * A body iteration therefore implies 0 <= i < n <= INT32_MAX, so i+1
 * is exact and both counter sign extensions are redundant. */
static bool copy_counter_entry(const ZeroCCCFG *cfg, int h, int latch) {
    const ZeroCCBlock *head = &cfg->blocks[h], *pre = &cfg->blocks[h - 1];
    return pre->reachable && pre->succ_count == 1 && pre->succ[0] == h &&
           head->pred_count == 2 &&
           ((head->preds[0] == h - 1 && head->preds[1] == latch) ||
            (head->preds[1] == h - 1 && head->preds[0] == latch)) &&
           ((head->succ[0] == h + 1 && head->succ[1] > latch) ||
            (head->succ[1] == h + 1 && head->succ[0] > latch));
}

static size_t copy_counter_header(ZeroCCCompiler *c, const ZeroCCBlock *head,
                                  uint32_t ctr, size_t cmpi) {
    size_t i = head->start;
    if (ir_get(c, i)->op != OP_LABEL) return SIZE_MAX;
    size_t ci = counter_next(c, i);
    if (ci == SIZE_MAX || ci >= cmpi) return SIZE_MAX;
    size_t li = counter_next(c, ci);
    if (li == SIZE_MAX || li >= cmpi) return SIZE_MAX;
    size_t bi = counter_next(c, li);
    if (bi == SIZE_MAX || bi >= cmpi || counter_next(c, bi) != cmpi) return SIZE_MAX;
    const Instr *sx = ir_get(c, ci), *load = ir_get(c, li);
    const Instr *bound = ir_get(c, bi), *cmp = ir_get(c, cmpi);
    if (sx->op != OP_SEXT32 || sx->imm64 || sx->temp_src1 != ctr || sx->temp_dest == ctr ||
        load->op != OP_MOV || bound->op != OP_SEXT32 || bound->temp_src1 != load->temp_dest ||
        bound->temp_dest != load->temp_dest || cmp->width || cmp->temp_src1 != sx->temp_dest ||
        cmp->temp_src2 != bound->temp_dest || cmp->temp_src2 == sx->temp_dest) return SIZE_MAX;
    const RegAllocator *ra = &c->regalloc;
    const int count = column_phys(ra, ctr, REG_CLASS_GPR);
    const int limit = column_phys(ra, bound->temp_dest, REG_CLASS_GPR);
    if (count < 0 || count == X86_RSP || limit < 0 || count == limit ||
        column_phys(ra, sx->temp_dest, REG_CLASS_GPR) < 0) return SIZE_MAX;
    size_t first;
    if (cfg_temp_reaching_use_count(c, ci, sx->temp_dest, &first, NULL) != 2 || first != cmpi)
        return SIZE_MAX;
    return ci;
}

static size_t copy_counter_latch(ZeroCCCompiler *c, const ZeroCCBlock *pre,
                                 const ZeroCCBlock *tail, uint32_t ctr) {
    size_t mi = counter_prev(c, tail->end - 1);
    if (mi == SIZE_MAX || mi <= tail->start) return SIZE_MAX;
    size_t si = counter_prev(c, mi);
    if (si == SIZE_MAX || si <= tail->start) return SIZE_MAX;
    size_t ai = counter_prev(c, si);
    if (ai == SIZE_MAX || ai <= tail->start || ir_get(c, tail->start)->op != OP_LABEL ||
        counter_next(c, tail->start) != ai) return SIZE_MAX;
    const Instr *add = ir_get(c, ai), *sx = ir_get(c, si), *move = ir_get(c, mi);
    if (add->op != OP_ADD || add->width || add->temp_src1 != ctr ||
        add->temp_src2 != TEMP_NONE || add->imm64 != 1 || add->temp_dest == ctr ||
        sx->op != OP_SEXT32 || sx->imm64 || sx->temp_dest != add->temp_dest ||
        sx->temp_src1 != add->temp_dest || move->op != OP_MOV_REG ||
        move->temp_src1 != add->temp_dest || move->temp_dest != ctr ||
        column_phys(&c->regalloc, add->temp_dest, REG_CLASS_GPR) < 0) return SIZE_MAX;
    size_t init;
    if (!counter_init_zero(c, ctr, mi, &init) || init < pre->start || init >= pre->end ||
        !counter_only_defs(c, ctr, init, mi)) return SIZE_MAX;
    if (ir_get(c, init)->op == OP_MOV_REG) {
        const size_t zero = counter_prev(c, init);
        if (zero == SIZE_MAX || zero < pre->start) return SIZE_MAX;
    }
    return si;
}

static bool copy_counter_fold(ZeroCCCompiler *c, int h, int latch, uint32_t ctr) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    if (!copy_counter_entry(cfg, h, latch)) return false;
    const ZeroCCBlock *head = &cfg->blocks[h];
    const size_t branch = head->end - 1, cmp = counter_prev(c, branch);
    if (cmp == SIZE_MAX) return false;
    size_t ci = copy_counter_header(c, head, ctr, cmp);
    if (ci == SIZE_MAX) return false;
    size_t si = copy_counter_latch(c, &cfg->blocks[h - 1], &cfg->blocks[latch], ctr);
    if (si == SIZE_MAX || !counter_fold_inc(c, ir_get(c, si), si)) return false;
    ir_get(c, cmp)->temp_src1 = ctr;
    ir_get(c, branch)->temp_src1 = ctr;
    ir_get(c, ci)->op = OP_DEAD;
    return true;
}

#include "zero_cc/opt/x86_copy_reloads.h"

void opt_finalize_x86_copy_load_store(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->lowering.has_setjmp) return;
    bool load = false, store = false;
    for (size_t i = 0; i < ir_get_count(c); i++) {
        Opcode op = ir_get(c, i)->op;
        if (row_unsupported(op)) return;
        load |= op == OP_LOAD_32;
        store |= op == OP_STORE_32;
    }
    if (!load || !store || !cfg_build(c)) return;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    for (int i = 0; i < cfg->loop_count; i++) {
        ScaledCopyAddr p[2];
        const int h = cfg->loops[i].header, latch = cfg->loops[i].backedge_from;
        if (!scaled_copy_loop(c, h, latch, p)) continue;
        bool counted = copy_counter_fold(c, h, latch, p[0].counter);
        for (int k = 0; k < 2; k++) {
            Instr *mem = ir_get(c, p[k].mem);
            if (k == 0) mem->temp_src1 = p[k].base;
            else mem->temp_src2 = p[k].base;
            /* Fixed physical index, already allocated and unspilled.
             * This was unused on the ordinary zero-displacement MOVL. */
            mem->imm = p[k].index + 1;
            ir_get(c, p[k].shift)->op = OP_DEAD;
            ir_get(c, p[k].add)->op = OP_DEAD;
        }
        if (counted) copy_reload_apply(c);
        return;
    }
}

void opt_finalize_x86_scaled_memory(ZeroCCCompiler *c) {
    opt_finalize_x86_scaled_row_loads(c);
    opt_finalize_x86_column_loads(c);
    opt_finalize_x86_copy_load_store(c);
}
