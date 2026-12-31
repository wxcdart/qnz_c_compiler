/* PASS: loop_idiom   FILE: src/zero_cc/opt/opt_loop_idiom.c
 * Replace a proven large constant-trip fill or copy with a target inline
 * operation. AArch64 initially handles only complete 16-byte chunks. Keep any live final counter value.
 * Restrict the matcher to direct access to fixed internal-linkage arrays;
 * unknown aliasing, qualified access and noncanonical loops are left alone.
 */
#include "zero_cc/opt/opt_loop_idiom.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/opt_loop.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

typedef enum {
    IDIOM_NONE = 0,
    IDIOM_MEMSET,
    IDIOM_MEMCPY
} IdiomKind;

typedef struct {
    int H;                  /* Header index */
    int E;                  /* Backedge index */
    int bh_end;             /* Header test terminal (JE/JNE) index */
    IdiomKind kind;         /* IDIOM_MEMSET or IDIOM_MEMCPY */
    int elem_size;          /* 1, 2, 4, or 8 bytes */
    int dest_base_def;      /* In-loop definition index of dest_base (-1 if pre-loop) */
    int src_base_def;       /* In-loop definition index of src_base (-1 if pre-loop) */
    int64_t val_const;      /* Constant value (if constant) */
    int64_t bound_const;    /* Constant bound value */
    uint32_t counter_temp;  /* Promoted signed int loop counter */
    bool counter_live;
} IdiomPlan;

/* Helper: trace temp definition backward within a range */
static int idiom_find_def(ZeroCCCompiler *c, int start, int end, uint32_t temp) {
    if (temp == TEMP_NONE) return -1;
    for (int i = end; i >= start; i--) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_DEAD || ins->op == OP_NOP) continue;
        if (ins->temp_dest == temp) return i;
    }
    return -1;
}

/* Trace a value at its use, not just by temp id: the pipeline recycles
 * temps even within a basic block. Only these conversions preserve a
 * signed int counter over the proven nonnegative iteration range. */
static uint32_t idiom_trace(ZeroCCCompiler *c, int lo, int *pos, uint32_t t, bool sext) {
    while (*pos > lo && t != TEMP_NONE) {
        int d = idiom_find_def(c, lo, *pos - 1, t);
        if (d < 0) break;
        Instr *x = ir_get(c, d);
        if (x->op != OP_MOV_REG && !(sext && x->op == OP_SEXT32)) break;
        t = x->temp_src1;
        *pos = d;
    }
    return t;
}

static bool idiom_const(ZeroCCCompiler *c, int lo, int pos, uint32_t t, int64_t *value) {
    t = idiom_trace(c, lo, &pos, t, true);
    int d = idiom_find_def(c, lo, pos - 1, t);
    if (d < 0 || ir_get(c, d)->op != OP_MOV_IMM || ir_get(c, d)->width) return false;
    *value = ir_get(c, d)->imm64;
    return *value >= INT32_MIN && *value <= INT32_MAX;
}

static bool idiom_counter_ref(ZeroCCCompiler *c, int h, int pos, uint32_t t, uint32_t counter) {
    return idiom_trace(c, h, &pos, t, true) == counter &&
           idiom_find_def(c, h, pos - 1, counter) < 0;
}

/* Restrict the first revived matcher to known arrays, with no alias,
 * linkage interposition, named section or qualified elements. An arbitrary
 * pointer (even one with a different temp id) cannot prove non-overlap. */
static ZeroCCGlobalVar *idiom_array_named(ZeroCCCompiler *c, const char *name, int width) {
    ZeroCCGlobalVar *gv = find_global_var(c, name);
    if (!gv || !gv->is_static || !zc_global_binds_locally(c, gv) || gv->is_tls || gv->alias_target[0] ||
        gv->section[0] || gv->type.tag != TYPE_ARRAY || !gv->type.base ||
        (gv->type.is_const || gv->type.is_volatile || gv->type.is_atomic) ||
        (gv->type.base->is_volatile || gv->type.base->is_atomic) ||
        !zero_cc_type_is_integer(gv->type.base) || gv->type.base->tag == TYPE_BOOL ||
        gv->type.base->size != (size_t)width) return NULL;
    return gv;
}

