#ifndef ZERO_CC_INLINE_CANDIDATE_H
#define ZERO_CC_INLINE_CANDIDATE_H

#include "zero_cc/core/core.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/semantic/expr.h"

static bool zc_inline_plain_int(const ZeroCCType *type) {
    return type->tag == TYPE_INT32 && type->size == 4 && !type->is_const &&
           !type->is_volatile && !type->is_atomic && !type->is_complex;
}

/* This deliberately accepts only ordinary signed-int literals and parameters
 * and a small set of integer operators. No initializer can bind to a caller's
 * local, perform a memory access, or change the count of evaluations. */
static bool zc_inline_int_initializer(SemContext *ctx, ZeroCCASTArena *arena,
                                       ASTRef ref, const ZeroCCFunction *fn,
                                       const char *local_name, unsigned depth) {
    const ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node || depth > 5 || node->next != AST_NULL) return false;
    const TypeInfo *type = expr_node_type(ctx, node);
    if (!type || type->kind != TYPE_KIND_INT || type->modifiers != TYPE_MOD_NONE) return false;
    switch (node->tag) {
    case NODE_INT:
        return node->int_val >= INT32_MIN && node->int_val <= INT32_MAX;
    case NODE_IDENT:
        if (!node->s.str || node->flags || strcmp(node->s.str, local_name) == 0) return false;
        for (size_t i = 0; i < fn->param_count; ++i)
            if (fn->param_names[i] && strcmp(node->s.str, fn->param_names[i]) == 0) return true;
        return false;
    case NODE_BINOP:
        switch (node->aux.op) {
        case TK_PLUS: case TK_MINUS: case TK_STAR: case TK_AMP: case TK_PIPE: case TK_CARET:
            return zc_inline_int_initializer(ctx, arena, node->left, fn, local_name, depth + 1) &&
                   zc_inline_int_initializer(ctx, arena, node->right, fn, local_name, depth + 1);
        default:
            return false;
        }
    default:
        return false;
    }
}

static bool zc_inline_local_return_shape(ZeroCCCompiler *c, SemContext *ctx,
                                         ZeroCCASTArena *arena, ASTRef body,
                                         const ZeroCCFunction *fn, bool fn_static,
                                         bool fn_inline) {
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->lto_mode || c->opts.lto_requested || c->dwarf.enabled || c->opts.profile_generate || c->opts.profile_use ||
        c->opts.stack_protector || c->opts.sanitize_address || c->opts.sanitize_overflow ||
        c->opts.sanitize_report || c->opts.sanitize_null || c->opts.sanitize_vla_bound ||
        c->opts.sanitize_ptr_overflow || c->opts.sanitize_bool || !fn_static || !fn_inline ||
        fn->is_variadic || fn->is_weak || fn->is_nested || fn->is_ms_abi || fn->a32_pcs || fn->is_interrupt ||
        fn->noreturn || !fn->has_prototype || fn->param_count > 3 ||
        (fn->param_count && (!fn->param_names || !fn->param_types)) ||
        !zc_inline_plain_int(&fn->return_type)) return false;
    for (size_t i = 0; i < fn->param_count; ++i)
        if (!zc_inline_plain_int(&fn->param_types[i])) return false;

    const ZeroCCASTNode *block = zero_cc_ast_get(arena, body);
    if (!block || block->tag != NODE_BLOCK || block->next != AST_NULL) return false;
    const ZeroCCASTNode *decl = zero_cc_ast_get(arena, block->left);
    if (!decl || decl->tag != NODE_DECL || decl->flags || decl->cleanup_fn || !decl->s.str ||
        decl->right != AST_NULL || decl->left == AST_NULL || decl->aux.step == 0 ||
        decl->aux.step > c->loc.count) return false;
    const ZeroCCSym *local = &c->loc.syms[decl->aux.step - 1];
    if (strcmp(local->name, decl->s.str) != 0 || local->is_param || local->is_extern ||
        local->is_static_local || local->is_volatile || local->is_atomic || local->is_vla ||
        local->type.is_static || local->type.is_constexpr || !zc_inline_plain_int(&local->type)) return false;

    const ZeroCCASTNode *ret = zero_cc_ast_get(arena, decl->next);
    if (!ret || ret->tag != NODE_RETURN || ret->next != AST_NULL) return false;
    const ZeroCCASTNode *ident = zero_cc_ast_get(arena, ret->left);
    return ident && ident->tag == NODE_IDENT && !ident->flags && ident->s.str &&
           ident->next == AST_NULL &&
           strcmp(ident->s.str, decl->s.str) == 0 &&
           zc_inline_int_initializer(ctx, arena, decl->left, fn, decl->s.str, 0);
}

/* Do not rewrite the parsed body, the emitted out-of-line function, or the
 * separate LTO/IPCP snapshot. Replace just the inliner clone's statement list
 * with its return, using the cloned initializer as the return operand. */
static bool zc_inline_normalize_clone(ZeroCCASTArena *arena, ASTRef root) {
    ZeroCCASTNode *block = zero_cc_ast_get(arena, root);
    ZeroCCASTNode *decl = block ? zero_cc_ast_get(arena, block->left) : NULL;
    ZeroCCASTNode *ret = decl ? zero_cc_ast_get(arena, decl->next) : NULL;
    if (!ret || ret->tag != NODE_RETURN || decl->left == AST_NULL) return false;
    ret->left = decl->left;
    block->left = decl->next;
    return true;
}

