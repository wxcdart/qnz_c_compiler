#ifndef ZERO_CC_X86_SCALAR_SCAN_H
#define ZERO_CC_X86_SCALAR_SCAN_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/struct_scalar_loop.h"
#include "zero_cc/ir/lowering/x86_scan_byte.h"

static ZeroCCASTNode *scan_operand(ZeroCCASTArena *a, const ZeroCCASTNode *n,
                                        ZeroCCTokType op, const char *left) {
    if (!n || n->tag != NODE_BINOP || n->aux.op != op ||
        !struct_loop_ident(zero_cc_ast_get(a, n->left), left)) return NULL;
    return zero_cc_ast_get(a, n->right);
}

static bool scan_decl(ZeroCCCompiler *c, ZeroCCASTArena *a, const ZeroCCASTNode *n,
                       const char *name, int val) {
    return n && n->tag == NODE_DECL && !n->right && n->s.str && !strcmp(n->s.str, name) &&
        struct_loop_literal(c, zero_cc_ast_get(a, n->left), val);
}

static bool scan_assign_value(ZeroCCCompiler *c, ZeroCCASTArena *a, const ZeroCCASTNode *stmt,
                               const char *name, int v) {
    const ZeroCCASTNode *n = struct_loop_assign(a, stmt, TK_ASSIGN);
    return n && struct_loop_ident(zero_cc_ast_get(a, n->left), name) &&
        struct_loop_literal(c, zero_cc_ast_get(a, n->right), v);
}

static bool scan_transitions(ZeroCCCompiler *c, ZeroCCASTArena *a, const ZeroCCASTNode *n,
                              const char *word, const char *in, const char *byte, const char *sep) {
    if (!n || n->tag != NODE_IF || n->next ||
        !struct_loop_ident(scan_operand(a, zero_cc_ast_get(a, n->left), TK_EQ, byte), sep) ||
        !scan_assign_value(c, a, struct_loop_single(a, n->right), in, 0)) return false;
    const ZeroCCASTNode *alt = struct_loop_single(a, n->aux.alt);
    const ZeroCCASTNode *neg = alt ? zero_cc_ast_get(a, alt->left) : NULL;
    if (!alt || alt->tag != NODE_IF || alt->aux.alt != AST_NULL || !neg ||
        neg->tag != NODE_UNOP || neg->aux.op != TK_BANG ||
        !struct_loop_ident(zero_cc_ast_get(a, neg->left), in)) return false;
    const ZeroCCASTNode *block = zero_cc_ast_get(a, alt->right);
    const ZeroCCASTNode *set = block && block->tag == NODE_BLOCK ? zero_cc_ast_get(a, block->left) : NULL;
    if (!scan_assign_value(c, a, set, in, 1)) return false;
    const ZeroCCASTNode *inc = zero_cc_ast_get(a, set->next);
    const ZeroCCASTNode *op = inc && !inc->next && inc->tag == NODE_EXPR_STMT ?
        zero_cc_ast_get(a, inc->left) : NULL;
    return op && op->tag == NODE_UNOP && op->aux.op == TK_INC &&
        struct_loop_ident(zero_cc_ast_get(a, op->left), word);
}

static bool scan_body(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef ref, const ZeroCCSym *s,
                      const char *word, const char *hash) {
    const ZeroCCASTNode *block = zero_cc_ast_get(a, ref);
    const ZeroCCASTNode *decl = block && block->tag == NODE_BLOCK ? zero_cc_ast_get(a, block->left) : NULL;
    if (!decl || decl->tag != NODE_DECL || decl->right || !decl->s.str || strcmp(decl->s.str, s[7].name))
        return false;
    const ZeroCCASTNode *load = zero_cc_ast_get(a, decl->left);
    if (!load || load->tag != NODE_INDEX || !struct_loop_ident(zero_cc_ast_get(a, load->left), s[0].name) ||
        !struct_loop_ident(zero_cc_ast_get(a, load->right), s[6].name)) return false;
    const ZeroCCASTNode *line = zero_cc_ast_get(a, decl->next);
    const ZeroCCASTNode *update = struct_loop_assign(a, line, TK_ASSIGN);
    const ZeroCCASTNode *plus = update ? zero_cc_ast_get(a, update->right) : NULL;
    if (!update || !struct_loop_ident(zero_cc_ast_get(a, update->left), hash) ||
        !plus || plus->tag != NODE_BINOP || plus->aux.op != TK_PLUS ||
        !struct_loop_ident(zero_cc_ast_get(a, plus->right), s[7].name) ||
        !struct_loop_literal(c, scan_operand(a, zero_cc_ast_get(a, plus->left), TK_STAR, hash), 33))
        return false;
    return scan_transitions(c, a, zero_cc_ast_get(a, line->next), word, s[5].name, s[7].name, s[2].name);
}

