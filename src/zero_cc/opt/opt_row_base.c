/* PASS: row_base, late x86-64 LICM for a static double array row.
 * Match a same-block, single-use row address chain after IR optimization.
 * Hoist only its five pure instructions into a unique fallthrough preheader.
 * Fresh IDs keep unrelated incarnations of recycled temps in place. No
 * address reassociation, load motion, new induction variables or CFG edits. */
#include "zero_cc/opt/opt_row_base.h"

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"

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

static bool row_match(ZeroCCCompiler *c, int h, int latch, RowBasePlan *plan) {
    const ZeroCCCFG *cfg = &c->ir.cfg;
    static const Opcode ops[ROW_LOAD_OPS] = {
        OP_MOV_GLOBAL, OP_SEXT32, OP_MOV_IMM, OP_MUL, OP_ADD,
        OP_SEXT32, OP_MOV_IMM, OP_SHL, OP_ADD, OP_VLOADSD
    };
    const Instr *x[ROW_LOAD_OPS];
    size_t n = 0;
    /* Only the first body computation qualifies. The column offset stays
     * after the row sum. In particular B[k][j] has the reverse dependency
     * and cannot satisfy the invariant row-index test. */
    for (size_t i = cfg->blocks[h + 1].start; i < cfg->blocks[h + 1].end && n < ROW_LOAD_OPS; i++) {
        const Instr *ins = ir_get(c, i);
        if (ins->op == OP_NOP || ins->op == OP_DEAD || ins->op == OP_LABEL) continue;
        if (ins->op != ops[n] || !zc_temp_is_user(ins->temp_dest) ||
            (n != 1 && n != 5 && ins->width)) return false;
        plan->at[n] = i;
        x[n++] = ins;
    }
    if (n != ROW_LOAD_OPS || x[3]->temp_src1 != x[1]->temp_dest ||
        x[3]->temp_src2 != x[2]->temp_dest || x[4]->temp_src1 != x[0]->temp_dest ||
        x[4]->temp_src2 != x[3]->temp_dest || x[7]->temp_src1 != x[5]->temp_dest ||
        x[7]->temp_src2 != x[6]->temp_dest || x[8]->temp_src1 != x[4]->temp_dest ||
        x[8]->temp_src2 != x[7]->temp_dest || x[9]->temp_src1 != x[8]->temp_dest ||
        x[6]->imm64 != 3 || x[5]->temp_src1 == x[1]->temp_src1 ||
        !row_static_stride(c, x[0], x[2]->imm64) ||
        !row_index_available(c, h, latch, x[1]->temp_src1)) return false;
    static const size_t uses[ROW_BASE_OPS] = {4, 3, 3, 4, 8};
    for (size_t i = 0; i < ROW_BASE_OPS; i++)
        if (!row_single_use(c, plan->at[i], plan->at[uses[i]])) return false;
    plan->header = cfg->blocks[h].start;
    return true;
}

static void row_apply(ZeroCCCompiler *c, const RowBasePlan *p) {
    const size_t count = ir_get_count(c);
    IRArena arena;
    if (!ir_arena_init(&arena, count + ROW_BASE_OPS)) return;
    Instr row[ROW_BASE_OPS];
    for (size_t i = 0; i < ROW_BASE_OPS; i++) {
        row[i] = *ir_get(c, p->at[i]);
        row[i].temp_dest = (uint32_t)zc_alloc_temp(c);
        zc_temp_tag_set(c, row[i].temp_dest, i == 0 || i == 4 ? ZC_TAG_PTR : ZC_TAG_INT(ZC_TAGW_8));
    }
    row[3].temp_src1 = row[1].temp_dest;
    row[3].temp_src2 = row[2].temp_dest;
    row[4].temp_src1 = row[0].temp_dest;
    row[4].temp_src2 = row[3].temp_dest;
    size_t omit = 0;
    for (size_t i = 0; i < count; i++) {
        if (i == p->header)
            for (size_t j = 0; j < ROW_BASE_OPS; j++) ir_arena_emit(&arena, row[j]);
        if (omit < ROW_BASE_OPS && i == p->at[omit]) {
            omit++;
            continue;
        }
        Instr x = *ir_get(c, i);
        if (i == p->at[8]) x.temp_src1 = row[4].temp_dest;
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
            /* At most one extra loop-live value per function in this slice. */
            row_apply(c, &p);
            return;
        }
    }
}
