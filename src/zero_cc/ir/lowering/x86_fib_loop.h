#ifndef ZERO_CC_X86_FIB_LOOP_H
#define ZERO_CC_X86_FIB_LOOP_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

static bool fib_param(const ZeroCCASTNode *node, const char *name) {
    return node && node->tag == NODE_IDENT && node->s.str && strcmp(node->s.str, name) == 0;
}

static bool fib_literal(ZeroCCCompiler *c, ZeroCCASTNode *node, int want) {
    if (!node || node->tag != NODE_INT || node->int_val != want) return false;
    const TypeInfo *ti = ast_node_get_typeinfo(c, node);
    return ti && ti->kind == TYPE_KIND_INT && !(ti->modifiers & TYPE_MOD_UNSIGNED);
}

static bool fib_edge(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                     const ZeroCCFunction *fn, int step) {
    ZeroCCASTNode *call = zero_cc_ast_get(arena, ref);
    if (!call || call->tag != NODE_CALL) return false;
    ZeroCCASTNode *name = zero_cc_ast_get(arena, call->left);
    if (!name || name->tag != NODE_IDENT || !name->s.str ||
        zero_cc_resolve_callee(c, name->s.str) != fn) return false;
    ZeroCCASTNode *arg = zero_cc_ast_get(arena, call->right);
    return arg && arg->next == AST_NULL && arg->tag == NODE_BINOP && arg->aux.op == TK_MINUS &&
        fib_param(zero_cc_ast_get(arena, arg->left), fn->param_names[0]) &&
        fib_literal(c, zero_cc_ast_get(arena, arg->right), step);
}

/* Transform only `return n < 2 ? n : self(n-1) + self(n-2)`.
 * On the looping edge n >= 2, so its skipped recursion contributes only
 * nonnegative terms; if the original signed-i64 result is defined, all
 * partial sums fit too. Negative base inputs never enter the loop. */
static bool x86_lower_fib_loop(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef root,
                               const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.disable_fib_loop ||
        c->opts.omit_frame_pointer == 0 || c->dwarf.enabled || c->lto_mode ||
        c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool ||
        fn->is_weak || fn->is_external || fn->is_prototype || fn->is_inline ||
        fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn || fn->returns_struct ||
        fn->nl_label_count || c->loc.count != 1 || fn->param_count != 1 || !fn->param_types ||
        !fn->param_names || !fn->param_names[0] || fn->param_types[0].tag != TYPE_INT32 ||
        fn->param_types[0].size != 4 || fn->param_types[0].is_volatile || fn->param_types[0].is_atomic ||
        fn->return_type.tag != TYPE_INT64 || fn->return_type.size != 8) return false;
    ZeroCCSym *param = &c->loc.syms[0];
    if (!param->is_param || param->addr_taken || param->is_promoted || param->stack_offset <= 0) return false;

    ZeroCCASTNode *body = zero_cc_ast_get(arena, root);
    ZeroCCASTNode *ret = body && body->tag == NODE_BLOCK ? zero_cc_ast_get(arena, body->left) : NULL;
    if (!ret || ret->tag != NODE_RETURN || ret->next != AST_NULL) return false;
    ZeroCCASTNode *tern = zero_cc_ast_get(arena, ret->left);
    if (!tern || tern->tag != NODE_TERNARY) return false;
    ZeroCCASTNode *cond = zero_cc_ast_get(arena, tern->left);
    ZeroCCASTNode *sum = zero_cc_ast_get(arena, tern->aux.alt);
    const char *name = fn->param_names[0];
    if (!cond || cond->tag != NODE_BINOP || cond->aux.op != TK_LT ||
        !fib_param(zero_cc_ast_get(arena, cond->left), name) ||
        !fib_literal(c, zero_cc_ast_get(arena, cond->right), 2) ||
        !fib_param(zero_cc_ast_get(arena, tern->right), name) ||
        !sum || sum->tag != NODE_BINOP || sum->aux.op != TK_PLUS ||
        !fib_edge(c, arena, sum->left, fn, 1) || !fib_edge(c, arena, sum->right, fn, 2)) return false;

    uint16_t loop = c->ir.next_label++, done = c->ir.next_label++;
    int acc = zc_alloc_temp(c), n = zc_alloc_temp(c);
    int arg = zc_alloc_temp(c), term = zc_alloc_temp(c);
    int guard = zc_alloc_temp(c), one = zc_alloc_temp(c), two = zc_alloc_temp(c);
    zc_sym_load(c, param, 0, n);
    ir_emit_sext(c, n, 4);
    ir_emit_mov_imm(c, acc, 0);
    ir_emit_label(c, loop);
    /* Use ordinary two-source IR before the strict gate. Constant
     * operands can fold into x86 immediates after register allocation. */
    ir_emit_mov_imm(c, guard, 2);
    ir_emit(c, (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE, .temp_src1 = n, .temp_src2 = guard,
                       .flags_out = REG_FLAGS, .flags_in = 0xFF});
    /* Use the compiler's ordinary compare/set/test shape so both
     * optimized emitters keep the actual compare ahead of the branch. */
    int slow = zc_alloc_temp(c);
    ir_emit_cond_set(c, slow, CC_GE);
    ir_emit_je(c, slow, done);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_sub(c, arg, n, one);
    ir_emit(c, (Instr){.op = OP_CALL, .temp_dest = 1, .temp_src1 = arg, .temp_src2 = TEMP_NONE,
                       .imm = IR_CALL_ARG01_REG, .imm64 = (int64_t)(intptr_t)zero_cc_fn_emit_symbol(fn)});
    ir_emit_mov_reg(c, term, VREG_0);
    ir_emit_add(c, acc, acc, term);
    ir_emit_mov_imm(c, two, 2);
    ir_emit_sub(c, n, n, two);
    ir_emit_jmp(c, loop);
    ir_emit_label(c, done);
    ir_emit_add(c, VREG_0, acc, n);
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

#endif
