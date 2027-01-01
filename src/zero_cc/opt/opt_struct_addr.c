/* PASS: struct_addr, Sprints 659/672/677 late scalar element address reuse.
 * REQUIRES: x86-64, AArch64 or RV64 O2/O3; five exact private-base chains in one loop block;
 *           extend into its conditional arm only when the diamond and index
 *           stability prove that the same address reaches that arm.
 * PRESERVES: memory access widths/order, scalar arithmetic and control flow.
 * REFUSES: mutable/escaped slots, changed indices, extra uses and flag readers.
 * GATES: native, optimizer, five-ISA, struct_element_reuse.c.
 */
#include "zero_cc/opt/opt_struct_addr.h"

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_pass.h"

#define STRUCT_ADDR_CHAINS 5

typedef struct {
    size_t load, extend, stride, mul, add;
    uint32_t index;
} StructAddrChain;

static bool dead_or_nop(Opcode op) {
    return op == OP_DEAD || op == OP_NOP;
}

/* The first argument is a private spilled pointer. Refuse any way to
 * expose frame addresses, any call/asm, and any overlapping slot store.
 * The only indirect stores left are scalar element stores through C
 * pointer values; none can name this function's private spill slot. */
static bool struct_addr_private_slot(ZeroCCCompiler *c, int64_t *offset) {
    size_t fn_idx = c->lowering.current_func_idx;
    if (fn_idx >= c->syms.function_count) return false;
    const ZeroCCFunction *fn = &c->syms.functions[fn_idx];
    if (fn->is_ms_abi || fn->is_variadic || fn->is_nested || fn->is_interrupt ||
        fn->nl_label_count || fn->param_count != 2 || !fn->param_types ||
        fn->return_type.tag != TYPE_VOID) return false;
    const ZeroCCType *base = &fn->param_types[0], *count = &fn->param_types[1];
    if (base->tag != TYPE_PTR || base->is_volatile || base->is_atomic || !base->base ||
        base->base->tag != TYPE_STRUCT || base->base->size != 24 ||
        count->tag != TYPE_INT32 || count->size != 4 || count->is_volatile || count->is_atomic) return false;
    const Instr *a = ir_get(c, 0), *n = ir_get(c, 1);
    if (!a || !n || a->op != OP_PARAM_SAVE_INT || n->op != OP_PARAM_SAVE_INT ||
        a->imm != 0 || n->imm != 1 || a->imm64 < 8 || a->imm64 > INT32_MAX ||
        n->imm64 < 8 || n->imm64 > INT32_MAX || a->imm64 % 8 || n->imm64 % 8 || a->imm64 == n->imm64)
        return false;
    *offset = -a->imm64;
    for (size_t i = 2; i < ir_get_count(c); ++i) {
        const Instr *x = ir_get(c, i);
        const uint32_t values[] = {x->temp_dest, x->temp_src1, x->temp_src2};
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t t = values[j];
            if (t == VREG_SP || t == VREG_FP || t == VREG_4 || t == VREG_5) return false;
        }
        switch (x->op) {
        case OP_NOP: case OP_DEAD: case OP_LABEL: case OP_MOV_IMM: case OP_MOV_REG:
        case OP_SEXT32: case OP_ADD: case OP_MUL: case OP_XOR: case OP_AND: case OP_SAR: case OP_SHR:
        case OP_CMP: case OP_JE: case OP_JMP:
            break;
        case OP_COND_SET: {
            /* Every flags reader in this closed function must have a fresh
             * compare. JE tests its explicit GPR operand in both emitters. */
            size_t p = i;
            while (p > 0 && dead_or_nop(ir_get(c, p - 1)->op)) --p;
            if (!p || ir_get(c, p - 1)->op != OP_CMP) return false;
            break;
        }
        case OP_DEREF: case OP_LOAD_32: case OP_STORE_32: case OP_STORE_64:
            break;
        case OP_MOV:
            if (x->temp_src1 != TEMP_NONE || x->temp_src2 != TEMP_NONE || x->imm64 >= 0) return false;
            break;
        case OP_MOV_MEM:
            if (x->imm64 >= 0 || x->imm64 < INT32_MIN ||
                (x->imm64 > *offset - 8 && x->imm64 < *offset + 8)) return false;
            break;
        default: return false;
        }
    }
    return true;
}

static bool exact_use(ZeroCCCompiler *c, size_t def, size_t use) {
    size_t first;
    return cfg_temp_reaching_use_count(c, def, ir_get(c, def)->temp_dest, &first, NULL) == 1 && first == use;
}