static ZeroCCGlobalVar *idiom_array(ZeroCCCompiler *c, int def, int width) {
    if (def < 0) return NULL;
    const Instr *x = ir_get(c, def);
    return x->op == OP_MOV_GLOBAL ? idiom_array_named(c, (const char *)(intptr_t)x->imm64, width) : NULL;
}

#define IDIOM_MIN_BYTES 128u

static unsigned idiom_chunk_bytes(const ZeroCCCompiler *c) {
    if (c->tgt.isa == ISA_AARCH64) return 16;
    if (c->tgt.isa == ISA_RISCV64) return 8;
    return 0;
}

/* RV64 does not assume that a misaligned doubleword access works. */
static bool idiom_byte_alignment(const ZeroCCCompiler *c, const ZeroCCGlobalVar *gv) {
    return c->tgt.isa != ISA_RISCV64 || (gv->type.align >= 8 && gv->data_offset % 8 == 0);
}

static int idiom_base(ZeroCCCompiler *c, int h, int pos, uint32_t t, uint32_t counter, int width) {
    t = idiom_trace(c, h, &pos, t, false);
    int a = idiom_find_def(c, h, pos - 1, t);
    if (a < 0 || ir_get(c, a)->op != OP_ADD || ir_get(c, a)->width) return -1;
    Instr *sum = ir_get(c, a);
    /* Sprint 1399: LICM may have hoisted the global-address
     * materialization into the preheader segment before the header
     * label; trace the base there too. The segment ends at the
     * previous label/branch, so the definition dominates the loop. */
    int lo = h - 1;
    while (lo >= 0 && !ir_op_has_flags(ir_get(c, lo)->op,
           IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_RET | IR_OPF_LABEL)) --lo;
    lo++;
    for (int swap = 0; swap < 2; ++swap) {
        uint32_t base = swap ? sum->temp_src2 : sum->temp_src1;
        uint32_t index = swap ? sum->temp_src1 : sum->temp_src2;
        int base_use = a, index_use = a;
        base = idiom_trace(c, lo, &base_use, base, false);
        int bdef = idiom_find_def(c, lo, base_use - 1, base);
        if (!idiom_array(c, bdef, width)) continue;
        if (width != 1) {
            index = idiom_trace(c, h, &index_use, index, false);
            int shift = idiom_find_def(c, h, index_use - 1, index);
            if (shift < 0) continue;
            Instr *sh = ir_get(c, shift);
            int64_t k;
            if (sh->op != OP_SHL || sh->width || !idiom_const(c, h, shift, sh->temp_src2, &k) ||
                k != (width == 2 ? 1 : width == 4 ? 2 : 3)) continue;
            index = sh->temp_src1;
            index_use = shift;
        }
        if (idiom_counter_ref(c, h, index_use, index, counter)) return bdef;
    }
    return -1;
}

static bool idiom_branch_or_label(const Instr *x) {
    return ir_op_has_flags(x->op, IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_RET | IR_OPF_LABEL);
}

static int idiom_preheader_start(ZeroCCCompiler *c, int h) {
    int lo = h - 1;
    while (lo >= 0 && !idiom_branch_or_label(ir_get(c, lo))) --lo;
    return lo + 1;
}

static bool idiom_init(ZeroCCCompiler *c, int h, uint32_t counter) {
    int lo = idiom_preheader_start(c, h);
    int64_t value;
    return idiom_const(c, lo, h, counter, &value) && value == 0;
}

static int idiom_previous(ZeroCCCompiler *c, int p) {
    while (--p >= 0 && (ir_get(c, p)->op == OP_NOP || ir_get(c, p)->op == OP_DEAD)) {}
    return p;
}

