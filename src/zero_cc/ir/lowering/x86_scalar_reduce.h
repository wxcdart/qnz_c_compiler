#ifndef ZERO_CC_X86_SCALAR_REDUCE_H
#define ZERO_CC_X86_SCALAR_REDUCE_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

static bool reduce_ident(const ZeroCCASTNode *node, const char *name) {
    return node && node->tag == NODE_IDENT && node->s.str && strcmp(node->s.str, name) == 0;
}

static bool reduce_literal(ZeroCCCompiler *c, ZeroCCASTNode *node, int want) {
    if (!node || node->tag != NODE_INT || node->int_val != want) return false;
    const TypeInfo *ti = ast_node_get_typeinfo(c, node);
    return ti && ti->kind == TYPE_KIND_INT && !(ti->modifiers & TYPE_MOD_UNSIGNED);
}

static bool reduce_index(ZeroCCASTArena *arena, const ZeroCCASTNode *node,
                         const char *ptr, const char *idx) {
    return node && node->tag == NODE_INDEX &&
        reduce_ident(zero_cc_ast_get(arena, node->left), ptr) &&
        reduce_ident(zero_cc_ast_get(arena, node->right), idx);
}

static bool reduce_type(const ZeroCCType *type, ZeroTypeTag tag, size_t size) {
    return type && type->tag == tag && type->size == size && !type->is_volatile && !type->is_atomic;
}

static bool reduce_local(const ZeroCCSym *sym, bool parameter) {
    return sym->is_param == parameter && !sym->is_atomic && !sym->is_volatile &&
        !sym->is_static_local && !sym->addr_taken && !sym->is_vla && !sym->is_vla_struct;
}

static void reduce_compare(ZeroCCCompiler *c, uint32_t a, uint32_t b) {
    ir_emit(c, (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE, .temp_src1 = a, .temp_src2 = b,
                       .flags_out = REG_FLAGS, .flags_in = 0xFF});
}

static ZeroCCASTNode *reduce_single_stmt(ZeroCCASTArena *arena, ASTRef ref) {
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (n && n->tag == NODE_BLOCK) n = zero_cc_ast_get(arena, n->left);
    return n && n->next == AST_NULL ? n : NULL;
}

/* These complete, side-effect-free loop shapes permit one traversal load.
 * On defined input, positive n denotes accessible elements; n <= 0 cannot
 * touch the pointer. The unselected sum candidate may wrap in registers,
 * but that value is discarded and sanitizing builds use ordinary lowering.
 * The byte tally stays in [0, n] and therefore never needs per-step i32
 * canonicalization. The full signed int threshold is preserved. */
