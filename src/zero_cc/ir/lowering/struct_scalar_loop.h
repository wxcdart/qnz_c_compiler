#ifndef ZERO_CC_STRUCT_SCALAR_LOOP_H
#define ZERO_CC_STRUCT_SCALAR_LOOP_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/lp64_field_disp.h"
#include "zero_cc/opt/cfg.h"

/* A complete two-parameter leaf. Match the access schedule before doing any
 * lowering: x += y; y ^= x >> 3; if (flags & 1) ++id, all at p[i].
 * Field names and function names are immaterial. Each accepted access is to
 * a distinct, ordinary field of the same record and index. */
static bool struct_loop_ident(const ZeroCCASTNode *n, const char *name) {
    return n && n->tag == NODE_IDENT && n->s.str && !strcmp(n->s.str, name);
}

static bool struct_loop_literal(ZeroCCCompiler *c, ZeroCCASTNode *n, int value) {
    const TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    return n && n->tag == NODE_INT && n->int_val == value && t &&
        t->kind == TYPE_KIND_INT && !type_is_unsigned(t);
}

static bool struct_loop_type(const ZeroCCType *t, ZeroTypeTag tag, size_t size) {
    return t && t->tag == tag && t->size == size && !t->is_volatile && !t->is_atomic;
}

static const ZeroCCASTNode *struct_loop_single(ZeroCCASTArena *a, ASTRef ref) {
    const ZeroCCASTNode *n = zero_cc_ast_get(a, ref);
    if (n && n->tag == NODE_BLOCK && !n->next) n = zero_cc_ast_get(a, n->left);
    return n && !n->next ? n : NULL;
}

static bool struct_loop_local(const ZeroCCSym *s, bool param) {
    return s->is_param == param && !s->is_extern && !s->is_static_local &&
        !s->is_vla && !s->is_vla_struct && !s->is_capture_mirror && !s->addr_taken &&
        !s->is_volatile && !s->is_atomic && !s->type.is_volatile && !s->type.is_atomic;
}

static bool struct_loop_field(const ZeroCCStructMember *m,
                              size_t offset, size_t size) {
    return m->name[0] && m->size == size && m->offset == offset &&
        m->align == size && !m->is_flexible && !m->is_bitfield && !m->is_const &&
        !m->is_volatile && !m->is_atomic && !m->is_vla && !m->sso_be &&
        !m->anon_depth && !m->anon_union_mask;
}

static bool struct_loop_member(ZeroCCCompiler *c, ZeroCCASTArena *a, const ZeroCCASTNode *m,
                               const ZeroCCStructMember *f, const char *p, const char *i,
                               bool is_unsigned) {
    if (!m || m->tag != NODE_MEMBER || !m->member_name || strcmp(m->member_name, f->name) ||
        m->aux.alt != f->offset) return false;
    const ZeroCCASTNode *ix = zero_cc_ast_get(a, m->left);
    if (!ix || ix->tag != NODE_INDEX ||
        !struct_loop_ident(zero_cc_ast_get(a, ix->left), p) ||
        !struct_loop_ident(zero_cc_ast_get(a, ix->right), i)) return false;
    const TypeInfo *t = ast_node_get_typeinfo(c, m);
    return t && t->kind == (f->size == 8 ? TYPE_KIND_LONG : TYPE_KIND_INT) &&
        type_size(t) == f->size &&
        !(t->modifiers & (TYPE_MOD_CONST | TYPE_MOD_VOLATILE | TYPE_MOD_ATOMIC)) &&
        type_is_unsigned(t) == is_unsigned;
}

static const ZeroCCASTNode *struct_loop_assign(ZeroCCASTArena *a, const ZeroCCASTNode *s,
                                               ZeroCCTokType op) {
    const ZeroCCASTNode *n = s && s->tag == NODE_EXPR_STMT ? zero_cc_ast_get(a, s->left) : NULL;
    return n && n->tag == NODE_ASSIGN && n->aux.op == op ? n : NULL;
}