/* Require a signed int counter compared with a positive constant. */
static bool idiom_header(ZeroCCCompiler *c, IdiomPlan *p) {
    int h = p->H, branch = h + 1;
    for (; branch < p->E; ++branch) {
        Opcode op = ir_get(c, branch)->op;
        if (op == OP_JE) break;
        if (op != OP_NOP && op != OP_DEAD && op != OP_MOV_REG && op != OP_MOV &&
            op != OP_MOV_IMM && op != OP_SEXT32 && op != OP_CMP && op != OP_COND_SET) return false;
    }
    if (branch >= p->E) return false;
    int cs = idiom_previous(c, branch), cmp = idiom_previous(c, cs);
    if (cmp <= h) return false;
    Instr *b = ir_get(c, branch), *s = ir_get(c, cs), *m = ir_get(c, cmp);
    if (s->op != OP_COND_SET || s->cond != CC_LT || m->op != OP_CMP || m->cond ||
        b->temp_src1 != s->temp_dest)
        return false;
    p->bh_end = branch;
    int exit = p->E + 1;
    while (exit < (int)ir_get_count(c) && (ir_get(c, exit)->op == OP_DEAD || ir_get(c, exit)->op == OP_NOP)) ++exit;
    if (exit == (int)ir_get_count(c) || ir_get(c, exit)->op != OP_LABEL || ir_get(c, exit)->label_idx != b->label_idx)
        return false;
    int idx = idiom_find_def(c, h, cmp - 1, m->temp_src1);
    if (idx < 0 || ir_get(c, idx)->op != OP_SEXT32) return false;
    int use = cmp;
    p->counter_temp = idiom_trace(c, h, &use, m->temp_src1, true);
    if (!zc_temp_is_user(p->counter_temp) ||
        idiom_find_def(c, h, cmp - 1, p->counter_temp) >= 0 || !idiom_init(c, h, p->counter_temp)) return false;
    if (m->temp_src2 == m->temp_src1 || m->temp_src2 == s->temp_dest) return false;
    int lo = idiom_preheader_start(c, h), bound_use = cmp;
    uint32_t bound_temp = m->temp_src2;
    for (;;) {
        int d = idiom_find_def(c, lo, bound_use - 1, bound_temp);
        if (d < 0) return false;
        /* A preheader value must survive the backedge until its first use.
         * This also applies to each root of a copy or extension chain. */
        if (d < h && idiom_find_def(c, h, p->E - 1, bound_temp) >= 0) return false;
        Instr *x = ir_get(c, d);
        if (x->op == OP_MOV_IMM && !x->width) {
            p->bound_const = x->imm64;
            break;
        }
        if (x->op != OP_MOV_REG && x->op != OP_SEXT32) return false;
        bound_use = d;
        bound_temp = x->temp_src1;
    }
    if (p->bound_const <= 0 || p->bound_const > INT32_MAX) return false;
    /* Every header instruction must be pure so we can drop the test. */
    for (int i = h + 1; i < cmp; ++i) {
        Instr *x = ir_get(c, i);
        if (x->op == OP_MOV || x->op == OP_CMP || x->op == OP_COND_SET) return false;
    }
    return true;
}

static bool idiom_step(ZeroCCCompiler *c, const IdiomPlan *p, int store) {
    int last = idiom_previous(c, p->E);
    if (last <= store) return false;
    Instr *tail = ir_get(c, last);
    if (tail->op != OP_MOV_REG || tail->temp_dest != (uint32_t)p->counter_temp) return false;
    int use = last;
    uint32_t step = idiom_trace(c, p->bh_end + 1, &use, tail->temp_src1, true);
    int i = idiom_find_def(c, p->bh_end + 1, use - 1, step);
    if (i <= store || ir_get(c, i)->op != OP_ADD || ir_get(c, i)->width) return false;
    Instr *add = ir_get(c, i);
    for (int swap = 0; swap < 2; ++swap) {
        uint32_t ctr = swap ? add->temp_src2 : add->temp_src1;
        uint32_t inc = swap ? add->temp_src1 : add->temp_src2;
        int64_t one;
        if (!idiom_counter_ref(c, p->H, i, ctr, p->counter_temp)) continue;
        int use = i, lo = idiom_preheader_start(c, p->H);
        uint32_t root = idiom_trace(c, lo, &use, inc, true);
        int d = idiom_find_def(c, lo, use - 1, root);
        if (d < p->H && (use != i || idiom_find_def(c, p->H, p->E - 1, inc) >= 0)) continue;
        if (idiom_const(c, lo, i, inc, &one) && one == 1) return true;
    }
    return false;
}

