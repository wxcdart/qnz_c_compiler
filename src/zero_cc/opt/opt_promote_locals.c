/* PASS: promote_locals   FILE: src/zero_cc/opt/opt_promote_locals.c
 * Promotes every non-address-taken scalar local to one mutable temp for the
 * whole function (Sprint 468, plan S-B). Runs once per function at -O1,
 * before mem2reg (declared edge, Sprint 530), reading eligibility from the front
 * end's symbol table (c->loc.syms is still live at opt time).
 * REQUIRES:   c->loc.syms describes the function being optimized; every
 *             access to a promotable slot is an OP_MOV load
 *             (temp_src1 == TEMP_NONE) or an OP_MOV_MEM store carrying the
 *             frame offset in imm64.
 * PRESERVES:  Instr field layout; a promoted slot's loads/stores become
 *             OP_MOV_REG against one new temp whose tag is the (uniform)
 *             tag is the symbol's type tag. cfg_version is bumped on change.
 * REFUSES:    the whole function on setjmp, a capture mirror, a runtime
 *             VLA, DWARF, ASan, inline asm or an indirect jump; a slot on
 *             any non-MOV/MOV_MEM access to its offset (LEA, FLOAD/FSTORE,
 *             narrow STORE/LOAD forms), on a non-user stored or loaded temp,
 *             or when two symbols share its offset.
 * ASSUMES:    a slot holds a full-width extended value (the lowering
 *             extends before the store and never re-extends after a load),
 *             so a register copy preserves narrow-type semantics. The
 *             frame allocator is bump-only (zero_cc_add_local never
 *             rewinds at scope exit), so distinct symbols never share or
 *             partially overlap frame space and exact-offset overlap
 *             checking cannot miss a foreign access; introducing
 *             frame-slot reuse across scopes would make it unsound.
 * GATES:      make test, isa_qemu all ISAs, ilp32 fuzz, verify-ir,
 *             runperf --check.
 */
/*
 * opt_promote_locals.c - Whole-function scalar local promotion (Sprint 468).
 *
 * See opt_promote_locals.h for the contract. Locals and parameters live in
 * [fp-N] slots, so every read of `i` in a loop is a memory load. Promoting
 * the slot to a temp removes those accesses: the register allocator keeps
 * the temp in a register (callee-saved across calls) and spills only under
 * real pressure, which is strictly better than the unconditional memory
 * traffic lowering emits today.
 */

#include "zero_cc/opt/opt_promote_locals.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_opcode_class.h"
#include "zero_cc/types/symbols.h"

#define PL_MAX_SLOTS 512

typedef struct {
    int64_t off;       /* frame offset in imm64 form (negative) */
    uint32_t temp;     /* promoted temp (0 until allocated) */
    uint8_t tag;       /* the symbol's type tag (the slot's true type) */
    int n_load;
    int n_store;
    bool veto;
} PlSlot;

/* A slot is a plain scalar the front end proved non-escaping. */
static bool pl_sym_eligible(ZeroCCCompiler *c, const ZeroCCSym *s) {
    if (s->is_param || s->is_static_local || s->is_extern) return false;
    if (s->is_vla || s->is_vla_struct || s->is_sroa || s->is_promoted) return false;
    if (s->addr_taken || s->is_atomic || s->is_volatile) return false;
    if (s->stack_offset <= 0) return false;
    switch (s->type.tag) {
        case TYPE_BOOL:
        case TYPE_INT8: case TYPE_UINT8:
        case TYPE_INT16: case TYPE_UINT16:
        case TYPE_INT32: case TYPE_UINT32:
        case TYPE_INT64: case TYPE_UINT64:
        case TYPE_ENUM: case TYPE_PTR:
            break;
        default:
            return false;
    }
    /* 64-bit scalars lower to register pairs on 32-bit targets; leave them. */
    size_t sz = s->type.size ? s->type.size : 8;
    if (zc_target_is_32bit(c)) return sz <= 4;
    return sz <= 8;
}

/* The temp tag for a promoted slot, in the packed ZC_TAG_* encoding (the
 * ZeroTypeTag value is a different domain - stamping it directly once read
 * back as "vector,1" and the slot spilled). */
