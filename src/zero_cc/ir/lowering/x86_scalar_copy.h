#ifndef ZERO_CC_X86_SCALAR_COPY_H
#define ZERO_CC_X86_SCALAR_COPY_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/struct_scalar_loop.h"
#include "zero_cc/isa/x86/x86_64_common.h"

static bool copy_index(ZeroCCASTArena *a, ASTRef ref, const char *base, const char *idx) {
    const ZeroCCASTNode *ix = zero_cc_ast_get(a, ref);
    return ix && ix->tag == NODE_INDEX && struct_loop_ident(zero_cc_ast_get(a, ix->left), base) &&
        struct_loop_ident(zero_cc_ast_get(a, ix->right), idx);
}

/* The entire function is the one forward loop. Neither pointer is advanced
 * outside an iteration, and no alias/disjointness promise is needed. */
static bool x86_copy_match(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                            const ZeroCCFunction *fn, bool is_ms_fn) {
    if (!fn || is_ms_fn || c->is_win64_abi || c->tgt.isa != ISA_X86_64 ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count != 4 || !fn->param_types ||
        fn->return_type.tag != TYPE_VOID || c->loc.count != 5 || c->lowering.has_frame_address ||
        c->lowering.has_stack_protector || c->lowering.static_local_rt_off || c->lowering.frame_align)
        return false;
    const ZeroCCSym *s = c->loc.syms;
    for (int i = 0; i < 5; ++i) {
        if (!struct_loop_local(&s[i], i < 4)) return false;
        for (int j = 0; j < i; ++j) if (!strcmp(s[i].name, s[j].name)) return false;
    }
    if (!struct_loop_type(&s[2].type, TYPE_INT32, 4) ||
        !struct_loop_type(&fn->param_types[2], TYPE_INT32, 4) ||
        !struct_loop_type(&s[4].type, TYPE_INT32, 4) || s[4].is_const || s[4].type.is_const)
        return false;
    const ZeroTypeTag kind = s[3].type.tag;
    if ((kind != TYPE_INT32 && kind != TYPE_UINT32) || !struct_loop_type(&s[3].type, kind, 4) ||
        !struct_loop_type(&fn->param_types[3], kind, 4)) return false;
    for (int i = 0; i < 2; ++i) {
        const ZeroCCType *local = &s[i].type, *arg = &fn->param_types[i];
        if (!struct_loop_type(local, TYPE_PTR, 8) || !struct_loop_type(arg, TYPE_PTR, 8) ||
            !struct_loop_type(local->base, kind, 4) || !struct_loop_type(arg->base, kind, 4) ||
            (!i && (local->base->is_const || arg->base->is_const))) return false;
    }
    const char *d = s[0].name, *p = s[1].name, *n = s[2].name, *k = s[3].name, *i = s[4].name;
    const ZeroCCASTNode *loop = struct_loop_single(a, root);
    if (!loop || loop->tag != NODE_FOR) return false;
    const ZeroCCASTNode *init = zero_cc_ast_get(a, loop->left);
    const ZeroCCASTNode *test = zero_cc_ast_get(a, loop->right);
    const ZeroCCASTNode *step = zero_cc_ast_get(a, loop->aux.step);
    if (!init || init->tag != NODE_DECL || init->next || init->right || !init->s.str ||
        strcmp(init->s.str, i) || !struct_loop_literal(c, zero_cc_ast_get(a, init->left), 0) ||
        !test || test->tag != NODE_BINOP || test->aux.op != TK_LT ||
        !struct_loop_ident(zero_cc_ast_get(a, test->left), i) ||
        !struct_loop_ident(zero_cc_ast_get(a, test->right), n) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC ||
        !struct_loop_ident(zero_cc_ast_get(a, step->left), i)) return false;
    const ZeroCCASTNode *store = struct_loop_assign(a, struct_loop_single(a, loop->aux.alt), TK_ASSIGN);
    if (!store || !copy_index(a, store->left, d, i)) return false;
    const ZeroCCASTNode *plus = zero_cc_ast_get(a, store->right);
    if (!plus || plus->tag != NODE_BINOP || plus->aux.op != TK_PLUS) return false;
    ZeroCCASTNode *one = zero_cc_ast_get(a, plus->right);
    const TypeInfo *ot = one ? ast_node_get_typeinfo(c, one) : NULL;
    if (!one || one->tag != NODE_INT || one->int_val != 1 || !ot || ot->kind != TYPE_KIND_INT)
        return false;
    const ZeroCCASTNode *mul = zero_cc_ast_get(a, plus->left);
    return mul && mul->tag == NODE_BINOP && mul->aux.op == TK_STAR &&
        copy_index(a, mul->left, p, i) && struct_loop_ident(zero_cc_ast_get(a, mul->right), k);
}

/* i is at most INT32_MAX on loop exit, so scaling it in i64 is exact.
 * Only the low 32 bits of the product and sum reach memory. This is
 * equivalent for all defined signed inputs and all unsigned inputs. */
