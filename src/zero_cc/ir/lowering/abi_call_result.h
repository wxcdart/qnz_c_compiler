#ifndef ZERO_CC_LOWERING_ABI_CALL_RESULT_H
#define ZERO_CC_LOWERING_ABI_CALL_RESULT_H

/* A record of 16 bytes or less that x86-64 SysV keeps in memory (x87 members or
 * a misaligned one) is handled by address: a call result and a compound
 * literal of such a type both ask this. */
static inline bool zc_abi_record_in_memory(ZeroCCCompiler *c, const TypeInfo *ti) {
    if (!type_is_struct_or_union(ti) || !ti->details.record.tag ||
        c->tgt.isa != ISA_X86_64 || c->is_win64_abi) return false;
    const ZeroCCType *st = zero_cc_find_struct(c, ti->details.record.tag);
    return zc_abi_struct_x87_return(st) || zc_abi_sysv_unaligned_record(c, st) ||
           (c->opts.ext80_long_double && zc_abi_x87_record_arg(c, st));
}

/* Whether a call expression's callee uses the Microsoft x64 convention. */
static inline bool zc_abi_call_is_ms(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                     ZeroCCASTNode *node) {
    bool is_ms = (c && c->tgt.isa == ISA_X86_64 && c->is_win64_abi);
    ZeroCCASTNode *cal = zero_cc_ast_get(arena, node->left);
    if (cal && cal->tag == NODE_IDENT && cal->s.str) {
        const ZeroCCFunction *cf = zero_cc_find_function(c, cal->s.str);
        if (!cf) cf = zero_cc_find_function_by_symbol(c, cal->s.str);
        if (cf && cf->is_ms_abi) is_ms = true;
    }
    if (!is_ms && cal) {
        TypeInfo *cti = ast_node_get_typeinfo(c, cal);
        if (cti && cti->kind == TYPE_KIND_POINTER && cti->details.pointer.base &&
            cti->details.pointer.base->kind == TYPE_KIND_FUNCTION) {
            if (cti->details.pointer.base->details.function.is_ms_abi) is_ms = true;
        } else if (cti && cti->kind == TYPE_KIND_FUNCTION) {
            if (cti->details.function.is_ms_abi) is_ms = true;
        }
    }
    return is_ms;
}

/* Sprint 1635: callee signature PCS (0 default, 1 base, 2 VFP). */
static inline int zc_callee_a32_pcs(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                    const ZeroCCSym *sym, const ZeroCCGlobalVar *gv,
                                    ZeroCCASTNode *callee) {
    if (c->tgt.isa != ISA_AARCH32) return 0;
    int pcs = fn ? fn->a32_pcs : 0;
    if (!pcs && sym) pcs = sym->type.fn_a32_pcs ? sym->type.fn_a32_pcs
                         : (sym->type.base ? sym->type.base->fn_a32_pcs : 0);
    if (!pcs && gv) pcs = gv->type.fn_a32_pcs ? gv->type.fn_a32_pcs
                        : (gv->type.base ? gv->type.base->fn_a32_pcs : 0);
    if (!pcs && callee) {
        TypeInfo *cti = ast_node_get_typeinfo(c, callee);
        if (cti && cti->kind == TYPE_KIND_POINTER && cti->details.pointer.base &&
            cti->details.pointer.base->kind == TYPE_KIND_FUNCTION)
            pcs = cti->details.pointer.base->details.function.a32_pcs;
        else if (cti && cti->kind == TYPE_KIND_FUNCTION) pcs = cti->details.function.a32_pcs;
    }
    return pcs;
}

/* Return placement, caller side (Joint 11): does this call's struct or union
 * result reach its consumers as the address of an object, not as a word in a
 * register? zc_record_expr_is_addr asks here so it holds no threshold of its
 * own. `ti` is the call expression's type. Included by
 * zero_cc/ir/lowering/internal.h. */
static inline bool zc_abi_call_result_is_object(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                                ZeroCCASTNode *node, TypeInfo *ti) {
    if (type_is_struct_or_union(ti)) {
        bool is_ms = zc_abi_call_is_ms(c, arena, node);
        if (is_ms) {
            size_t sz = type_size(ti);
            if (sz != 1 && sz != 2 && sz != 4 && sz != 8) return true;
        }
        /* sret (address form) above the target's register-return limit:
         * 16 on 64-bit, 8 on RISC-V ILP32, 4 on AAPCS32. */
        if (type_size(ti) > (size_t)zc_target_ret_struct_max_regs_size(c)) return true;
    }
    /* Sprint 158: a 9-16B struct call with any SSE unit is
     * materialized into a stack object; consumers see its ADDRESS,
     * like the >16B sret form (value travels XMM, not GPR pair). */
    if (type_is_struct_or_union(ti) && zc_sysv_record_units_ti(c, ti).sse) return true;
    /* Sprint 527: struct { long double x; } call returns in ST0 and
     * is materialized into a frame buffer (address form). */
    if (zc_abi_record_in_memory(c, ti)) return true;
    /* Sprint 830: AArch32 HFA call returns in s/d lanes and is
     * materialized into a frame object (address form) at any size,
     * including the 4-byte single-float struct. */
    if (ti && ti->kind == TYPE_KIND_STRUCT && ti->details.record.tag &&
        (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32)) {
        const ZeroCCType *st = zero_cc_find_struct(c, ti->details.record.tag);
        bool cal_variadic = false;
        int cal_pcs = 0;
        ZeroCCASTNode *cal = zero_cc_ast_get(arena, node->left);
        if (cal && cal->tag == NODE_IDENT && cal->s.str) {
            const ZeroCCFunction *cf = zero_cc_find_function(c, cal->s.str);
            if (!cf) cf = zero_cc_find_function_by_symbol(c, cal->s.str);
            if (cf && cf->is_variadic) cal_variadic = true;
            if (cf) cal_pcs = cf->a32_pcs;
        }
        if (cal) {
            TypeInfo *cti = ast_node_get_typeinfo(c, cal);
            if (cti && cti->kind == TYPE_KIND_POINTER && cti->details.pointer.base &&
                cti->details.pointer.base->kind == TYPE_KIND_FUNCTION) {
                if (cti->details.pointer.base->details.function.is_variadic)
                    cal_variadic = true;
                if (!cal_pcs) cal_pcs = cti->details.pointer.base->details.function.a32_pcs;
            } else if (cti && cti->kind == TYPE_KIND_FUNCTION) {
                if (cti->details.function.is_variadic) cal_variadic = true;
                if (!cal_pcs) cal_pcs = cti->details.function.a32_pcs;
            }
        }
        int saved_pcs = c->lowering.a32_pcs;
        if (cal_pcs) c->lowering.a32_pcs = cal_pcs;
        bool hfa_obj = st && ((c->tgt.isa == ISA_RISCV32 && st->size > 4 && zc_rv32_fp_return_type(c, st)) || (!cal_variadic && zc_a32_hfa_return(c, st, NULL, NULL)));
        c->lowering.a32_pcs = saved_pcs;
        if (hfa_obj) return true; /* 830/1022 */
    }
    return false;
}

#endif /* ZERO_CC_LOWERING_ABI_CALL_RESULT_H */