/* Prove the whole closed scanner, not any region that happens to read bytes.
 * All mutable objects are private scalars; memory is only read once per byte.
 * The initial h/w declarations may appear in either order. */
static bool x86_scan_match(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                           const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || fn->is_ms_abi || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count != 3 || !fn->param_types ||
        c->loc.count != 8 || c->lowering.has_frame_address || c->lowering.has_stack_protector ||
        c->lowering.static_local_rt_off || c->lowering.frame_align) return false;
    const ZeroCCSym *s = c->loc.syms;
    for (int i = 0; i < 8; ++i) {
        if (!struct_loop_local(&s[i], i < 3) || (i >= 3 && (s[i].is_const || s[i].type.is_const))) return false;
        for (int j = 0; j < i; ++j) if (!strcmp(s[i].name, s[j].name)) return false;
    }
    if (!struct_loop_type(&s[0].type, TYPE_PTR, 8) || !struct_loop_type(&fn->param_types[0], TYPE_PTR, 8))
        return false;
    ZeroTypeTag byte = s[7].type.tag, word_tag = fn->return_type.tag;
    if ((byte != TYPE_INT8 && byte != TYPE_UINT8) ||
        !struct_loop_type(&s[7].type, byte, 1) || !struct_loop_type(s[0].type.base, byte, 1) ||
        !struct_loop_type(fn->param_types[0].base, byte, 1) ||
        (word_tag != TYPE_INT64 && word_tag != TYPE_UINT64) ||
        !struct_loop_type(&fn->return_type, word_tag, 8) || !struct_loop_type(&s[3].type, word_tag, 8) ||
        !struct_loop_type(&s[4].type, word_tag, 8)) return false;
    for (int i = 1; i < 7; ++i) {
        if (i == 3 || i == 4) continue;
        if (!struct_loop_type(&s[i].type, TYPE_INT32, 4) ||
            (i < 3 && !struct_loop_type(&fn->param_types[i], TYPE_INT32, 4))) return false;
    }
    const ZeroCCASTNode *block = zero_cc_ast_get(a, root);
    const ZeroCCASTNode *first = block && block->tag == NODE_BLOCK ? zero_cc_ast_get(a, block->left) : NULL;
    const ZeroCCASTNode *second = first ? zero_cc_ast_get(a, first->next) : NULL;
    if (!first || !second) return false;
    const bool hash_first = scan_decl(c, a, first, s[3].name, 5381);
    const char *word = s[hash_first ? 4 : 3].name, *hash = s[hash_first ? 3 : 4].name;
    if ((!hash_first && !scan_decl(c, a, first, word, 0)) ||
        !scan_decl(c, a, second, s[4].name, hash_first ? 0 : 5381)) return false;
    const ZeroCCASTNode *state = zero_cc_ast_get(a, second->next);
    if (!scan_decl(c, a, state, s[5].name, 0)) return false;
    const ZeroCCASTNode *loop = zero_cc_ast_get(a, state->next);
    if (!loop || loop->tag != NODE_FOR) return false;
    const ZeroCCASTNode *init = zero_cc_ast_get(a, loop->left), *step = zero_cc_ast_get(a, loop->aux.step);
    if (!scan_decl(c, a, init, s[6].name, 0) || init->next ||
        !struct_loop_ident(scan_operand(a, zero_cc_ast_get(a, loop->right), TK_LT, s[6].name), s[1].name) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC ||
        !struct_loop_ident(zero_cc_ast_get(a, step->left), s[6].name)) return false;
    const ZeroCCASTNode *ret = zero_cc_ast_get(a, loop->next);
    const ZeroCCASTNode *sum = ret && ret->tag == NODE_RETURN && !ret->next ? zero_cc_ast_get(a, ret->left) : NULL;
    return sum && sum->tag == NODE_BINOP && sum->aux.op == TK_PLUS &&
        struct_loop_ident(zero_cc_ast_get(a, sum->right), hash) &&
        struct_loop_literal(c, scan_operand(a, zero_cc_ast_get(a, sum->left), TK_STAR, word), 1000003) &&
        scan_body(c, a, loop->aux.alt, s, word, hash);
}

