#ifndef ZERO_CC_X86_HASH_MIX_H
#define ZERO_CC_X86_HASH_MIX_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

static bool mix_uint64(const ZeroCCType *t) {
    return t->tag == TYPE_UINT64 && t->size == 8 && !t->is_volatile && !t->is_atomic;
}

static bool mix_ident(const ZeroCCASTNode *n, const char *name) {
    return n && n->tag == NODE_IDENT && n->s.str && strcmp(n->s.str, name) == 0;
}

static ZeroCCASTNode *mix_assign(ZeroCCASTArena *a, const ZeroCCASTNode *s,
                                 ZeroCCTokType op, const char *name) {
    ZeroCCASTNode *n = s && s->tag == NODE_EXPR_STMT ? zero_cc_ast_get(a, s->left) : NULL;
    if (!n || n->tag != NODE_ASSIGN || n->aux.op != op ||
        !mix_ident(zero_cc_ast_get(a, n->left), name)) return NULL;
    return zero_cc_ast_get(a, n->right);
}

static int mix_shift(ZeroCCASTArena *a, const ZeroCCASTNode *n,
                     ZeroCCTokType op, const char *name) {
    if (!n || n->tag != NODE_BINOP || n->aux.op != op ||
        !mix_ident(zero_cc_ast_get(a, n->left), name)) return 0;
    const ZeroCCASTNode *k = zero_cc_ast_get(a, n->right);
    return (k && k->tag == NODE_INT && k->int_val >= 1 && k->int_val <= 63) ? (int)k->int_val : 0;
}

static void mix_compare(ZeroCCCompiler *c, uint32_t a, uint32_t b) {
    ir_emit(c, (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE, .temp_src1 = a, .temp_src2 = b,
                       .flags_out = REG_FLAGS, .flags_in = 0xFF});
}

/* The entire closed loop is register-only: unsigned index increment, mix
 * with the index, multiply by an unsigned constant, rotate once, xor-shift.
 * The two alternatives of the rotate read the same unchanged u64 state.
 * n==0 returns the input state, and for positive n the final i reaches n
 * without wrapping, even for n==UINT64_MAX. */
static bool x86_lower_unsigned_mix(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                                    const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count != 2 || !fn->param_types ||
        c->loc.count != 3 || !mix_uint64(&fn->return_type)) return false;
    for (int j = 0; j < 3; ++j) {
        const ZeroCCSym *s = &c->loc.syms[j];
        if (s->is_param != (j < 2) || !mix_uint64(&s->type) || s->is_volatile || s->is_atomic ||
            s->is_static_local || s->addr_taken || s->is_vla || s->is_vla_struct ||
            (j < 2 && !mix_uint64(&fn->param_types[j]))) return false;
        for (int k = 0; k < j; ++k) {
            if (strcmp(s->name, c->loc.syms[k].name) == 0) return false;
        }
    }
    const char *h = c->loc.syms[0].name, *n = c->loc.syms[1].name, *i = c->loc.syms[2].name;
    ZeroCCASTNode *body = zero_cc_ast_get(a, root);
    ZeroCCASTNode *loop = body && body->tag == NODE_BLOCK ? zero_cc_ast_get(a, body->left) : NULL;
    if (!loop || loop->tag != NODE_FOR) return false;
    ZeroCCASTNode *ret = zero_cc_ast_get(a, loop->next);
    if (!ret || ret->tag != NODE_RETURN || ret->next || !mix_ident(zero_cc_ast_get(a, ret->left), h)) return false;
    ZeroCCASTNode *init = zero_cc_ast_get(a, loop->left);
    ZeroCCASTNode *test = zero_cc_ast_get(a, loop->right);
    ZeroCCASTNode *step = zero_cc_ast_get(a, loop->aux.step);
    if (!init || init->tag != NODE_DECL || init->right || init->next || !init->s.str || strcmp(init->s.str, i) ||
        !test || test->tag != NODE_BINOP || test->aux.op != TK_LT ||
        !mix_ident(zero_cc_ast_get(a, test->left), i) || !mix_ident(zero_cc_ast_get(a, test->right), n) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC || !mix_ident(zero_cc_ast_get(a, step->left), i)) return false;
    const ZeroCCASTNode *zero = zero_cc_ast_get(a, init->left);
    if (!zero || zero->tag != NODE_INT || zero->int_val != 0) return false;
    const ZeroCCASTNode *block = zero_cc_ast_get(a, loop->aux.alt);
    if (!block || block->tag != NODE_BLOCK) return false;
    const ZeroCCASTNode *s = zero_cc_ast_get(a, block->left);
    if (!mix_ident(mix_assign(a, s, TK_XOR_ASSIGN, h), i)) return false;
    s = zero_cc_ast_get(a, s->next);
    ZeroCCASTNode *mul = mix_assign(a, s, TK_MUL_ASSIGN, h);
    if (!mul || mul->tag != NODE_INT) return false;
    const TypeInfo *mul_type = ast_node_get_typeinfo(c, mul);
    if (!mul_type || !type_is_integer(mul_type) || type_size(mul_type) != 8 || !type_is_unsigned(mul_type)) return false;
    s = zero_cc_ast_get(a, s->next);
    const ZeroCCASTNode *rot = mix_assign(a, s, TK_ASSIGN, h);
    if (!rot || rot->tag != NODE_BINOP || rot->aux.op != TK_PIPE) return false;
    int l = mix_shift(a, zero_cc_ast_get(a, rot->left), TK_SHL, h);
    int r = mix_shift(a, zero_cc_ast_get(a, rot->right), TK_SHR, h);
    if (!l || !r || l + r != 64) return false;
    s = zero_cc_ast_get(a, s->next);
    int k = mix_shift(a, mix_assign(a, s, TK_XOR_ASSIGN, h), TK_SHR, h);
    if (!k || s->next) return false;

    uint16_t again = c->ir.next_label++, done = c->ir.next_label++;
    int value = zc_alloc_temp(c), end = zc_alloc_temp(c), idx = zc_alloc_temp(c);
    int factor = zc_alloc_temp(c), cond = zc_alloc_temp(c), acc = zc_alloc_temp(c);
    int shift = zc_alloc_temp(c), one = zc_alloc_temp(c);
    zc_sym_load(c, &c->loc.syms[0], 0, value);
    zc_sym_load(c, &c->loc.syms[1], 0, end);
    ir_emit_mov_imm(c, idx, 0);
    mix_compare(c, end, idx);
    ir_emit_cond_set(c, cond, CC_EQ);
    ir_emit_jne(c, cond, done);
    ir_emit_mov_imm(c, factor, mul->int_val);
    ir_emit_label(c, again);
    ir_emit_xor(c, value, value, idx);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_add(c, idx, idx, one);
    ir_emit_mul(c, value, value, factor);
    ir_emit(c, (Instr){.op = OP_X86_ROL64_IMM, .temp_dest = value, .temp_src1 = value, .temp_src2 = TEMP_NONE,
                       .imm = (int16_t)l, .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit_mov_imm(c, shift, k);
    ir_emit_shr(c, acc, value, shift);
    ir_emit_xor(c, value, value, acc);
    mix_compare(c, idx, end);
    ir_emit_cond_set(c, cond, CC_NE);
    ir_emit_jne(c, cond, again);
    ir_emit_label(c, done);
    ir_emit_mov_reg(c, VREG_0, value);
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

#endif