static uint8_t pl_tag_of(const ZeroCCSym *s) {
    switch (s->type.tag) {
        case TYPE_BOOL: case TYPE_INT8: return ZC_TAG_INT(ZC_TAGW_1);
        case TYPE_UINT8: return ZC_TAG_UINT(ZC_TAGW_1);
        case TYPE_INT16: return ZC_TAG_INT(ZC_TAGW_2);
        case TYPE_UINT16: return ZC_TAG_UINT(ZC_TAGW_2);
        case TYPE_ENUM: case TYPE_INT32: return ZC_TAG_INT(ZC_TAGW_4);
        case TYPE_UINT32: return ZC_TAG_UINT(ZC_TAGW_4);
        case TYPE_INT64: return ZC_TAG_INT(ZC_TAGW_8);
        case TYPE_UINT64: return ZC_TAG_UINT(ZC_TAGW_8);
        case TYPE_PTR: return ZC_TAG_PTR;
        default: return ZC_TAG_NONE;
    }
}

static int pl_slot_cmp(const void *a, const void *b) {
    int64_t x = ((const PlSlot *)a)->off, y = ((const PlSlot *)b)->off;
    return (x > y) - (x < y);
}

static PlSlot *pl_find(PlSlot *slots, int n, int64_t off) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (slots[mid].off == off) return &slots[mid];
        if (slots[mid].off < off) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* True when the instruction may reach a frame slot by an immediate offset
 * in a form this pass cannot rewrite. OP_MOV loads and OP_MOV_MEM stores
 * are the promotable forms; anything else (LEA, float or narrow memory
 * forms, atomics) vetoes the slot. */
static bool pl_is_other_access(const Instr *ins) {
    if (ins->op == OP_MOV_MEM) return false;
    if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE) return false;
    if (ins->op == OP_LEA) return true;
    return ir_op_has_flags(ins->op,
        IR_OPF_MEM_READ | IR_OPF_MEM_WRITE | IR_OPF_STORE64 | IR_OPF_ATOMIC);
}

static bool pl_instr_off_matches(const Instr *ins, int64_t off) {
    if (ins->imm64 == off) return true;
    /* STORE_BYTE/16 and LOAD_BYTE/16 carry the displacement in .imm. */
    return (int64_t)ins->imm == off;
}

/* Collect the eligible slots from the front-end symbol table, sorted by
 * offset. Two symbols sharing one offset veto it. */
static int pl_collect(ZeroCCCompiler *c, PlSlot *slots) {
    int n = 0;
    if (getenv("ZC_PL_DEBUG"))
        for (size_t i = 0; i < c->loc.count; i++)
            fprintf(stderr, "  sym %s off=%d param=%d at=%d prom=%d tag=%d\n",
                c->loc.syms[i].name, (int)c->loc.syms[i].stack_offset,
                (int)c->loc.syms[i].is_param, (int)c->loc.syms[i].addr_taken,
                (int)c->loc.syms[i].is_promoted, (int)c->loc.syms[i].type.tag);
    for (size_t i = 0; i < c->loc.count; i++) {
        const ZeroCCSym *s = &c->loc.syms[i];
        if (!pl_sym_eligible(c, s)) continue;
        int64_t off = -(int64_t)s->stack_offset;
        PlSlot *dup = pl_find(slots, n, off);
        if (dup) { dup->veto = true; continue; }
        if (n >= PL_MAX_SLOTS) break;
        slots[n].off = off;
        slots[n].temp = 0;
        slots[n].tag = pl_tag_of(s);
        slots[n].n_load = 0;
        slots[n].n_store = 0;
        slots[n].veto = false;
        n++;
        qsort(slots, (size_t)n, sizeof(slots[0]), pl_slot_cmp);
    }
    return n;
}

/* One scan over the IR: count promotable traffic per slot, check tags and
 * temp classes, and veto any slot touched by a non-promotable access. */
static void pl_scan(ZeroCCCompiler *c, PlSlot *slots, int n, size_t count) {
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE) {
            PlSlot *s = pl_find(slots, n, ins->imm64);
            if (s) {
                s->n_load++;
                if (!zc_temp_is_user(ins->temp_dest)) s->veto = true;
            }
            continue;
        }
        if (ins->op == OP_MOV_MEM) {
            PlSlot *s = pl_find(slots, n, ins->imm64);
            if (s) {
                s->n_store++;
                if (!zc_temp_is_user(ins->temp_src1)) s->veto = true;
            }
            continue;
        }
        if (pl_is_other_access(ins)) {
            for (int k = 0; k < n; k++) {
                if (!slots[k].veto && pl_instr_off_matches(ins, slots[k].off))
                    slots[k].veto = true;
            }
        }
    }
}

