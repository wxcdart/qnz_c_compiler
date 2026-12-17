#ifndef ZERO_CC_X86_FIB_LOOP_H
#define ZERO_CC_X86_FIB_LOOP_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/x86_fib_stage.h"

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
static bool x86_fib_match(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef root,
                               const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.disable_fib_loop ||
        c->opts.omit_frame_pointer == 0 || c->dwarf.enabled || c->lto_mode ||
        c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || c->lowering.has_stack_protector ||
        c->lowering.has_frame_address || fn->is_ms_abi ||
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

    return true;
}

static void x86_fib_compare(ZeroCCCompiler *c, int n, int condition, uint16_t dest) {
    int bound = zc_alloc_temp(c), test = zc_alloc_temp(c);
    ir_emit_mov_imm(c, bound, 2);
    ir_emit_cmp(c, n, bound);
    ir_emit_cond_set(c, test, condition);
    ir_emit_jne(c, test, dest);
}

static void x86_fib_emit(ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    uint16_t loop = c->ir.next_label++, done = c->ir.next_label++;
    int acc = zc_alloc_temp(c), n = c->loc.syms[0].promoted_vreg;
    int arg = zc_alloc_temp(c), one = zc_alloc_temp(c), two = zc_alloc_temp(c);
    ir_emit_mov_imm(c, acc, 0);
    x86_fib_compare(c, n, CC_LT, done);
    ir_emit_label(c, loop);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_sub(c, arg, n, one);
    ir_emit(c, (Instr){.op = OP_CALL, .temp_dest = 1, .temp_src1 = arg, .temp_src2 = TEMP_NONE,
                       .imm = IR_CALL_ARG01_REG, .imm64 = (int64_t)(intptr_t)zero_cc_fn_emit_symbol(fn)});
    ir_emit_add(c, acc, acc, VREG_0);
    ir_emit_mov_imm(c, two, 2);
    ir_emit_sub(c, n, n, two);
    x86_fib_compare(c, n, CC_GE, loop);
    ir_emit_label(c, done);
    ir_emit_add(c, VREG_0, acc, n);
    ir_emit_jmp(c, c->lowering.epilogue_label);
}

/* Once the signed, frameless prefix has been selected, only n >= 2 enters
 * the ordinary prologue. Remove its duplicate guard, and take the signed
 * value directly from the untouched SysV argument register. Both changes
 * require the exact entry sequence, with no intervening reads or targets. */
static void x86_fib_finish_entry(ZeroCCCompiler *c) {
    static const Opcode shape[] = {OP_PARAM_LOAD, OP_SEXT32, OP_LABEL,
                                   OP_MOV_IMM, OP_CMP, OP_JCOND, OP_LABEL};
    Instr *x[sizeof(shape) / sizeof(shape[0])];
    size_t next = 0;
    for (size_t i = 0; i < ir_get_count(c) && next < sizeof(shape) / sizeof(shape[0]); ++i) {
        Instr *p = ir_get(c, i);
        if (p->op == OP_NOP || p->op == OP_DEAD) continue;
        if (p->op != shape[next]) return;
        x[next++] = p;
    }
    if (next != sizeof(shape) / sizeof(shape[0])) return;
    Instr *arg = x[0], *sx = x[1], *zero = x[3], *cmp = x[4], *j = x[5];
    const uint32_t n = arg->temp_dest;
    if (arg->cond || arg->imm || sx->temp_src1 != n || sx->temp_dest != n ||
        sx->imm64 || zero->imm64 || zero->temp_dest == n || cmp->temp_src1 != n ||
        cmp->temp_src2 != TEMP_NONE || cmp->imm64 != 2 || j->cond != CC_LT ||
        j->label_idx == x[2]->label_idx || j->label_idx == x[6]->label_idx ||
        x86_fib_counter_gpr(c, n) < 0 || !BE(c)->conv || !BE(c)->conv->int_arg_reg_count ||
        BE(c)->conv->int_arg_regs[0] != 7) return;
    sx->temp_src1 = VREG_7;
    arg->op = cmp->op = j->op = OP_DEAD;
}

/* On each slow iteration n >= 2 on entry, and subtracting two keeps it
 * in [0, INT32_MAX]. The compare and returned residual see the same value
 * after a 32-bit write, including the architectural zero extension. */
static void x86_fib_narrow_counter(ZeroCCCompiler *c, size_t at, uint32_t counter) {
    static const Opcode shape[] = {OP_ADD, OP_SUB, OP_CMP, OP_JCOND};
    Instr *x[sizeof(shape) / sizeof(shape[0])];
    size_t next = 0;
    for (size_t k = at + 1; k < ir_get_count(c) && next < sizeof(shape) / sizeof(shape[0]); ++k) {
        Instr *p = ir_get(c, k);
        if (p->op == OP_NOP || p->op == OP_DEAD) continue;
        if (p->op != shape[next] || p->width) return;
        x[next++] = p;
    }
    if (next != sizeof(shape) / sizeof(shape[0])) return;
    Instr *dec = x[1], *cmp = x[2];
    if (x[0]->temp_src2 != VREG_0 || dec->temp_dest != counter || dec->temp_src1 != counter ||
        dec->temp_src2 != TEMP_NONE || dec->imm64 != 2 || dec->imm ||
        cmp->temp_src1 != counter || cmp->temp_src2 != TEMP_NONE || cmp->imm64 != 2 || cmp->imm ||
        x[3]->cond != CC_GE) return;
    dec->imm = cmp->imm = x[3]->imm = X86_FIB_COUNTER32;
}

/* Retain the ordinary argument in the checked IR. After allocation, fold
 * its sole, adjacent definition into the proven self call's native setup.
 * The call still uses the standard target fixups and the standard frame. */
static void x86_fib_finalize(ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    const char *symbol = zero_cc_fn_emit_symbol(fn);
    Instr *prev = NULL;
    for (size_t k = 0; k < ir_get_count(c); ++k) {
        Instr *call = ir_get(c, k);
        if (call->op == OP_NOP || call->op == OP_DEAD) continue;
        if (call->op == OP_CALL && prev && prev->op == OP_SUB && !prev->width &&
            prev->temp_src2 == TEMP_NONE && prev->imm64 == 1 && !prev->imm &&
            (uint16_t)call->imm == IR_CALL_ARG01_REG && call->temp_dest == 1 && !call->cond && !call->width &&
            !call->alias_group && call->temp_src1 == prev->temp_dest && call->temp_src2 == TEMP_NONE &&
            call->imm64 && !strcmp(symbol, (const char *)(intptr_t)call->imm64) &&
            x86_fib_counter_gpr(c, prev->temp_src1) >= 0) {
            ZeroCCIRTempCounts counts;
            if (!zero_cc_ir_temp_counts(c, &counts)) return;
            uint32_t arg = call->temp_src1;
            bool valid = arg < counts.size && counts.defs[arg] == 1 && counts.uses[arg] == 1;
            zero_cc_ir_temp_counts_free(&counts);
            if (valid) {
                call->temp_src1 = prev->temp_src1;
                call->alias_group = X86_FIB_LEA_ARG;
                prev->op = OP_DEAD;
                x86_fib_narrow_counter(c, k, call->temp_src1);
            }
            return;
        }
        prev = call;
    }
}

#endif