/* All iteration-carried values must be redefined before use in the next
 * iteration, except the proven counter. IR IDs are recycled: a new write
 * kills the old value on a straight-line path, not after a branch. */
static bool idiom_used_before_def(ZeroCCCompiler *c, uint32_t t, int start, int end,
                                  bool straight) {
    for (int i = start; i < end; ++i) {
        Instr *x = ir_get(c, i);
        if (x->op == OP_NOP || x->op == OP_DEAD) continue;
        if (x->temp_src1 == t || x->temp_src2 == t) return true;
        if (!straight && idiom_branch_or_label(x)) {
            /* Once control flow diverges there is no single killing def. */
            for (int j = i + 1; j < end; ++j) {
                Instr *y = ir_get(c, j);
                if (y->op != OP_DEAD && y->op != OP_NOP && (y->temp_src1 == t || y->temp_src2 == t))
                    return true;
            }
            return false;
        }
        if (x->temp_dest == t && !ir_op_has_flags(x->op, IR_OPF_CALL)) return false;
    }
    return false;
}

static bool idiom_check_live(ZeroCCCompiler *c, IdiomPlan *p) {
    int end = (int)ir_get_count(c);
    int exit_body = p->E + 1;
    while (exit_body < end && (ir_get(c, exit_body)->op == OP_LABEL ||
           ir_get(c, exit_body)->op == OP_NOP || ir_get(c, exit_body)->op == OP_DEAD)) ++exit_body;
    p->counter_live = idiom_used_before_def(c, p->counter_temp, exit_body, end, false);
    for (int i = p->H + 1; i < p->E; ++i) {
        Instr *x = ir_get(c, i);
        uint32_t t = x->temp_dest;
        if (x->op == OP_NOP || x->op == OP_DEAD || t == TEMP_NONE || t == p->counter_temp) continue;
        /* Keep no loop-carried temp or live-out except the proven counter. */
        if (i > p->bh_end && idiom_used_before_def(c, t, p->H + 1, i, true)) return false;
        if (idiom_used_before_def(c, t, exit_body, end, false)) return false;
    }
    return true;
}

/* IR loads/stores are not yet reliably marked volatile, including casts
 * of an ordinary array to volatile element pointers. Fail closed when the
 * preprocessed source is unavailable or contains such a qualifier. Only
 * scan after a rare loop candidate passes the cheaper checks. */
static bool idiom_unqualified_source(const ZeroCCCompiler *c) {
    if (c->lto_mode || !c->lex.tokens || !c->lex.token_count) return false;
    for (size_t i = 0; i < c->lex.token_count; ++i) {
        const ZeroCCToken *t = &c->lex.tokens[i];
        if (t->type == TK_VOLATILE || t->type == TK_ATOMIC ||
            (t->type == TK_IDENT && strcmp(t->str_val, "__volatile") == 0)) return false;
    }
    return true;
}