bool opt_promote_locals(ZeroCCCompiler *c) {
    struct timespec pl_t0; clock_gettime(CLOCK_MONOTONIC, &pl_t0);
    if (!c) return false;
    if (!opt_is_enabled(OPT_LEVEL_O1)) return false;
    if (c->lowering.has_setjmp || c->lowering.has_capture_mirror) return false;
    if (c->lowering.vla.has_runtime_vla) return false;
    if (c->dwarf.enabled || c->opts.sanitize_address) return false;
    size_t count = ir_get_count(c);
    if (count == 0) return false;
    /* Giant synthesized functions (the temp-churn stress reaches ~200k
     * instructions) make downstream temp-based passes (adce, sccp) go
     * quadratic once every slot access is a register copy. Keep the old
     * memory form there; real functions are far below this. */
    if (count > 20000) return false;

    /* Inline asm may name a local in an "m" operand without any LEA, and a
     * computed goto makes every label a jump target; keep both out. */
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ir_op_has_flags(ins->op, IR_OPF_ASM) || ins->op == OP_JMP_INDIRECT ||
            ins->op == OP_SYSCALL || ins->op == OP_CLONE)
            return false;
    }

    PlSlot *slots = (PlSlot *)malloc(PL_MAX_SLOTS * sizeof(PlSlot));
    if (!slots) return false;
    int n = pl_collect(c, slots);
    if (getenv("ZC_PL_DEBUG"))
        fprintf(stderr, "promote_locals: syms=%zu eligible=%d count=%zu\n", c->loc.count, n, count);
    if (n == 0) { free(slots); return false; }
    pl_scan(c, slots, n, count);
    if (getenv("ZC_PL_DEBUG"))
        for (int k = 0; k < n; k++)
            fprintf(stderr, "  slot off=%lld ld=%d st=%d veto=%d\n",
                    (long long)slots[k].off, slots[k].n_load, slots[k].n_store, (int)slots[k].veto);

    /* A slot whose loads are not all dominated by a store can be read
     * before any write on some path (a conditionally assigned local).
     * The stack slot read was always defined; the promoted temp is not,
     * and the IR verifier rejects it. Veto those slots. */
    bool need_dom = false;
    for (int k = 0; k < n; k++)
        if (!slots[k].veto && slots[k].n_load > 0 && slots[k].n_store > 0) { need_dom = true; break; }
    if (need_dom) {
        if (!cfg_build(c) || !cfg_idom(c)) { free(slots); return false; }
        const int *idom = cfg_idom(c);
        ZeroCCCFG *cfg = &c->ir.cfg;
        int *idx2blk = (int *)malloc(count * sizeof(int));
        if (!idx2blk) { free(slots); return false; }
        for (int b = 0; b < cfg->block_count; b++)
            for (size_t i = cfg->blocks[b].start; i < cfg->blocks[b].end && i < count; i++)
                idx2blk[i] = b;
        for (int k = 0; k < n; k++) {
            PlSlot *s = &slots[k];
            if (s->veto || s->n_load < 1 || s->n_store < 1) continue;
            size_t *stores = (size_t *)malloc((size_t)s->n_store * sizeof(size_t));
            if (!stores) { s->veto = true; continue; }
            size_t ns = 0;
            for (size_t i = 0; i < count; i++) {
                Instr *ins = ir_get(c, i);
                if (ins && ins->op == OP_MOV_MEM && ins->imm64 == s->off) stores[ns++] = i;
            }
            for (size_t i = 0; i < count && !s->veto; i++) {
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op != OP_MOV || ins->temp_src1 != TEMP_NONE || ins->imm64 != s->off) continue;
                /* Walk the dominator chain of the load's block for a store
                 * that dominates this load (earlier in the same block, or
                 * anywhere in a dominating block). */
                bool covered = false;
                for (int b = idx2blk[i]; b >= 0 && !covered; b = (b == idom[b]) ? -1 : idom[b]) {
                    size_t lim = (b == idx2blk[i]) ? i : cfg->blocks[b].end;
                    for (size_t q = 0; q < ns; q++)
                        if (stores[q] >= cfg->blocks[b].start && stores[q] < lim) { covered = true; break; }
                }
                if (!covered) s->veto = true;
            }
            free(stores);
        }
        free(idx2blk);
    }

    bool changed = false;
    for (int k = 0; k < n; k++) {
        PlSlot *s = &slots[k];
        if (s->veto || s->n_load < 1 || s->n_store < 1) continue;
        uint32_t t = (uint32_t)zc_alloc_temp(c);
        zc_temp_tag_set(c, t, s->tag);
        s->temp = t;
        changed = true;
        if (getenv("ZC_PL_DEBUG"))
            fprintf(stderr, "  promoted off=%lld -> temp r%u\n", (long long)s->off, t);
    }
    if (!changed) { free(slots); return false; }

    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        PlSlot *s = NULL;
        if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE)
            s = pl_find(slots, n, ins->imm64);
        else if (ins->op == OP_MOV_MEM)
            s = pl_find(slots, n, ins->imm64);
        if (!s || s->temp == 0) continue;
        if (getenv("ZC_PL_DEBUG"))
            fprintf(stderr, "  rewrite i=%zu %s off=%lld T=r%u dst=r%u src=r%u\n", i,
                ins->op == OP_MOV_MEM ? "store" : "load", (long long)s->off, s->temp,
                ins->temp_dest, ins->temp_src1);
        if (ins->op == OP_MOV_MEM) {
            ins->op = OP_MOV_REG;
            ins->temp_dest = s->temp;
        } else {
            ins->op = OP_MOV_REG;
            ins->temp_src1 = s->temp;
        }
        ins->temp_src2 = TEMP_NONE;
        ins->imm = 0;
        ins->imm64 = 0;
    }
    /* Forward each promoted temp into the consumers of its rewritten
     * loads: `MOV_REG dst, T` followed by uses of dst in the same block
     * becomes uses of T directly, and the copy dies when dst has no other
     * def. Substitution stops at a label (dst may reach the use from
     * another def on another path), at any store to T (T's value changes;
     * dst holds the older one), at asm/setjmp, and at the next def of dst.
     * This is what removes the per-use register copies the weak block-local
     * copy_prop cannot reach.
     * Sprint 523: whether the copy may be deleted is proven by
     * reaching-use counting, not by the sweep's exit shape. The sweep
     * substitutes only same-block uses (no label intervenes, so no jump
     * can enter the window); the copy is deleted exactly when every
     * read that may observe it was substituted - including uses
     * reached by jumping over a redefinition or via a loop back-edge,
     * which the old redefined/end-of-IR exits could not see. Reads of
     * a later incarnation of dst do not observe this copy. */
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op != OP_MOV_REG) continue;
        /* A rewritten load is MOV_REG dst, T where T is a promoted temp. */
        uint32_t t = ins->temp_src1;
        uint32_t dst = ins->temp_dest;
        int sk = -1;
        bool dst_is_slot = false;
        for (int k = 0; k < n; k++) {
            if (slots[k].temp == t) sk = k;
            if (slots[k].temp == dst) dst_is_slot = true;
        }
        /* A store MOV_REG T1, T2 (slot T1 holds promoted temp T2's value)
         * has the same shape as a load copy; forwarding it would delete
         * the store and retag T1's reads as T2's. */
        if (sk < 0 || dst_is_slot || dst == t || !zc_temp_is_user(dst)) continue;
        /* Very dense slots (hundreds of loads in one body) feed the
         * auto-vectorizer a same-temp use pattern it walks superlinearly;
         * leave those loads as copies. */
        if (slots[sk].n_load > 64) continue;
        int reaching = cfg_temp_reaching_use_count(c, i, dst, NULL, NULL);
        int substituted = 0;
        for (size_t j = i + 1; j < count && j - i <= 128; j++) {
            Instr *u = ir_get(c, j);
            if (!u) continue;
            if (u->op == OP_LABEL || ir_op_has_flags(u->op, IR_OPF_ASM) ||
                u->op == OP_SETJMP || u->op == OP_LONGJMP) break;
            if (u->op == OP_MOV_REG && u->temp_dest == t) break; /* store to the slot */
            /* Keep checked reads and their following consumers in the
             * same temp. Forwarding only the consumer lets DCE treat
             * the guard's checked temp as dead. The CFG count includes
             * the guard, so stopping here also keeps the load copy. */
            if (u->op == OP_OVF_TRAP && u->temp_dest == dst) break;
            if (u->temp_src1 == dst) { u->temp_src1 = t; substituted++; }
            if (u->temp_src2 == dst) { u->temp_src2 = t; substituted++; }
            if (u->temp_dest == dst) break; /* redefinition or checked read */
        }
        /* Delete only when every read that may observe this copy was
         * substituted. The 128 bound is a substitution performance
         * cutoff, never a correctness condition (H1). */
        if (reaching >= 0 && reaching == substituted)
            ins->op = OP_NOP;
    }
    free(slots);
    c->ir.cfg_version++;
    if (getenv("ZC_PL_DEBUG")) {
        struct timespec pl_t1; clock_gettime(CLOCK_MONOTONIC, &pl_t1);
        fprintf(stderr, "promote_locals self: %.1f ms count=%zu\n",
            (pl_t1.tv_sec-pl_t0.tv_sec)*1e3 + (pl_t1.tv_nsec-pl_t0.tv_nsec)/1e6, count);
    }
    return true;
}

