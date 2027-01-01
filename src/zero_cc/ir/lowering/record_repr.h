#ifndef ZERO_CC_LOWERING_RECORD_REPR_H
#define ZERO_CC_LOWERING_RECORD_REPR_H

/* Aggregate (struct/union) value representation contract for AST lowering
 * (Joint 12 Slice 12.2).
 *
 * Every lowering producer (compound literals, calls, assignments, ternaries,
 * derefs, etc.) and consumer (assign, lvalue, member, compound-lit init, etc.)
 * queries this header instead of re-deriving word/pair/address thresholds
 * locally.
 */

typedef enum {
    ZC_REPR_NONE = 0, /* Not a struct/union expression */
    ZC_REPR_WORD,     /* Single value temp (<= word size, or local slot value load) */
    ZC_REPR_REG_PAIR, /* Two-register aggregate (val_temp + VREG_2): 9-16B int on 64-bit, 5-8B call on RV32 */
    ZC_REPR_ADDR      /* Temp holds the object's address in memory */
} ZcRecordReprKind;

typedef struct {
    ZcRecordReprKind kind;
    size_t bytes;
} ZcRecordRepr;

/* Largest struct/union that fits one value temp: a pointer-sized word.
 * Bigger structs travel as an address (or two-register pair where ABI allows). */
static inline size_t zc_record_word_max(ZeroCCCompiler *c) {
    return zc_target_is_32bit(c) ? 4 : 8;
}

/* A comma or statement expression whose record value does not fit one
 * register yields the address of a copy of that value. */
static inline size_t zc_record_boxed_size(ZeroCCCompiler *c, const ZeroCCASTNode *node) {
    TypeInfo *ti = node ? ast_node_get_typeinfo(c, (ZeroCCASTNode *)node) : NULL;
    if (!type_is_struct_or_union(ti)) return 0;
    size_t size = type_size(ti);
    return size > zc_record_word_max(c) ? size : 0;
}

/* Single representation rule shared by lower_expr_compound_lit() (producer)
 * and zc_record_expr_repr() (consumer). */
static inline ZcRecordRepr zc_record_compound_lit_repr(ZeroCCCompiler *c,
                                                       const TypeInfo *ti,
                                                       size_t size) {
    if (!size && ti) size = type_size(ti);
    if (size > (size_t)zc_target_ret_struct_max_regs_size(c))
        return (ZcRecordRepr){ZC_REPR_ADDR, size};
    if (ti && zc_abi_record_in_memory(c, ti))
        return (ZcRecordRepr){ZC_REPR_ADDR, size};
    if (ti && zc_sysv_record_units_ti(c, ti).sse)
        return (ZcRecordRepr){ZC_REPR_ADDR, size};
    size_t word = zc_record_word_max(c);
    if (size <= word)
        return (ZcRecordRepr){ZC_REPR_WORD, size};
    /* A 5..8 byte literal does not fit one ILP32 register: RV32 returns
     * such records in a0/a1, and a WORD here returned only a0. */
    if (size <= 2 * word && !zc_target_is_32bit(c))
        return (ZcRecordRepr){ZC_REPR_REG_PAIR, size};
    return (ZcRecordRepr){ZC_REPR_ADDR, size};
}