static bool idiom_analyze_loop(ZeroCCCompiler *c, const LoopInfo *loop, IdiomPlan *p) {
    *p = (IdiomPlan){.H = loop->header_idx, .E = loop->exit_idx};
    if (loop->side_entry || p->H < 0 || p->E <= p->H || p->E - p->H > 64 ||
        p->E >= (int)ir_get_count(c)) return false;
    Instr *header = ir_get(c, p->H), *back = ir_get(c, p->E);
    if (header->op != OP_LABEL || back->op != OP_JMP || back->label_idx != header->label_idx ||
        !idiom_header(c, p)) return false;
    /* Physical-register definitions and masked/offset memory accesses are
     * not part of the scalar loop shape. */
    int load = -1, store = -1, load_width = 0;
    for (int i = p->bh_end + 1; i < p->E; ++i) {
        Instr *x = ir_get(c, i);
        if (x->op == OP_NOP || x->op == OP_DEAD) continue;
        if (x->temp_dest != TEMP_NONE && !zc_temp_is_user(x->temp_dest)) return false;
        if (x->temp_dest == p->counter_temp && i != idiom_previous(c, p->E)) return false;
        switch (x->op) {
            case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
                if (store >= 0 || x->imm64 || x->imm) return false;
                store = i;
                p->elem_size = x->op == OP_STORE_BYTE ? 1 : x->op == OP_STORE_16 ? 2 : x->op == OP_STORE_32 ? 4 : 8;
                break;
            case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32: case OP_DEREF:
                if (load >= 0 || store >= 0 || x->imm64 || x->imm) return false;
                load = i;
                load_width = x->op == OP_LOAD_BYTE ? 1 : x->op == OP_LOAD_16 ? 2 : x->op == OP_LOAD_32 ? 4 : 8;
                break;
            case OP_MOV_IMM: case OP_MOV_REG: case OP_MOV_GLOBAL: case OP_ADD: case OP_SHL:
            case OP_SEXT8: case OP_SEXT16: case OP_SEXT32: case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
            case OP_LABEL:
                break;
            default: return false;
        }
    }
    if (store < 0 || !idiom_step(c, p, store) || !idiom_check_live(c, p)) return false;
    Instr *s = ir_get(c, store);
    p->dest_base_def = idiom_base(c, p->H, store, s->temp_src2, p->counter_temp, p->elem_size);
    if (p->dest_base_def < 0) return false;
    ZeroCCGlobalVar *dst = idiom_array(c, p->dest_base_def, p->elem_size);
    /* Skip small loops and do not widen the known address footprint. */
    uint64_t bytes = (uint64_t)p->bound_const * p->elem_size;
    if (bytes < IDIOM_MIN_BYTES || bytes > dst->size) return false;
    unsigned chunk = idiom_chunk_bytes(c);
    if (chunk && (p->elem_size != 1 || bytes % chunk)) return false;
    if (!idiom_byte_alignment(c, dst)) return false;
    if (dst->type.is_const || dst->type.base->is_const) return false;
    if (load >= 0) {
        Instr *l = ir_get(c, load);
        int use = store;
        uint32_t t = s->temp_src1;
        for (;;) {
            int d = idiom_find_def(c, p->bh_end + 1, use - 1, t);
            if (d == load) break;
            if (d < load) return false;
            Instr *x = ir_get(c, d);
            if (x->op != OP_MOV_REG && x->op != OP_SEXT32 && x->op != OP_ZEXT32 &&
                !(load_width <= 2 && (x->op == OP_SEXT16 || x->op == OP_ZEXT16)) &&
                !(load_width == 1 && (x->op == OP_SEXT8 || x->op == OP_ZEXT8))) return false;
            if (load_width == 8 && x->op != OP_MOV_REG) return false;
            use = d;
            t = x->temp_src1;
        }
        if (load_width != p->elem_size) return false;
        p->src_base_def = idiom_base(c, p->H, load, l->temp_src1, p->counter_temp, p->elem_size);
        if (p->src_base_def < 0) return false;
        ZeroCCGlobalVar *src = idiom_array(c, p->src_base_def, p->elem_size);
        if (!src || src == dst || bytes > src->size || !idiom_byte_alignment(c, src)) return false;
        p->kind = IDIOM_MEMCPY;
        return true;
    }
    if (!idiom_const(c, p->H, store, s->temp_src1, &p->val_const) ||
        (p->elem_size != 1 && p->val_const != 0)) return false;
    p->kind = IDIOM_MEMSET;
    return true;
}