/* Sprint 637: recognize one strict binary64 recurrence in the late pass.
 * A scalar SSE arithmetic result is already a double; copying its low 64
 * bits through an XMM temp does not change precision or operation order. */
typedef struct {
    size_t init, load, add, update, exit_alias, result;
} PlFpAccum;

static bool pl_fp_eligible(const ZeroCCSym *s) {
    return s->type.tag == TYPE_DOUBLE && s->type.size == 8 &&
           !s->type.is_decimal && !s->type.is_complex && !s->type.is_long_double &&
           !s->type.is_float128 && !s->type.is_atomic && !s->type.is_volatile &&
           !s->is_param && !s->is_static_local && !s->is_extern && !s->is_sroa &&
           !s->is_promoted && !s->addr_taken && !s->is_atomic && !s->is_volatile &&
           s->stack_offset > 0;
}

static size_t pl_fp_next(ZeroCCCompiler *c, size_t i, size_t count) {
    while (++i < count) {
        const Instr *ins = ir_get(c, i);
        if (ins->op != OP_NOP && ins->op != OP_DEAD) break;
    }
    return i;
}

static bool pl_fp_single_use(ZeroCCCompiler *c, size_t def, size_t use) {
    size_t first;
    int first_as_src1;
    return cfg_temp_reaching_use_count(c, def, ir_get(c, def)->temp_dest,
                                     &first, &first_as_src1) == 1 &&
           first == use && first_as_src1;
}