static inline bool zc_record_expr_is_addr_node(ZeroCCCompiler *c,
                                               ZeroCCASTArena *arena,
                                               ZeroCCASTNode *node) {
    if (!node) return false;
    if ((node->tag == NODE_STMT_EXPR || node->tag == NODE_COMMA) &&
        zc_record_boxed_size(c, node))
        return true;
    if (node->tag == NODE_CALL) {
        if (zc_abi_call_result_is_object(c, arena, node,
                                          ast_node_get_typeinfo(c, node)))
            return true;
    } else if (node->tag == NODE_COMPOUND_LIT) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti))
            return zc_record_compound_lit_repr(c, ti, type_size(ti)).kind == ZC_REPR_ADDR;
        if (zc_abi_record_in_memory(c, ti)) return true;
    } else if (node->tag == NODE_UNOP && (node->aux.op == '*' || node->aux.op == TK_STAR)) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        size_t word = zc_record_word_max(c);
        if (type_is_struct_or_union(ti) && type_size(ti) > word) return true;
        ZeroCCASTNode *in = zero_cc_ast_get(arena, node->left);
        if (in && in->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, in->s.str);
            if (sym && sym->type.base &&
                zero_cc_type_is_struct_or_union(sym->type.base) &&
                sym->type.base->size > word)
                return true;
            ZeroCCGlobalVar *gv = find_global_var(c, in->s.str);
            if (gv && gv->type.base &&
                zero_cc_type_is_struct_or_union(gv->type.base) &&
                gv->type.base->size > word)
                return true;
        }
    } else if (node->tag == NODE_INDEX) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
        ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
        if (ln && ln->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, ln->s.str);
            if (sym && sym->type.base &&
                zero_cc_type_is_struct_or_union(sym->type.base))
                return true;
        }
    } else if (node->tag == NODE_IDENT) {
        if (!zero_cc_find_local(c, node->s.str)) {
            ZeroCCGlobalVar *gv = find_global_var(c, node->s.str);
            if (gv && zero_cc_type_is_struct_or_union(&gv->type)) return true;
            ZeroCCFunction *xfn = zero_cc_find_function(c, node->s.str);
            if (xfn && xfn->is_external &&
                zero_cc_type_is_struct_or_union(&xfn->return_type))
                return true;
        }
    } else if (node->tag == NODE_MEMBER) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
    } else if (node->tag == NODE_ASSIGN) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti) && type_size(ti) > zc_record_word_max(c))
            return true;
    } else if (node->tag == NODE_TERNARY) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
        if (zc_record_expr_is_addr_node(c, arena, zero_cc_ast_get(arena, node->right)) ||
            zc_record_expr_is_addr_node(c, arena, zero_cc_ast_get(arena, node->aux.alt)))
            return true;
    } else if (node->tag == NODE_COMMA) {
        return zc_record_expr_is_addr_node(c, arena, zero_cc_ast_get(arena, node->right));
    } else if (node->tag == NODE_VA_ARG) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (c->tgt.isa == ISA_AARCH64 && zc_a64_var_hfa_type(ti).lanes) return true;
        if (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && zc_abi_vector_record_ti(c, ti))
            return true;
        if (type_is_struct_or_union(ti) &&
            (type_size(ti) > 16 || (zc_target_is_32bit(c) && type_size(ti) > 4)))
            return true;
        if (type_is_struct_or_union(ti) && ti->details.record.tag &&
            c->tgt.isa == ISA_X86_64 && !c->is_win64_abi) {
            const ZeroCCType *st = zero_cc_find_struct(c, ti->details.record.tag);
            if (zc_abi_x87_record_arg(c, st)) return true;
        }
    }
    return false;
}

static inline ZcRecordRepr zc_record_expr_repr(ZeroCCCompiler *c,
                                               ZeroCCASTArena *arena,
                                               ASTRef ref) {
    if (ref == AST_NULL) return (ZcRecordRepr){ZC_REPR_NONE, 0};
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node) return (ZcRecordRepr){ZC_REPR_NONE, 0};
    TypeInfo *ti = ast_node_get_typeinfo(c, node);
    size_t size = ti ? type_size(ti) : 0;
    if (zc_record_expr_is_addr_node(c, arena, node))
        return (ZcRecordRepr){ZC_REPR_ADDR, size};
    if (!type_is_struct_or_union(ti))
        return (ZcRecordRepr){ZC_REPR_NONE, 0};
    size_t word = zc_record_word_max(c);
    if ((!zc_target_is_32bit(c) || (c->tgt.isa == ISA_RISCV32 && node->tag == NODE_CALL)) &&
        size > word && size <= 2 * word)
        return (ZcRecordRepr){ZC_REPR_REG_PAIR, size};
    return (ZcRecordRepr){ZC_REPR_WORD, size};
}

static inline bool zc_record_expr_is_addr(ZeroCCCompiler *c,
                                          ZeroCCASTArena *arena,
                                          ASTRef ref) {
    return zc_record_expr_repr(c, arena, ref).kind == ZC_REPR_ADDR;
}

static inline bool zc_record_assign_needs_copy(ZeroCCCompiler *c,
                                               ZeroCCASTArena *arena,
                                               const TypeInfo *dst_ti,
                                               size_t dst_sz,
                                               ASTRef rhs_ref) {
    return type_is_struct_or_union(dst_ti) &&
           (dst_sz > zc_record_word_max(c) || zc_record_expr_is_addr(c, arena, rhs_ref));
}

static inline int zc_record_materialize_addr(ZeroCCCompiler *c,
                                             ZeroCCASTArena *arena,
                                             ASTRef ref,
                                             int val) {
    if (zc_record_expr_is_addr(c, arena, ref)) return val;
    return zc_spill_aggregate_ret_pair(c, val);
}

#endif /* ZERO_CC_LOWERING_RECORD_REPR_H */