/* Reuse the fixed-register inline asm path so both emitters and the
 * allocator see the same read/write registers and full memory barrier. */
static void idiom_fixed_arg(ZeroCCCompiler *c, IRArena *ir, int temp, int reg,
                            bool writes, int width) {
    size_t slot = c->asm_st.operand_count++;
    c->asm_st.operand_temps[slot] = temp;
    c->asm_st.fixed_regs[slot] = reg;
    ir_arena_emit(ir, (Instr){.op = OP_ASM_ARG, .temp_dest = TEMP_NONE,
        .temp_src1 = temp, .temp_src2 = TEMP_NONE, .imm = -1, .imm64 = reg,
        .cond = writes ? ZC_ASM_OP_INOUT_R : ZC_ASM_OP_IN_R, .width = width,
        .flags_out = 0xFF, .flags_in = 0xFF});
}

static void idiom_imm(IRArena *ir, int temp, int64_t n) {
    ir_arena_emit(ir, (Instr){.op = OP_MOV_IMM, .temp_dest = temp,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm = (int16_t)n,
        .imm64 = n, .flags_out = 0xFF, .flags_in = 0xFF});
}

static uint32_t idiom_rv64_address(ZeroCCCompiler *c, IRArena *ir, int def, uint32_t index) {
    Instr base = *ir_get(c, def);
    base.temp_dest = zc_alloc_temp(c);
    zc_temp_tag_set(c, base.temp_dest, ZC_TAG_PTR);
    ir_arena_emit(ir, base);
    uint32_t addr = zc_alloc_temp(c);
    zc_temp_tag_set(c, addr, ZC_TAG_PTR);
    ir_arena_emit(ir, (Instr){.op = OP_ADD, .temp_dest = addr, .temp_src1 = base.temp_dest,
        .temp_src2 = index, .flags_in = 0xff, .flags_out = 0xff});
    return addr;
}

/* Keep the proven signed counter and exit; each iteration handles eight
 * aligned bytes via existing IR shared by the raw and text backends. */
static bool idiom_apply_rv64(ZeroCCCompiler *c, const IdiomPlan *p) {
    size_t count = ir_get_count(c);
    IRArena ir;
    ir_arena_init(&ir, count + 12);
    for (int i = 0; i <= p->bh_end; ++i) ir_arena_emit(&ir, *ir_get(c, i));
    uint32_t index = zc_alloc_temp(c), value = zc_alloc_temp(c);
    zc_temp_tag_set(c, index, ZC_TAG_INT(ZC_TAGW_8));
    zc_temp_tag_set(c, value, ZC_TAG_INT(ZC_TAGW_8));
    ir_arena_emit(&ir, (Instr){.op = OP_SEXT32, .temp_dest = index,
        .temp_src1 = p->counter_temp, .temp_src2 = TEMP_NONE, .flags_in = 0xff, .flags_out = 0xff});
    uint32_t dst = idiom_rv64_address(c, &ir, p->dest_base_def, index);
    if (p->kind == IDIOM_MEMCPY) {
        uint32_t src = idiom_rv64_address(c, &ir, p->src_base_def, index);
        ir_arena_emit(&ir, (Instr){.op = OP_DEREF, .temp_dest = value, .temp_src1 = src,
            .temp_src2 = TEMP_NONE, .flags_in = 0xff, .flags_out = 0xff});
    } else {
        uint64_t splat = (uint8_t)p->val_const * UINT64_C(0x0101010101010101);
        idiom_imm(&ir, value, (int64_t)splat);
    }
    ir_arena_emit(&ir, (Instr){.op = OP_STORE_64, .temp_dest = TEMP_NONE,
        .temp_src1 = value, .temp_src2 = dst, .flags_in = 0xff, .flags_out = 0xff});
    ir_arena_emit(&ir, (Instr){.op = OP_ADD, .temp_dest = p->counter_temp, .temp_src1 = index,
        .temp_src2 = TEMP_NONE, .imm64 = 8, .flags_in = 0xff, .flags_out = 0xff});
    for (size_t i = p->E; i < count; ++i) ir_arena_emit(&ir, *ir_get(c, i));
    ir_arena_free(&c->ir.arena);
    c->ir.arena = ir;
    return true;
}