/* Require a header test, one linear body/latch and one exit edge. The
 * preheader owns the init, so zero trips still produce the exact init bits.
 * Inner loops can match even when the enclosing function has outer loops. */
static bool pl_fp_loop(const ZeroCCCFG *cfg, const PlFpAccum *p) {
    for (int l = 0; l < cfg->loop_count; l++) {
        int h = cfg->loops[l].header, latch = cfg->loops[l].backedge_from;
        const ZeroCCBlock *head = &cfg->blocks[h];
        if (!head->reachable || latch <= h || latch + 1 >= cfg->block_count ||
            head->succ_count != 2 || head->pred_count != 2) continue;
        int exit = latch + 1;
        if (!((head->succ[0] == h + 1 && head->succ[1] == exit) ||
              (head->succ[1] == h + 1 && head->succ[0] == exit))) continue;
        int pre = head->preds[0] == latch ? head->preds[1] : head->preds[0];
        if (pre < 0 || pre >= h || (head->preds[0] != latch && head->preds[1] != latch)) continue;
        const ZeroCCBlock *init = &cfg->blocks[pre], *out = &cfg->blocks[exit];
        if (init->succ_count != 1 || init->succ[0] != h ||
            p->init < init->start || p->init >= init->end ||
            out->pred_count != 1 || out->preds[0] != h ||
            p->result < out->start || p->result >= out->end ||
            (p->exit_alias != (size_t)-1 && p->exit_alias < out->start)) continue;
        bool linear = true, has_update = false;
        for (int b = h + 1; b <= latch; b++) {
            const ZeroCCBlock *body = &cfg->blocks[b];
            if (body->pred_count != 1 || body->preds[0] != b - 1 ||
                body->succ_count != 1 || body->succ[0] != (b == latch ? h : b + 1)) {
                linear = false;
                break;
            }
            if (p->load >= body->start && p->update < body->end) has_update = true;
        }
        if (linear && has_update) return true;
    }
    return false;
}

/* Every direct touch of this frame offset must be one of the recognized
 * accesses. The only accepted LEA is a same-block, sole-use double reload.
 * As in integer promotion, bump-only allocation keeps other slots disjoint. */
