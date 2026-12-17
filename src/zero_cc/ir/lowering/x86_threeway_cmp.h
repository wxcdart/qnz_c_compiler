#ifndef ZERO_CC_X86_THREEWAY_CMP_H
#define ZERO_CC_X86_THREEWAY_CMP_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

static bool threeway_name(const ZeroCCASTNode *n, const char *name) {
    return n && n->tag == NODE_IDENT && n->s.str && strcmp(n->s.str, name) == 0;
}

static bool threeway_i64(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_LONG && type_size(t) == 8 &&
        !(t->modifiers & (TYPE_MOD_UNSIGNED | TYPE_MOD_VOLATILE | TYPE_MOD_ATOMIC));
}

static bool threeway_read(ZeroCCCompiler *c, ZeroCCASTArena *a, const ZeroCCASTNode *decl,
                          const ZeroCCSym *local, const ZeroCCSym *arg) {
    if (!decl || decl->tag != NODE_DECL || decl->right || !decl->s.str ||
        strcmp(decl->s.str, local->name)) return false;
    ZeroCCASTNode *read = zero_cc_ast_get(a, decl->left);
    if (!read || read->tag != NODE_UNOP || read->aux.op != TK_STAR ||
        !threeway_i64(ast_node_get_typeinfo(c, read))) return false;
    ZeroCCASTNode *p = zero_cc_ast_get(a, read->left);
    const TypeInfo *pt = p ? ast_node_get_typeinfo(c, p) : NULL;
    if (!pt || pt->kind != TYPE_KIND_POINTER || !threeway_i64(pt->details.pointer.base)) return false;
    if (p->tag == NODE_CAST) p = zero_cc_ast_get(a, p->left);
    return threeway_name(p, arg->name);
}

static bool threeway_minus_one(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef ref) {
    ZeroCCASTNode *n = zero_cc_ast_get(a, ref);
    const TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    if (!t || t->kind != TYPE_KIND_INT || (t->modifiers & TYPE_MOD_UNSIGNED)) return false;
    if (n->tag == NODE_INT) return n->int_val == -1;
    if (n->tag != NODE_UNOP || n->aux.op != TK_MINUS) return false;
    ZeroCCASTNode *v = zero_cc_ast_get(a, n->left);
    const TypeInfo *vt = v ? ast_node_get_typeinfo(c, v) : NULL;
    return v && v->tag == NODE_INT && v->int_val == 1 && vt && vt->kind == TYPE_KIND_INT &&
        !(vt->modifiers & TYPE_MOD_UNSIGNED);
}

static bool threeway_rel(ZeroCCASTArena *a, ASTRef ref, ZeroCCTokType op,
                         const char *x, const char *y) {
    const ZeroCCASTNode *n = zero_cc_ast_get(a, ref);
    return n && n->tag == NODE_BINOP && n->aux.op == op &&
        threeway_name(zero_cc_ast_get(a, n->left), x) && threeway_name(zero_cc_ast_get(a, n->right), y);
}

static bool threeway_entry(ZeroCCCompiler *c, const ZeroCCFunction *fn, bool is_ms_fn) {
    const ISACallingConvention *conv = BE(c) ? BE(c)->conv : NULL;
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count != 2 || !fn->param_types ||
        c->loc.count != 4 || fn->return_type.tag != TYPE_INT32 || fn->return_type.size != 4 ||
        c->lowering.has_frame_address || c->lowering.frame_align || !conv ||
        conv->int_arg_reg_count < 2 || conv->int_arg_regs[0] != 7 || conv->int_arg_regs[1] != 6 ||
        ir_get_count(c) != 3) return false;

    for (int j = 0; j < 4; ++j) {
        const ZeroCCSym *s = &c->loc.syms[j];
        if (s->is_param != (j < 2) || !s->name || s->is_extern || s->is_volatile || s->is_atomic ||
            s->type.is_volatile || s->type.is_atomic || s->is_static_local || s->addr_taken ||
            s->is_vla || s->is_vla_struct || s->type.tag != (j < 2 ? TYPE_PTR : TYPE_INT64) ||
            s->type.size != 8) return false;
        for (int k = 0; k < j; ++k) if (!strcmp(s->name, c->loc.syms[k].name)) return false;
        if (j < 2) {
            const Instr *save = ir_get(c, j);
            const ZeroCCType *p = &fn->param_types[j];
            if (p->tag != TYPE_PTR || p->size != 8 || p->is_volatile || p->is_atomic ||
                save->op != OP_PARAM_SAVE_INT || save->imm != j || save->imm64 != s->stack_offset)
                return false;
        }
    }
    const Instr *entry = ir_get(c, 2);
    return entry->op == OP_LABEL && entry->label_idx == c->lowering.tail_call_entry_label;
}

/* Closed SysV callback: exactly two private signed-64 declarations, each
 * reading its respective ordinary pointer argument, then x<y ? -1 : x>y.
 * The two reads remain in declaration order; the only uses of the parameter
 * slots would have been those reads. No arithmetic on the compared values. */
static bool x86_lower_threeway_cmp(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                                   const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!threeway_entry(c, fn, is_ms_fn)) return false;
    const ZeroCCSym *x = &c->loc.syms[2], *y = &c->loc.syms[3];
    const ZeroCCASTNode *block = zero_cc_ast_get(a, root);
    const ZeroCCASTNode *first = block && block->tag == NODE_BLOCK ? zero_cc_ast_get(a, block->left) : NULL;
    if (!threeway_read(c, a, first, x, &c->loc.syms[0])) return false;
    const ZeroCCASTNode *second = zero_cc_ast_get(a, first->next);
    if (!threeway_read(c, a, second, y, &c->loc.syms[1])) return false;
    const ZeroCCASTNode *ret = zero_cc_ast_get(a, second->next);
    const ZeroCCASTNode *tern = ret && ret->tag == NODE_RETURN && !ret->next ? zero_cc_ast_get(a, ret->left) : NULL;
    if (!tern || tern->tag != NODE_TERNARY ||
        !threeway_rel(a, tern->left, TK_LT, x->name, y->name) ||
        !threeway_rel(a, tern->aux.alt, TK_GT, x->name, y->name) ||
        !threeway_minus_one(c, a, tern->right)) return false;

    /* The proven leaf uses only caller-saved registers. CMP y,x means SETL
     * yields x>y, while CMOVG selects -1 on x<y, from the same flags. */
    ir_get(c, 0)->op = OP_NOP;
    ir_get(c, 1)->op = OP_NOP;
    ir_emit_deref(c, VREG_2, VREG_7);
    ir_emit_deref(c, VREG_0, VREG_6);
    uint32_t negative = zc_alloc_temp(c);
    ir_emit_mov_imm(c, negative, -1);
    ir_emit_cmp(c, VREG_0, VREG_2);
    ir_emit_cond_set(c, VREG_0, CC_LT);
    ir_emit(c, (Instr){.op = OP_X86_CMOV_GT, .temp_dest = VREG_0,
                       .temp_src1 = VREG_0, .temp_src2 = negative,
                       .flags_in = REG_FLAGS, .flags_out = 0xFF});
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

#endif