static void zc_record_inline_candidate(ZeroCCCompiler *c, SemContext *ctx, ZeroCCASTArena *arena,
                                       ASTRef body, ZeroCCFunction *fn, const ZeroCCType *fn_ret_type,
                                       Arena *perm, bool fn_static, bool fn_inline) {
    /* Record small static/inline (or LTO-visible) function body in translation-unit arena for inlining.
     * Sprint 35 Phase 1 (inline audit) conservative candidate filters - the
     * call-site expander re-lowers the body in the CALLER's context, where the
     * callee's parse-time state is unavailable or collides:
     *  - no float/double params or return (param temps carry no FP class; the
     *    param-substitution path forces expr.is_float=0, so FP params/
     *    returns miscompile at -O2),
     *  - no local declarations in the body (locals are registered at parse
     *    time in the callee's per-function table; at the call site they lower
     *    to TEMP_NONE and corrupt the caller; the narrow local-return form
     *    can instead be normalized in the clone),
     *  - no labels/goto (user labels resolve through a global name-based map;
     *    a same-named caller label would alias the inlined body's target),
     *  - no &param (value params bind to virtual registers with no address).
     *  Real calls from the inlined body, struct params/returns <=8B, multiple
     *  returns, and nested inlining (depth < 2) are verified safe.
     *  Sprint 110: 128-bit scalar params/returns are safe to inline - the
     *  inlined param substitution sets expr.is_128, the arg loop
     *  normalizes 128-bit width, and the inlined return widens + MOV128s
     *  into the target temp. */
    bool uses_va_arg_pack = fn->is_variadic && fn_inline &&
        (zero_cc_ast_has_call(arena, body, "__builtin_va_arg_pack") ||
         zero_cc_ast_has_call(arena, body, "__builtin_va_arg_pack_len"));
    bool ret_is_128_scalar = (fn_ret_type->tag == TYPE_INT128 ||
                              fn_ret_type->tag == TYPE_UINT128);
    if (c->tu_ast_arena && zc_func_binds_locally(c, fn) && (fn_inline || fn_static || c->lto_mode) &&
        (!fn->is_variadic || uses_va_arg_pack) &&
        !fn->returns_struct && (fn->ret_struct_sz <= 8 || ret_is_128_scalar)) {
        ZeroCCASTArena *tu_arena = (ZeroCCASTArena *)c->tu_ast_arena;
        size_t node_count = zero_cc_ast_node_count(arena, body);
        size_t max_nodes = (fn_inline || c->opts.opt_level >= OPT_LEVEL_O3) ? 100 : 60;
        if (c->opts.profile_use && c->opts.pgo_profile && fn->name[0]) {
            uint64_t fn_hits = zc_pgo_get_fn_count(c->opts.pgo_profile, fn->name);
            if (fn_hits == 0 && !fn_inline) {
                max_nodes = 0; /* Cold function: avoid inlining */
            } else if (fn_hits >= 10) {
                max_nodes = 250; /* Hot function: expand inline budget */
            }
        }
        bool inline_ok = (node_count > 0 && node_count <= max_nodes &&
                          !zero_cc_ast_has_call(arena, body, fn->name));
        if (inline_ok) {
            if (fn->param_count > 8)
                inline_ok = false;
            if (fn->returns_struct || fn->return_type.tag == TYPE_STRUCT ||
                fn->return_type.tag == TYPE_UNION || fn->return_type.is_complex ||
                (fn->return_type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&fn->return_type)))
                inline_ok = false;
            for (size_t p = 0; inline_ok && p < fn->param_count; p++) {
                if (fn->param_types[p].tag == TYPE_STRUCT || fn->param_types[p].tag == TYPE_UNION ||
                    fn->param_types[p].tag == TYPE_ARRAY || fn->param_types[p].is_complex ||
                    (fn->param_types[p].tag == TYPE_USER_0 && zero_cc_type_is_vector(&fn->param_types[p])))
                    inline_ok = false;
                /* A VLA row size is saved in the callee's own frame. */
                if (fn->param_types[p].tag == TYPE_PTR && fn->param_types[p].base &&
                    zc_type_chain_has_vla(*fn->param_types[p].base))
                    inline_ok = false;
            }
        }
        bool normalize_local = false;
        if (inline_ok) {
            bool has_local = zero_cc_ast_has_local_decl(arena, body);
            normalize_local = has_local && zc_inline_local_return_shape(c, ctx, arena, body,
                                                                        fn, fn_static, fn_inline);
            if ((has_local && !normalize_local) ||
                zero_cc_ast_has_label_goto(arena, body) ||
                zero_cc_ast_has_asm(arena, body) ||
                /* __builtin_apply_args snapshots the CURRENT
                 * function's parameters - an inlined body would
                 * capture the caller's table (or none) instead of
                 * the callee's, so such functions keep their own
                 * frame and are never inlined. */
                zero_cc_ast_has_call(arena, body, "__builtin_apply_args"))
                inline_ok = false;
        }
        if (inline_ok && fn->param_count > 0) {
            if (zero_cc_ast_addr_of_param(arena, body, fn->param_names, (int)fn->param_count))
                inline_ok = false;
            /* (Sprint 41) A write to a value param (x = / x op=) has no
             * stack slot in the inlined body, so the store is dropped and
             * later reads see the stale argument. Do not inline such fns. */
            if (inline_ok && zero_cc_ast_assigns_to_param(arena, body, fn->param_names, (int)fn->param_count))
                inline_ok = false;
        }
        if (inline_ok) {
            ASTRef cloned_body = zero_cc_ast_clone(arena, body, tu_arena);
            if (cloned_body != AST_NULL &&
                (!normalize_local || zc_inline_normalize_clone(tu_arena, cloned_body))) {
                fn->can_inline = true;
                fn->inline_body = cloned_body;
                fn->ast_arena = tu_arena;
                fn->perm_arena = perm;
                fn->lto_can_cross_inline = !normalize_local;
            }
        }
    }
}

#endif