static bool x86_lower_scalar_reduce(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef root,
                                    const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 ||
        c->dwarf.enabled || c->lto_mode || c->lowering.inlining.active_depth ||
        c->opts.stack_protector || c->opts.profile_generate || c->opts.profile_use ||
        c->opts.sanitize_overflow || c->opts.sanitize_address || c->opts.sanitize_null ||
        c->opts.sanitize_ptr_overflow || c->opts.sanitize_vla_bound || c->opts.sanitize_bool ||
        fn->is_external || fn->is_prototype || fn->is_inline || fn->is_nested ||
        fn->is_interrupt || fn->is_variadic || fn->noreturn || fn->returns_struct ||
        fn->nl_label_count || fn->param_count != 3 || !fn->param_types || c->loc.count != 5) return false;

    bool byte = reduce_type(&fn->return_type, TYPE_INT32, 4);
    if (!byte && !reduce_type(&fn->return_type, TYPE_INT64, 8)) return false;
    ZeroTypeTag tag = byte ? TYPE_INT32 : TYPE_INT64;
    size_t size = byte ? 4 : 8;
    for (int i = 0; i < 5; ++i) {
        if (!reduce_local(&c->loc.syms[i], i < 3)) return false;
        for (int j = 0; j < i; ++j) {
            if (strcmp(c->loc.syms[i].name, c->loc.syms[j].name) == 0) return false;
        }
    }
    const ZeroCCType *p = &fn->param_types[0];
    if (!reduce_type(p, TYPE_PTR, 8) || !reduce_type(&c->loc.syms[0].type, TYPE_PTR, 8) ||
        !reduce_type(p->base, byte ? TYPE_UINT8 : TYPE_INT64, byte ? 1 : 8) ||
        !reduce_type(c->loc.syms[0].type.base, byte ? TYPE_UINT8 : TYPE_INT64, byte ? 1 : 8) ||
        (byte && p->base->is_plain_char)) return false;
    for (int i = 1; i < 5; ++i) {
        if (!reduce_type(&c->loc.syms[i].type, tag, size) ||
            (i < 3 && !reduce_type(&fn->param_types[i], tag, size))) return false;
    }

    const char *ptr = c->loc.syms[0].name, *len = c->loc.syms[1].name, *key = c->loc.syms[2].name;
    const char *acc = c->loc.syms[3].name, *idx = c->loc.syms[4].name;
    ZeroCCASTNode *body = zero_cc_ast_get(arena, root);
    ZeroCCASTNode *decl = body && body->tag == NODE_BLOCK ? zero_cc_ast_get(arena, body->left) : NULL;
    if (!decl || decl->tag != NODE_DECL || decl->right || !decl->s.str || strcmp(decl->s.str, acc) ||
        !reduce_literal(c, zero_cc_ast_get(arena, decl->left), 0)) return false;
    ZeroCCASTNode *loop = zero_cc_ast_get(arena, decl->next);
    if (!loop || loop->tag != NODE_FOR) return false;
    ZeroCCASTNode *ret = zero_cc_ast_get(arena, loop->next);
    if (!ret || ret->tag != NODE_RETURN || ret->next ||
        !reduce_ident(zero_cc_ast_get(arena, ret->left), acc)) return false;
    ZeroCCASTNode *init = zero_cc_ast_get(arena, loop->left);
    ZeroCCASTNode *test = zero_cc_ast_get(arena, loop->right);
    ZeroCCASTNode *step = zero_cc_ast_get(arena, loop->aux.step);
    if (!init || init->tag != NODE_DECL || init->right || init->next || !init->s.str ||
        strcmp(init->s.str, idx) || !reduce_literal(c, zero_cc_ast_get(arena, init->left), 0) ||
        !test || test->tag != NODE_BINOP || test->aux.op != TK_LT ||
        !reduce_ident(zero_cc_ast_get(arena, test->left), idx) ||
        !reduce_ident(zero_cc_ast_get(arena, test->right), len) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC ||
        !reduce_ident(zero_cc_ast_get(arena, step->left), idx)) return false;
    ZeroCCASTNode *stmt = reduce_single_stmt(arena, loop->aux.alt);
    if (!byte) {
        if (!stmt || stmt->tag != NODE_IF || stmt->aux.alt != AST_NULL) return false;
        ZeroCCASTNode *cmp = zero_cc_ast_get(arena, stmt->left);
        if (!cmp || cmp->tag != NODE_BINOP || cmp->aux.op != TK_GT ||
            !reduce_index(arena, zero_cc_ast_get(arena, cmp->left), ptr, idx) ||
            !reduce_ident(zero_cc_ast_get(arena, cmp->right), key)) return false;
        stmt = reduce_single_stmt(arena, stmt->right);
    }
    ZeroCCASTNode *assign = stmt && stmt->tag == NODE_EXPR_STMT ? zero_cc_ast_get(arena, stmt->left) : NULL;
    if (!assign || assign->tag != NODE_ASSIGN || assign->aux.op != TK_ADD_ASSIGN ||
        !reduce_ident(zero_cc_ast_get(arena, assign->left), acc)) return false;
    ZeroCCASTNode *rhs = zero_cc_ast_get(arena, assign->right);
    if (!rhs || rhs->tag != NODE_BINOP || rhs->aux.op != (byte ? TK_EQ : TK_STAR) ||
        !reduce_index(arena, zero_cc_ast_get(arena, rhs->left), ptr, idx)) return false;
    ZeroCCASTNode *r = zero_cc_ast_get(arena, rhs->right);
    if (byte ? !reduce_ident(r, key) : !reduce_literal(c, r, 2)) return false;

    uint16_t again = c->ir.next_label++, done = c->ir.next_label++;
    int cur = zc_alloc_temp(c), n = zc_alloc_temp(c), k = zc_alloc_temp(c);
    int res = zc_alloc_temp(c), cond = zc_alloc_temp(c), end = zc_alloc_temp(c);
    int elem = zc_alloc_temp(c), t = zc_alloc_temp(c);
    zc_sym_load(c, &c->loc.syms[0], 0, cur);
    zc_sym_load(c, &c->loc.syms[1], 0, n);
    zc_sym_load(c, &c->loc.syms[2], 0, k);
    if (byte) {
        ir_emit_sext(c, n, 4);
        ir_emit_sext(c, k, 4);
    }
    ir_emit_mov_imm(c, res, 0);
    reduce_compare(c, n, res);
    ir_emit_cond_set(c, cond, CC_GT);
    ir_emit_je(c, cond, done);
    if (!byte) {
        int scale = zc_alloc_temp(c);
        ir_emit_mov_imm(c, scale, 3);
        ir_emit_shl(c, n, n, scale);
    }
    ir_emit_add(c, end, cur, n);
    ir_emit_label(c, again);
    ir_emit(c, (Instr){.op = byte ? OP_LOAD_BYTE : OP_DEREF, .temp_dest = elem, .temp_src1 = cur,
                       .temp_src2 = TEMP_NONE, .flags_in = 0xFF, .flags_out = 0xFF});
    if (byte) {
        reduce_compare(c, elem, k);
        ir_emit_cond_set(c, t, CC_EQ);
        ir_emit_add(c, res, res, t);
    } else {
        ir_emit_add(c, t, elem, elem);
        ir_emit_add(c, t, res, t);
        reduce_compare(c, elem, k);
        ir_emit(c, (Instr){.op = OP_X86_CMOV_GT, .temp_dest = res, .temp_src1 = res, .temp_src2 = t,
                           .flags_in = REG_FLAGS, .flags_out = 0xFF});
    }
    int stride = zc_alloc_temp(c);
    ir_emit_mov_imm(c, stride, byte ? 1 : 8);
    ir_emit_add(c, cur, cur, stride);
    reduce_compare(c, cur, end);
    ir_emit_cond_set(c, cond, CC_NE);
    ir_emit_jne(c, cond, again);
    ir_emit_label(c, done);
    ir_emit_mov_reg(c, VREG_0, res);
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

#endif