/* Positive length makes [cursor, end) the exact original access set. Retain
 * the per-byte order, the full signed int separator, and the 64-bit hash
 * bits. On signed-overflow instrumentation the ordinary path stays active. */
static void x86_scan_emit(ZeroCCCompiler *c) {
    int cur = c->loc.syms[0].promoted_vreg, n = c->loc.syms[1].promoted_vreg;
    int sep = c->loc.syms[2].promoted_vreg, end = zc_alloc_temp(c);
    int h = zc_alloc_temp(c), w = zc_alloc_temp(c), in = zc_alloc_temp(c), byte = zc_alloc_temp(c);
    int t = zc_alloc_temp(c), cond = zc_alloc_temp(c), shift = zc_alloc_temp(c);
    uint16_t body = c->ir.next_label++, reset = c->ir.next_label++;
    uint16_t latch = c->ir.next_label++, done = c->ir.next_label++;
    ir_emit_mov_imm(c, w, 0);
    ir_emit_mov_imm(c, h, 5381);
    ir_emit_cmp(c, n, w);
    ir_emit_cond_set(c, cond, CC_LE);
    ir_emit_jne(c, cond, done);
    ir_emit_add(c, end, cur, n);
    ir_emit_mov_imm(c, in, 0);
    ir_emit_label(c, body);
    ir_emit(c, (Instr){.op = OP_LOAD_BYTE, .temp_dest = byte, .temp_src1 = cur, .temp_src2 = TEMP_NONE});
    if (c->loc.syms[7].type.tag == TYPE_INT8) ir_emit_sext(c, byte, 1);
    ir_emit_mov_imm(c, shift, 5);
    ir_emit_shl(c, t, h, shift);
    ir_emit_add(c, h, h, t);
    ir_emit_add(c, h, h, byte);
    ir_emit_cmp(c, byte, sep);
    ir_emit_cond_set(c, cond, CC_EQ);
    ir_emit_jne(c, cond, reset);
    ir_emit_jne(c, in, latch);
    ir_emit_mov_imm(c, in, 1);
    ir_emit_mov_imm(c, t, 1);
    ir_emit_add(c, w, w, t);
    ir_emit_jmp(c, latch);
    ir_emit_label(c, reset);
    ir_emit_mov_imm(c, in, 0);
    ir_emit_label(c, latch);
    ir_emit_mov_imm(c, shift, 1);
    ir_emit_add(c, cur, cur, shift);
    ir_emit_cmp(c, cur, end);
    ir_emit_cond_set(c, cond, CC_NE);
    ir_emit_jne(c, cond, body);
    ir_emit_label(c, done);
    ir_emit_mov_imm(c, t, 1000003);
    ir_emit_mul(c, w, w, t);
    ir_emit_add(c, VREG_0, w, h);
    ir_emit_jmp(c, c->lowering.epilogue_label);
}

static void x86_scan_finalize(ZeroCCCompiler *c) {
    for (size_t i = 1; i < ir_get_count(c); ++i) {
        Instr *load = ir_get(c, i - 1), *extend = ir_get(c, i);
        if (load->op != OP_LOAD_BYTE || load->width || load->imm || load->imm64 ||
            extend->op != OP_SEXT8 || extend->width || extend->imm || extend->imm64 ||
            extend->temp_src1 != load->temp_dest || extend->temp_dest != load->temp_dest) continue;
        load->imm = X86_SCAN_SIGNED_BYTE;
        extend->op = OP_DEAD;
        return;
    }
}

#endif