static bool struct_loop_body(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef ref,
                             const ZeroCCStructMember *m, const char *p, const char *i, bool *is_unsigned) {
    const ZeroCCASTNode *body = zero_cc_ast_get(a, ref);
    if (!body || body->tag != NODE_BLOCK || body->next) return false;
    const ZeroCCASTNode *first = zero_cc_ast_get(a, body->left);
    const ZeroCCASTNode *add = struct_loop_assign(a, first, TK_ADD_ASSIGN);
    if (!add) return false;
    const ZeroCCASTNode *lhs = zero_cc_ast_get(a, add->left);
    const TypeInfo *lt = lhs ? ast_node_get_typeinfo(c, lhs) : NULL;
    bool u = lt && type_is_unsigned(lt);
    if (!struct_loop_member(c, a, lhs, &m[0], p, i, u) ||
        !struct_loop_member(c, a, zero_cc_ast_get(a, add->right), &m[1], p, i, u)) return false;
    const ZeroCCASTNode *second = zero_cc_ast_get(a, first->next);
    const ZeroCCASTNode *mix = struct_loop_assign(a, second, TK_XOR_ASSIGN);
    const ZeroCCASTNode *sh = mix ? zero_cc_ast_get(a, mix->right) : NULL;
    if (!mix || !struct_loop_member(c, a, zero_cc_ast_get(a, mix->left), &m[1], p, i, u) ||
        !sh || sh->tag != NODE_BINOP || sh->aux.op != TK_SHR ||
        !struct_loop_member(c, a, zero_cc_ast_get(a, sh->left), &m[0], p, i, u) ||
        !struct_loop_literal(c, zero_cc_ast_get(a, sh->right), 3)) return false;
    const ZeroCCASTNode *branch = zero_cc_ast_get(a, second->next);
    if (!branch || branch->tag != NODE_IF || branch->next || branch->aux.alt != AST_NULL) return false;
    const ZeroCCASTNode *test = zero_cc_ast_get(a, branch->left);
    if (!test || test->tag != NODE_BINOP || test->aux.op != TK_AMP ||
        !struct_loop_member(c, a, zero_cc_ast_get(a, test->left), &m[3], p, i, false) ||
        !struct_loop_literal(c, zero_cc_ast_get(a, test->right), 1)) return false;
    const ZeroCCASTNode *s = struct_loop_single(a, branch->right);
    const ZeroCCASTNode *inc = s && s->tag == NODE_EXPR_STMT ? zero_cc_ast_get(a, s->left) : NULL;
    if (!inc || inc->tag != NODE_UNOP || inc->aux.op != TK_INC ||
        !struct_loop_member(c, a, zero_cc_ast_get(a, inc->left), &m[2], p, i, false)) return false;
    *is_unsigned = u;
    return true;
}