static bool pl_fp_match(ZeroCCCompiler *c, int64_t off, size_t count, PlFpAccum *p) {
    const size_t none = (size_t)-1;
    *p = (PlFpAccum){none, none, none, none, none, none};
    for (size_t i = 0; i < count; i++) {
        const Instr *ins = ir_get(c, i);
        if ((ins->op == OP_FLOAD || ins->op == OP_FSTORE) && ins->imm64 == off) {
            if (ins->temp_src2 != TEMP_NONE) return false;
            if (ins->op == OP_FSTORE) {
                if (!zc_temp_is_user(ins->temp_src1)) return false;
                if (p->init == none) p->init = i;
                else if (p->update == none) p->update = i;
                else return false;
            } else {
                if (ins->temp_src1 != TEMP_NONE || !zc_temp_is_user(ins->temp_dest)) return false;
                if (p->load == none) p->load = i;
                else if (p->result == none) p->result = i;
                else return false;
            }
        } else if (ins->op == OP_LEA && ins->imm64 == off) {
            if (p->result != none || ins->temp_src1 != TEMP_NONE || ins->temp_src2 != TEMP_NONE)
                return false;
            size_t next = pl_fp_next(c, i, count);
            if (next == count) return false;
            const Instr *read = ir_get(c, next);
            if (read->op != OP_VLOADSD || read->imm || read->imm64 ||
                read->temp_src1 != ins->temp_dest || read->temp_src2 != TEMP_NONE ||
                !zc_temp_is_user(read->temp_dest) || !pl_fp_single_use(c, i, next)) return false;
            p->exit_alias = i;
            p->result = next;
        } else if (pl_instr_off_matches(ins, off) &&
                   (pl_is_other_access(ins) || ins->op == OP_MOV_MEM ||
                    (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE))) return false;
    }
    if (!(p->init < p->load && p->load < p->update && p->update < p->result && p->result < count))
        return false;
    p->add = pl_fp_next(c, p->load, count);
    if (p->add >= p->update || pl_fp_next(c, p->add, count) != p->update) return false;
    const Instr *add = ir_get(c, p->add);
    return add->op == OP_FADD && add->temp_src1 == ir_get(c, p->load)->temp_dest &&
           add->temp_dest == ir_get(c, p->update)->temp_src1 &&
           pl_fp_loop(&c->ir.cfg, p) && pl_fp_single_use(c, p->load, p->add) &&
           pl_fp_single_use(c, p->add, p->update);
}

bool opt_promote_fp_accumulator(ZeroCCCompiler *c) {
    if (!c || c->tgt.isa != ISA_X86_64 || c->lowering.has_setjmp || c->lowering.has_capture_mirror ||
        c->lowering.vla.has_runtime_vla || c->dwarf.enabled || c->opts.sanitize_address) return false;
    size_t count = ir_get_count(c);
    if (!count || count > 20000) return false;
    size_t first = 0;
    while (first < c->loc.count && !pl_fp_eligible(&c->loc.syms[first])) first++;
    if (first == c->loc.count || !cfg_build(c) || !c->ir.cfg.loop_count) return false;
    for (size_t i = 0; i < count; i++) {
        Opcode op = ir_get(c, i)->op;
        if (ir_op_has_flags(op, IR_OPF_ASM | IR_OPF_CALL | IR_OPF_SETJMP | IR_OPF_NLGOTO) ||
            op == OP_JMP_INDIRECT) return false;
    }
    for (size_t i = first; i < c->loc.count; i++) {
        const ZeroCCSym *s = &c->loc.syms[i];
        if (!pl_fp_eligible(s)) continue;
        bool shared = false;
        for (size_t j = 0; j < c->loc.count; j++) {
            if (j != i && c->loc.syms[j].stack_offset == s->stack_offset) {
                shared = true;
                break;
            }
        }
        if (shared) continue;
        PlFpAccum p;
        if (!pl_fp_match(c, -(int64_t)s->stack_offset, count, &p)) continue;
        uint32_t accum = (uint32_t)zc_alloc_temp(c);
        zc_temp_tag_set(c, accum, ZC_TAG_FLOAT(ZC_TAGW_8));
        Instr *init = ir_get(c, p.init), *add = ir_get(c, p.add), *result = ir_get(c, p.result);
        init->op = OP_FMOV;
        init->temp_dest = accum;
        init->imm = 0;
        init->imm64 = 0;
        ir_get(c, p.load)->op = OP_NOP;
        add->temp_dest = accum;
        add->temp_src1 = accum;
        ir_get(c, p.update)->op = OP_NOP;
        if (p.exit_alias != (size_t)-1) ir_get(c, p.exit_alias)->op = OP_NOP;
        result->op = OP_FMOV;
        result->temp_src1 = accum;
        result->temp_src2 = TEMP_NONE;
        result->imm = 0;
        result->imm64 = 0;
        zero_cc_cfg_bump_version(c);
        return true;
    }
    return false;
}