static bool idiom_apply_plan(ZeroCCCompiler *c, const IdiomPlan *p) {
    if (c->tgt.isa == ISA_RISCV64) return idiom_apply_rv64(c, p);
    if (c->tgt.isa == ISA_AARCH64) {
        size_t count = ir_get_count(c);
        IRArena ir;
        ir_arena_init(&ir, count + 4);
        for (int i = 0; i <= p->H; ++i) ir_arena_emit(&ir, *ir_get(c, i));
        Instr dst = *ir_get(c, p->dest_base_def);
        dst.temp_dest = zc_alloc_temp(c);
        zc_temp_tag_set(c, dst.temp_dest, ZC_TAG_PTR);
        ir_arena_emit(&ir, dst);
        uint32_t src = TEMP_NONE;
        if (p->kind == IDIOM_MEMCPY) {
            Instr base = *ir_get(c, p->src_base_def);
            src = base.temp_dest = zc_alloc_temp(c);
            zc_temp_tag_set(c, src, ZC_TAG_PTR);
            ir_arena_emit(&ir, base);
        }
        ir_arena_emit(&ir, (Instr){.op = OP_AARCH64_LOOP_IDIOM, .temp_dest = TEMP_NONE,
            .temp_src1 = dst.temp_dest, .temp_src2 = src, .imm = (uint8_t)p->val_const,
            .imm64 = p->bound_const, .flags_in = 0xff, .flags_out = 0xff});
        if (p->counter_live) idiom_imm(&ir, p->counter_temp, p->bound_const);
        for (size_t i = p->E + 1; i < count; ++i) ir_arena_emit(&ir, *ir_get(c, i));
        ir_arena_free(&c->ir.arena);
        c->ir.arena = ir;
        c->regalloc.extra_reserved_vec_mask |= 1u << ZC_AARCH64_IDIOM_VEC;
        return true;
    }
    if (c->asm_st.operand_count + 3 > c->asm_st.operand_cap) {
        if (c->asm_st.operand_count) return false;
        int *temps = malloc(16 * sizeof(int)), *regs = malloc(16 * sizeof(int));
        if (!temps || !regs) { free(temps); free(regs); return false; }
        free(c->asm_st.operand_temps);
        free(c->asm_st.fixed_regs);
        c->asm_st.operand_temps = temps;
        c->asm_st.fixed_regs = regs;
        c->asm_st.operand_cap = 16;
    }
    size_t count = ir_get_count(c);
    IRArena ir;
    ir_arena_init(&ir, count + 8);
    for (int i = 0; i <= p->H; ++i) ir_arena_emit(&ir, *ir_get(c, i));
    bool copy = p->kind == IDIOM_MEMCPY;
    int dst = zc_alloc_temp(c), src_or_val = zc_alloc_temp(c), n = zc_alloc_temp(c);
    zc_temp_tag_set(c, dst, ZC_TAG_PTR);
    zc_temp_tag_set(c, src_or_val, copy ? ZC_TAG_PTR : ZC_TAG_INT(ZC_TAGW_4));
    zc_temp_tag_set(c, n, ZC_TAG_INT(ZC_TAGW_8));
    Instr base = *ir_get(c, p->dest_base_def);
    base.temp_dest = dst;
    ir_arena_emit(&ir, base);
    if (copy) {
        base = *ir_get(c, p->src_base_def);
        base.temp_dest = src_or_val;
        ir_arena_emit(&ir, base);
    } else {
        idiom_imm(&ir, src_or_val, (uint8_t)p->val_const);
    }
    idiom_imm(&ir, n, p->bound_const * p->elem_size);
    ir_arena_emit(&ir, (Instr){.op = OP_ASM, .temp_dest = 3,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .cond = 1,
        .imm64 = (int64_t)(intptr_t)(copy ? "cld; rep movsb" : "cld; rep stosb"),
        .flags_out = 0xFF, .flags_in = 0xFF});
    idiom_fixed_arg(c, &ir, dst, 7, true, 64);       /* rdi */
    idiom_fixed_arg(c, &ir, n, 1, true, 64);         /* rcx */
    idiom_fixed_arg(c, &ir, src_or_val, copy ? 6 : 0, copy, copy ? 64 : 32);
    if (p->counter_live) idiom_imm(&ir, p->counter_temp, p->bound_const);
    for (size_t i = p->E + 1; i < count; ++i) ir_arena_emit(&ir, *ir_get(c, i));
    ir_arena_free(&c->ir.arena);
    c->ir.arena = ir;
    return true;
}