static bool struct_loop_match(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                              const ZeroCCFunction *fn, bool is_ms_fn, bool *is_unsigned) {
    if (!fn || is_ms_fn || c->is_win64_abi || (c->tgt.isa != ISA_X86_64 &&
        c->tgt.isa != ISA_AARCH64 && c->tgt.isa != ISA_RISCV64) ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count != 2 || !fn->param_types ||
        fn->return_type.tag != TYPE_VOID || c->loc.count != 3 || c->lowering.has_frame_address ||
        c->lowering.has_stack_protector || c->lowering.static_local_rt_off || c->lowering.frame_align)
        return false;
    const ZeroCCSym *p = &c->loc.syms[0], *n = &c->loc.syms[1], *i = &c->loc.syms[2];
    if (!struct_loop_local(p, true) || !struct_loop_local(n, true) || !struct_loop_local(i, false) ||
        !strcmp(p->name, n->name) || !strcmp(p->name, i->name) || !strcmp(n->name, i->name) ||
        !struct_loop_type(&p->type, TYPE_PTR, 8) || !struct_loop_type(&fn->param_types[0], TYPE_PTR, 8) ||
        !struct_loop_type(&n->type, TYPE_INT32, 4) || !struct_loop_type(&fn->param_types[1], TYPE_INT32, 4) ||
        !struct_loop_type(&i->type, TYPE_INT32, 4) || i->is_const || i->type.is_const) return false;
    const ZeroCCType *st = p->type.base;
    if (!struct_loop_type(st, TYPE_STRUCT, 24) || st->align != 8 || st->is_const || st->is_vla_struct ||
        !st->members || st->member_count != 4) return false;
    const ZeroCCStructMember *m = st->members;
    if (!struct_loop_field(&m[0], 0, 8) || !struct_loop_field(&m[1], 8, 8) ||
        !struct_loop_field(&m[2], 16, 4) || !struct_loop_field(&m[3], 20, 4)) return false;
    const ZeroCCASTNode *loop = struct_loop_single(a, root);
    if (!loop || loop->tag != NODE_FOR) return false;
    const ZeroCCASTNode *init = zero_cc_ast_get(a, loop->left);
    const ZeroCCASTNode *test = zero_cc_ast_get(a, loop->right);
    const ZeroCCASTNode *step = zero_cc_ast_get(a, loop->aux.step);
    if (!init || init->tag != NODE_DECL || init->next || init->right || !init->s.str ||
        strcmp(init->s.str, i->name) || !struct_loop_literal(c, zero_cc_ast_get(a, init->left), 0) ||
        !test || test->tag != NODE_BINOP || test->aux.op != TK_LT ||
        !struct_loop_ident(zero_cc_ast_get(a, test->left), i->name) ||
        !struct_loop_ident(zero_cc_ast_get(a, test->right), n->name) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC ||
        !struct_loop_ident(zero_cc_ast_get(a, step->left), i->name)) return false;
    return struct_loop_body(c, a, loop->aux.alt, m, p->name, i->name, is_unsigned);
}

/* Only a positive signed count can touch memory. The bound computation is
 * one-past the last touched element, and a positive i32 times 24 fits in i64.
 * The unconditional stores and conditional id store remain in source order. */
static void struct_loop_emit(ZeroCCCompiler *c, bool is_unsigned) {
    const int cur = c->loc.syms[0].promoted_vreg, n = c->loc.syms[1].promoted_vreg;
    int end = zc_alloc_temp(c), span = zc_alloc_temp(c), cond = zc_alloc_temp(c);
    int zero = zc_alloc_temp(c), stride = zc_alloc_temp(c), one = zc_alloc_temp(c), three = zc_alloc_temp(c);
    int offy = zc_alloc_temp(c), offid = zc_alloc_temp(c), offflags = zc_alloc_temp(c);
    int ya = zc_alloc_temp(c), ida = zc_alloc_temp(c), fla = zc_alloc_temp(c);
    int x = zc_alloc_temp(c), y = zc_alloc_temp(c);
    int flags = zc_alloc_temp(c), id = zc_alloc_temp(c);
    uint16_t body = c->ir.next_label++, latch = c->ir.next_label++;
    ir_emit_mov_imm(c, zero, 0);
    ir_emit_cmp(c, n, zero);
    ir_emit_cond_set(c, cond, CC_GT);
    ir_emit_je(c, cond, c->lowering.epilogue_label);
    ir_emit_mov_imm(c, stride, 24);
    ir_emit_mul(c, span, n, stride);
    ir_emit_add(c, end, cur, span);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_mov_imm(c, three, 3);
    ir_emit_mov_imm(c, offy, 8);
    ir_emit_mov_imm(c, offid, 16);
    ir_emit_mov_imm(c, offflags, 20);
    ir_emit_label(c, body);
    ir_emit_add(c, ya, cur, offy);
    ir_emit_deref(c, y, ya);
    ir_emit_deref(c, x, cur);
    ir_emit_add(c, x, x, y);
    ir_emit_store_64(c, x, cur);
    if (is_unsigned) ir_emit_shr(c, x, x, three);
    else ir_emit_sar(c, x, x, three);
    ir_emit_xor(c, y, y, x);
    ir_emit_store_64(c, y, ya);
    ir_emit_add(c, fla, cur, offflags);
    ir_emit_load_32(c, flags, fla);
    ir_emit_and(c, flags, flags, one);
    ir_emit_je(c, flags, latch);
    ir_emit_add(c, ida, cur, offid);
    ir_emit_load_32(c, id, ida);
    ir_emit_add(c, id, id, one);
    ir_emit_store_32(c, id, ida);
    ir_emit_label(c, latch);
    ir_emit_add(c, cur, cur, stride);
    ir_emit_cmp(c, cur, end);
    ir_emit_cond_set(c, cond, CC_NE);
    ir_emit_jne(c, cond, body);
}