static void x86_copy_emit(ZeroCCCompiler *c) {
    const int d = c->loc.syms[0].promoted_vreg, s = c->loc.syms[1].promoted_vreg;
    const int n = c->loc.syms[2].promoted_vreg, k = c->loc.syms[3].promoted_vreg;
    int i = zc_alloc_temp(c), o = zc_alloc_temp(c), a = zc_alloc_temp(c), v = zc_alloc_temp(c);
    int two = zc_alloc_temp(c), one = zc_alloc_temp(c), cond = zc_alloc_temp(c);
    uint16_t body = c->ir.next_label++;
    ir_emit_mov_imm(c, i, 0);
    ir_emit_cmp(c, n, i);
    ir_emit_cond_set(c, cond, CC_GT);
    ir_emit_je(c, cond, c->lowering.epilogue_label);
    ir_emit_mov_imm(c, two, 2);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_label(c, body);
    ir_emit_shl(c, o, i, two);
    ir_emit_add(c, a, s, o);
    ir_emit_load_32(c, v, a);
    ir_emit_mul(c, v, v, k);
    ir_emit_add(c, v, v, one);
    ir_emit_add(c, a, d, o);
    ir_emit_store_32(c, v, a);
    ir_emit_add(c, i, i, one);
    ir_emit_cmp(c, i, n);
    ir_emit_cond_set(c, cond, CC_LT);
    ir_emit_jne(c, cond, body);
}

static bool copy_tally(const ZeroCCIRTempCounts *c, uint32_t t, size_t defs, size_t uses) {
    return t < c->size && c->defs[t] == defs && c->uses[t] == uses;
}

static int copy_gpr(ZeroCCCompiler *c, uint32_t t) {
    RegAllocator *ra = &c->regalloc;
    if (!zc_temp_is_user(t) || t >= 65536u) return -1;
    const int k = ra->temp_to_interval[t];
    if (k < 0 || (size_t)k >= ra->interval_count) return -1;
    const LiveInterval *iv = &ra->intervals[k];
    return iv->reg_class == REG_CLASS_GPR && !iv->is_spilled &&
        (unsigned)iv->assigned_reg < 16 ? iv->assigned_reg : -1;
}

/* This path is only entered for the complete AST proof above. Late folding
 * checks the optimized stream again, so allocation and verifier see all
 * ordinary operands and a declined fold still emits the same scalar loop. */
static void x86_copy_finalize(ZeroCCCompiler *c) {
    static const Opcode ops[] = {OP_SHL, OP_ADD, OP_LOAD_32, OP_MUL, OP_ADD,
                                 OP_ADD, OP_STORE_32, OP_ADD};
    Instr *x[sizeof(ops) / sizeof(ops[0])];
    size_t n = 0, start = 0;
    for (size_t i = 0; i < ir_get_count(c); ++i) {
        Instr *p = ir_get(c, i);
        if (p->op == OP_DEAD || p->op == OP_NOP) continue;
        if (!n && p->op != OP_SHL) continue;
        if (p->op != ops[n] || p->imm || p->width) return;
        if (!n) start = i;
        x[n++] = p;
        if (n == sizeof(ops) / sizeof(ops[0])) break;
    }
    if (n != sizeof(ops) / sizeof(ops[0])) return;
    Instr *sh = x[0], *src = x[1], *ld = x[2], *mul = x[3], *plus = x[4];
    Instr *dst = x[5], *st = x[6], *inc = x[7];
    const uint32_t idx = sh->temp_src1, off = sh->temp_dest, addr = src->temp_dest;
    const uint32_t v = ld->temp_dest, one = plus->temp_src2;
    if (sh->temp_src2 != TEMP_NONE || sh->imm64 != 2 || src->temp_src2 != off ||
        dst->temp_src2 != off || dst->temp_dest != addr || ld->temp_src1 != addr ||
        st->temp_src2 != addr || st->temp_src1 != v || mul->temp_src1 != v ||
        mul->temp_dest != v || plus->temp_src1 != v || plus->temp_dest != v ||
        inc->temp_src1 != idx || inc->temp_dest != idx || inc->temp_src2 != one ||
        src->imm64 || ld->imm64 || mul->imm64 || plus->imm64 || dst->imm64 || st->imm64 || inc->imm64)
        return;
    int ix = copy_gpr(c, idx), dr = copy_gpr(c, dst->temp_src1), sr = copy_gpr(c, src->temp_src1);
    int vr = copy_gpr(c, v), kr = copy_gpr(c, mul->temp_src2);
    if (ix < 0 || ix == X86_RSP || dr < 0 || sr < 0 || vr < 0 || kr < 0 ||
        ix == dr || ix == sr || ix == vr || dr == vr || sr == vr || vr == kr)
        return;
    Instr *unit = NULL;
    for (size_t i = 0; i < start; ++i) {
        Instr *p = ir_get(c, i);
        if (p->temp_dest == one && p->op == OP_MOV_IMM && p->imm64 == 1) unit = p;
    }
    if (!unit) return;
    ZeroCCIRTempCounts counts;
    if (!zero_cc_ir_temp_counts(c, &counts)) return;
    bool ok = copy_tally(&counts, off, 1, 2) && copy_tally(&counts, addr, 2, 2) &&
        copy_tally(&counts, v, 3, 3) && copy_tally(&counts, one, 1, 2);
    zero_cc_ir_temp_counts_free(&counts);
    if (!ok) return;
    /* ADD and SHL flags have no consumer in this exact sequence; the
     * unchanged comparison after inc sets the flags for the backedge. */
    ld->temp_src1 = src->temp_src1;
    st->temp_src2 = dst->temp_src1;
    ld->imm = st->imm = ix + 1;
    unit->op = sh->op = src->op = dst->op = OP_DEAD;
    plus->temp_src2 = inc->temp_src2 = TEMP_NONE;
    plus->imm64 = inc->imm64 = 1;
    mul->imm = plus->imm = X86_COPY_LOW32;
}

#endif