static bool struct_addr_chain(ZeroCCCompiler *c, size_t at, size_t end, int64_t off,
                              StructAddrChain *chain) {
    const Instr *load = ir_get(c, at);
    if (load->op != OP_MOV || load->imm64 != off || load->width) return false;
    size_t pos[4], count = 0;
    for (size_t i = at + 1; i < end && count < 4; ++i) {
        if (!dead_or_nop(ir_get(c, i)->op)) pos[count++] = i;
    }
    if (count != 4) return false;
    const Instr *ix = ir_get(c, pos[0]), *stride = ir_get(c, pos[1]);
    const Instr *mul = ir_get(c, pos[2]), *add = ir_get(c, pos[3]);
    if (ix->op != OP_SEXT32 || ix->imm64 || ix->temp_dest == ix->temp_src1 ||
        !zc_temp_is_user(ix->temp_src1) || stride->op != OP_MOV_IMM || stride->imm64 != 24 ||
        mul->op != OP_MUL || mul->width || mul->imm64 ||
        mul->temp_src1 != ix->temp_dest || mul->temp_src2 != stride->temp_dest ||
        add->op != OP_ADD || add->width || add->imm64 ||
        add->temp_src1 != load->temp_dest || add->temp_src2 != mul->temp_dest ||
        !exact_use(c, at, pos[3]) || !exact_use(c, pos[0], pos[2]) ||
        !exact_use(c, pos[1], pos[2]) || !exact_use(c, pos[2], pos[3])) return false;
    *chain = (StructAddrChain){at, pos[0], pos[1], pos[2], pos[3], ix->temp_src1};
    return true;
}

/* There are no interposed control edges or flag readers. OP_JE at the
 * end of this block tests its explicit operand on all enabled targets.
 * No field memory operation is moved or removed. */
static bool struct_addr_body(ZeroCCCompiler *c, const ZeroCCBlock *body, int64_t off,
                             StructAddrChain chains[STRUCT_ADDR_CHAINS], size_t first_uses[2]) {
    size_t n = 0;
    if (body->end <= body->start || ir_get(c, body->end - 1)->op != OP_JE) return false;
    for (size_t i = body->start; i < body->end - 1; ++i) {
        const Instr *x = ir_get(c, i);
        switch (x->op) {
        case OP_NOP: case OP_DEAD: case OP_LABEL: case OP_MOV_IMM: case OP_MOV_REG:
        case OP_MOV_MEM: case OP_SEXT32: case OP_DEREF: case OP_LOAD_32: case OP_ADD: case OP_MUL:
        case OP_SAR: case OP_SHR: case OP_XOR: case OP_AND: case OP_STORE_64:
            break;
        case OP_MOV:
            if (x->imm64 == off) {
                if (n == STRUCT_ADDR_CHAINS || !struct_addr_chain(c, i, body->end, off, &chains[n]))
                    return false;
                ++n;
            }
            break;
        default: return false;
        }
    }
    if (n != STRUCT_ADDR_CHAINS) return false;
    uint32_t index = chains[0].index;
    for (size_t k = 1; k < n; ++k) if (chains[k].index != index) return false;
    for (size_t i = chains[0].load; i <= chains[n - 1].add; ++i) {
        const Instr *x = ir_get(c, i);
        if (!dead_or_nop(x->op) && x->temp_dest == index) return false;
    }
    size_t first_add = chains[0].add;
    uint32_t addr = ir_get(c, first_add)->temp_dest;
    int uses = cfg_temp_reaching_use_count(c, first_add, addr, &first_uses[0], NULL);
    first_uses[1] = SIZE_MAX;
    if (uses < 1 || uses > 2 || first_uses[0] >= body->end) return false;
    const Instr *use = ir_get(c, first_uses[0]);
    if (use->op != OP_MOV_MEM || use->temp_src1 != addr) return false;
    if (uses == 1) return true;
    /* RV64 can forward the just-stored address into the following MOV_REG.
     * Admit exactly these two same-block reads of the first ADD, and keep
     * the slot store and the forwarded copy. Reject every other extra use. */
    if (c->tgt.isa != ISA_RISCV64) return false;
    size_t next = first_uses[0] + 1;
    while (next < body->end && dead_or_nop(ir_get(c, next)->op)) ++next;
    if (next == body->end) return false;
    const Instr *copy = ir_get(c, next);
    if (copy->op != OP_MOV_REG || copy->temp_src1 != addr || copy->temp_src2 != TEMP_NONE)
        return false;
    first_uses[1] = next;
    return true;
}

/* The only route into the conditional ID arm is the nonzero edge of
 * the already-proven hot block. The zero edge is label-only and both
 * edges rejoin immediately before the latch. No load or store in the arm
 * moves: only its address prefix is replaced. */