static bool idiom_enabled(const ZeroCCCompiler *c) {
    return c && (c->tgt.isa == ISA_X86_64 || idiom_chunk_bytes(c)) &&
           !c->is_win64_abi && !c->lowering.has_setjmp &&
           !c->label_patcher.user_label_count && !c->opts.no_builtin_all && !c->opts.sanitize_address &&
           !c->opts.sanitize_overflow && !c->opts.sanitize_null && !c->opts.sanitize_ptr_overflow &&
           !c->opts.profile_generate;
}

bool opt_loop_idiom_byte_copy_candidate(ZeroCCCompiler *c, const char *src_name,
                                       const char *dst_name, uint64_t bytes) {
    if (!idiom_enabled(c) || bytes < IDIOM_MIN_BYTES || bytes > INT32_MAX) return false;
    unsigned chunk = idiom_chunk_bytes(c);
    if (chunk && bytes % chunk) return false;
    ZeroCCGlobalVar *src = idiom_array_named(c, src_name, 1);
    ZeroCCGlobalVar *dst = idiom_array_named(c, dst_name, 1);
    return src && dst && src != dst && !dst->type.base->is_const && bytes <= src->size &&
           bytes <= dst->size && idiom_byte_alignment(c, src) && idiom_byte_alignment(c, dst) &&
           idiom_unqualified_source(c);
}

bool opt_loop_idiom_byte_fill_candidate(ZeroCCCompiler *c, const char *dst_name, uint64_t bytes) {
    unsigned chunk = c ? idiom_chunk_bytes(c) : 0;
    if (!idiom_enabled(c) || !chunk || bytes < IDIOM_MIN_BYTES ||
        bytes > INT32_MAX || bytes % chunk) return false;
    ZeroCCGlobalVar *dst = idiom_array_named(c, dst_name, 1);
    return dst && !dst->type.base->is_const && bytes <= dst->size &&
           idiom_byte_alignment(c, dst) && idiom_unqualified_source(c);
}

void opt_loop_idiom(ZeroCCCompiler *c) {
    if (!idiom_enabled(c)) return;

    LoopAnalysisState state;
    loop_analysis_init(&state);
    loop_detect(c, &state);

    if (state.loop_count == 0) {
        loop_analysis_free(&state);
        return;
    }

    for (int l = 0; l < state.loop_count; l++) {
        const LoopInfo *loop = &state.loops[l];
        bool nested = false;
        /* The post-loop linear liveness scan is not a proof for outer
         * backedges. Leave nested loops in their original form. */
        for (int o = 0; o < state.loop_count; ++o) {
            const LoopInfo *outer = &state.loops[o];
            if (o != l && outer->header_idx <= loop->header_idx && outer->exit_idx >= loop->exit_idx)
                nested = true;
        }
        if (nested) continue;
        IdiomPlan plan;
        if (idiom_analyze_loop(c, loop, &plan)) {
            if (!idiom_unqualified_source(c)) break;
            if (idiom_apply_plan(c, &plan)) {
                loop_analysis_free(&state);
                return;
            }
        }
    }

    loop_analysis_free(&state);
}
