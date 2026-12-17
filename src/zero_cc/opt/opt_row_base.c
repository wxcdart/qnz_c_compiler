/* PASS: row_base, late x86-64 LICM for scalar double array addresses.
 * Hoist a proven row base and, for the matching dot-product shape only,
 * the second load's invariant column base. Use fresh IDs for new lifetimes.
 * Keep plain loads, ordered FP, the varying stride and the original CFG. */
#include "zero_cc/opt/opt_row_base.h"

#include "zero_cc/ir/ir.h"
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
    if (!g || !g->is_static || g->is_weak || g->is_tls || g->alias_target[0] ||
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
        if (i == p->at[8]) x.temp_src1 = row[4].temp_dest;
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