static bool struct_addr_if_arm(ZeroCCCompiler *c, const ZeroCCCFG *cfg, int bb,
                               int64_t off, const StructAddrChain *last, StructAddrChain *out) {
    const ZeroCCBlock *body = &cfg->blocks[bb];
    int arm_idx = bb + 1;
    if (arm_idx >= cfg->block_count || body->succ_count != 2) return false;
    int skip_idx = body->succ[0] == arm_idx ? body->succ[1] : body->succ[0];
    if ((body->succ[0] != arm_idx && body->succ[1] != arm_idx) ||
        skip_idx <= arm_idx || skip_idx >= cfg->block_count) return false;
    const ZeroCCBlock *arm = &cfg->blocks[arm_idx], *skip = &cfg->blocks[skip_idx];
    if (!arm->reachable || !skip->reachable || arm->start != body->end ||
        arm->pred_count != 1 || arm->preds[0] != bb || skip->pred_count != 1 || skip->preds[0] != bb ||
        arm->succ_count != 1 || skip->succ_count != 1 || arm->succ[0] != skip->succ[0] ||
        arm->succ[0] <= skip_idx || arm->succ[0] >= cfg->block_count) return false;
    const ZeroCCBlock *join = &cfg->blocks[arm->succ[0]];
    if (join->pred_count != 2 || skip->start != arm->end || join->start != skip->end) return false;
    for (size_t i = skip->start; i < skip->end; ++i) {
        Opcode op = ir_get(c, i)->op;
        if (op != OP_LABEL && !dead_or_nop(op)) return false;
    }
    bool got = false;
    size_t loads = 0, stores = 0;
    for (size_t i = arm->start; i < arm->end; ++i) {
        const Instr *x = ir_get(c, i);
        switch (x->op) {
        case OP_NOP: case OP_DEAD: case OP_LABEL: case OP_MOV_IMM: case OP_MOV_REG:
        case OP_SEXT32: case OP_ADD: case OP_MUL: case OP_JMP:
            break;
        case OP_LOAD_32: ++loads; break;
        case OP_STORE_32: ++stores; break;
        case OP_MOV:
            if (got || x->imm64 != off || !struct_addr_chain(c, i, arm->end, off, out) ||
                out->index != last->index) return false;
            got = true;
            break;
        default: return false;
        }
    }
    if (!got || loads != 1 || stores != 1) return false;
    for (size_t i = last->add + 1; i < out->extend; ++i) {
        const Instr *x = ir_get(c, i);
        if (!dead_or_nop(x->op) && x->temp_dest == last->index) return false;
    }
    return true;
}

static void struct_addr_share(ZeroCCCompiler *c, const StructAddrChain *p, uint32_t saved) {
    Instr *add = ir_get(c, p->add);
    add->op = OP_MOV_REG;
    add->temp_src1 = saved;
    add->temp_src2 = TEMP_NONE;
    add->cond = 0;
    add->width = 0;
    add->imm = 0;
    add->imm64 = 0;
    ir_get(c, p->load)->op = ir_get(c, p->extend)->op = OP_DEAD;
    ir_get(c, p->stride)->op = ir_get(c, p->mul)->op = OP_DEAD;
}

size_t opt_reuse_struct_element_addr(ZeroCCCompiler *c) {
    if (!c || (c->tgt.isa != ISA_X86_64 && c->tgt.isa != ISA_AARCH64 && c->tgt.isa != ISA_RISCV64) ||
        c->opts.opt_level < OPT_LEVEL_O2 ||
        c->is_win64_abi || c->dwarf.enabled || c->opts.profile_generate ||
        c->opts.sanitize_address || c->opts.sanitize_overflow || c->opts.sanitize_null ||
        c->opts.sanitize_ptr_overflow || c->opts.sanitize_vla_bound || c->opts.sanitize_bool ||
        c->lowering.static_local_rt_off || c->lowering.has_frame_address ||
        c->lowering.has_stack_protector || c->label_patcher.user_label_count ||
        (uint32_t)c->ir.next_temp_id >= 65535) return 0;
    int64_t off;
    if (!struct_addr_private_slot(c, &off) || !cfg_build(c)) return 0;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    for (int i = 0; i < cfg->loop_count; ++i) {
        int h = cfg->loops[i].header, bb = h + 1;
        if (h <= 0 || bb >= cfg->block_count || cfg->loops[i].backedge_from <= bb) continue;
        const ZeroCCBlock *body = &cfg->blocks[bb], *head = &cfg->blocks[h];
        if (!body->reachable || body->pred_count != 1 || body->preds[0] != h ||
            !head->reachable || head->succ_count != 2 || head->end != body->start || body->succ_count != 2) continue;
        StructAddrChain chains[STRUCT_ADDR_CHAINS];
        size_t first_uses[2];
        if (!struct_addr_body(c, body, off, chains, first_uses)) continue;
        StructAddrChain tail;
        bool share_tail = struct_addr_if_arm(c, cfg, bb, off, &chains[STRUCT_ADDR_CHAINS - 1], &tail);
        uint32_t saved = (uint32_t)zc_alloc_temp(c);
        zc_temp_tag_set(c, saved, ZC_TAG_PTR);
        ir_get(c, chains[0].add)->temp_dest = saved;
        ir_get(c, first_uses[0])->temp_src1 = saved;
        if (first_uses[1] != SIZE_MAX) ir_get(c, first_uses[1])->temp_src1 = saved;
        for (size_t k = 1; k < STRUCT_ADDR_CHAINS; ++k) struct_addr_share(c, &chains[k], saved);
        if (share_tail) struct_addr_share(c, &tail, saved);
        cfg_invalidate(c);
        return STRUCT_ADDR_CHAINS - 1 + (share_tail ? 1 : 0);
    }
    return 0;
}