/* Only reached after the complete source proof, and after generic IR passes.
 * Fold pure field address arithmetic only if all surviving uses are the
 * expected memory operands in the same block and cannot bypass this def. */
static bool struct_loop_fold_one(ZeroCCCompiler *c, int block, size_t def, size_t end) {
    Instr *add = ir_get(c, def);
    if (add->op != OP_ADD || add->width || add->temp_dest == add->temp_src1 ||
        add->temp_dest == add->temp_src2 || add->temp_src2 == TEMP_NONE) return false;
    size_t constant = SIZE_MAX;
    for (size_t j = 0; j < ir_get_count(c); ++j) {
        const Instr *p = ir_get(c, j);
        if (p->op == OP_DEAD || p->op == OP_NOP || p->temp_dest != add->temp_src2) continue;
        if (constant != SIZE_MAX || p->op != OP_MOV_IMM || j >= def ||
            (p->imm64 != 8 && p->imm64 != 16 && p->imm64 != 20)) return false;
        constant = j;
    }
    if (constant == SIZE_MAX) return false;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    int cb = block;
    while (cb >= 0 && constant < cfg->blocks[cb].start) --cb;
    if (cb < 0 || !cfg_block_dominates(cfg, cb, block)) return false;
    const int off = (int)ir_get(c, constant)->imm64;
    int wanted = cfg_temp_reaching_use_count(c, def, add->temp_dest, NULL, NULL);
    if (wanted < 1 || wanted > 2) return false;
    size_t uses[2];
    int count = 0;
    for (size_t j = def + 1; j < end && count < wanted; ++j) {
        const Instr *p = ir_get(c, j);
        if (p->op == OP_DEAD || p->op == OP_NOP) continue;
        if (p->temp_dest == add->temp_dest || p->temp_dest == add->temp_src1) return false;
        if (p->temp_src1 != add->temp_dest && p->temp_src2 != add->temp_dest) continue;
        bool load = p->temp_src1 == add->temp_dest && p->temp_src2 == TEMP_NONE &&
            p->op == (off == 8 ? OP_DEREF : OP_LOAD_32);
        bool store = p->temp_src2 == add->temp_dest && p->temp_src1 != add->temp_dest &&
            p->op == (off == 8 ? OP_STORE_64 : OP_STORE_32);
        if ((!load && !store) || p->imm || p->imm64) return false;
        uses[count++] = j;
    }
    if (count != wanted) return false;
    for (int j = 0; j < count; ++j) {
        Instr *p = ir_get(c, uses[j]);
        if (p->op == OP_DEREF || p->op == OP_LOAD_32) p->temp_src1 = add->temp_src1;
        else p->temp_src2 = add->temp_src1;
        p->imm = ZC_LP64_FIELD_DISP;
        p->imm64 = off;
    }
    add->op = OP_DEAD;
    if (cfg_temp_reaching_use_count(c, constant, add->temp_src2, NULL, NULL) == 0)
        ir_get(c, constant)->op = OP_DEAD;
    return true;
}

static void struct_loop_fold_offsets(ZeroCCCompiler *c) {
    if (!cfg_build(c) || !cfg_idom(c)) return;
    const ZeroCCCFG *cfg = &c->ir.cfg;
    for (int b = 0; b < cfg->block_count; ++b) {
        const ZeroCCBlock *block = &cfg->blocks[b];
        for (size_t j = block->start; j < block->end; ++j)
            struct_loop_fold_one(c, b, j, block->end);
    }
    cfg_invalidate(c);
}

#endif
