#ifndef ZERO_CC_X87_EXT80_COMPLEX_H
#define ZERO_CC_X87_EXT80_COMPLEX_H

#include "zero_cc/ir/lowering/x87_ext80_value.h"
#include "zero_cc/ir/lowering/assign/internal.h"

static inline bool zc_ti_is_ext80_complex(const ZeroCCCompiler *c, const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_COMPLEX && zc_ext80_exp_type(c, t->details.array.base);
}

static inline bool zc_zt_is_ext80_complex(const ZeroCCCompiler *c, const ZeroCCType *t) {
    return t && t->is_complex && zc_zt_is_ext80(c, t->base);
}

static inline int zc_ext80_part_addr(ZeroCCCompiler *c, int addr, int offset) {
    int out = zc_alloc_temp(c);
    ir_emit_add(c, out, addr, zc_x87_imm(c, offset));
    return out;
}

static inline int zc_ext80_new_complex(ZeroCCCompiler *c, int *slot) {
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
    *slot = c->loc.stack_frame;
    int obj = zc_alloc_temp(c);
    ir_emit_lea(c, obj, BE(c)->fp_reg, -*slot);
    return obj;
}

static inline int zc_ext80_make_complex(ZeroCCCompiler *c, int real, int imag) {
    int slot;
    int obj = zc_ext80_new_complex(c, &slot);
    zc_ext80_exp_copy(c, obj, real);
    zc_ext80_exp_copy(c, zc_ext80_part_addr(c, obj, 16), imag);
    c->expr.is_float = 0;
    return obj;
}

static inline int zc_ext80_complex_value(ZeroCCCompiler *c, int value, const TypeInfo *ti) {
    if (zc_ti_is_ext80_complex(c, ti)) return value;
    if (ti && ti->kind == TYPE_KIND_COMPLEX) {
        const TypeInfo *elem = ti->details.array.base;
        bool integral = elem && type_is_integer(elem);
        if (!elem || (!integral && !type_is_floating(elem)))
            return zc_ext80_exp_unsupported(c);
        /* Sprint 1430: _Complex _Float128 -> _Complex long double
         * converts each binary128 part to ext80. */
        if (zc_ti_is_quad(c, elem)) {
            int re = zc_ext80_from_quad(c, value);
            int im = zc_ext80_from_quad(c, zc_ext80_part_addr(c, value, 16));
            return zc_ext80_make_complex(c, re, im);
        }
        size_t size = type_size(elem);
        int part[] = {value, zc_ext80_part_addr(c, value, (int)size)};
        int x[2];
        for (int i = 0; i < 2; i++) {
            int scalar;
            if (integral) { /* GNU integer complex: `z = 1 + 2i;` */
                scalar = zc_alloc_temp(c);
                if (size == 1) ir_emit_load_byte(c, scalar, part[i]);
                else if (size == 2) ir_emit_load_16(c, scalar, part[i]);
                else if (size == 4) ir_emit_load_32(c, scalar, part[i]);
                else ir_emit_deref(c, scalar, part[i]);
                lower_extend_narrow(c, scalar, elem);
                c->expr.is_float = 0;
            } else {
                scalar = zc_cx_load_fp_part(c, part[i], size, zc_cx_elem_half_ti(elem));
                c->expr.is_float = 1;
            }
            x[i] = zc_ext80_exp_convert(c, scalar, elem);
        }
        return zc_ext80_make_complex(c, x[0], x[1]);
    }
    int real = zc_ext80_exp_convert(c, value, ti);
    return zc_ext80_make_complex(c, real, zc_emit_f128_const(c, 0, 0));
}

static inline int zc_ext80_complex_operand(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    const TypeInfo *ti = zc_ext80_exp_typeof(c, arena, ref);
    int value = lower_expr(c, arena, ref);
    return zc_ext80_complex_value(c, value, ti);
}

static inline void zc_ext80_store_st0(ZeroCCCompiler *c, int32_t off) {
    ir_emit_store(c, zc_x87_imm(c, 0), BE(c)->fp_reg, off + 8);
    ir_emit_fstp_m80real(c, off);
}

static inline int zc_ext80_complex_from_st(ZeroCCCompiler *c) {
    int slot;
    int obj = zc_ext80_new_complex(c, &slot);
    zc_ext80_store_st0(c, -slot);
    zc_ext80_store_st0(c, -slot + 16);
    c->expr.is_float = 0;
    return obj;
}

static inline void zc_ext80_complex_to_st(ZeroCCCompiler *c, int obj) {
    int addr;
    int32_t re = zc_ext80_stage(c, obj, &addr);
    int32_t im = zc_ext80_stage(c, zc_ext80_part_addr(c, obj, 16), &addr);
    ir_emit_fld_m80real(c, -im);
    ir_emit_fld_m80real(c, -re);
    c->expr.is_float = 0;
}

static inline int zc_ext80_complex_binop(ZeroCCCompiler *c, int a, int b, ZeroCCTokType op) {
    if (op == TK_STAR || op == TK_SLASH || op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN) {
        int slot;
        int out = zc_ext80_new_complex(c, &slot);
        int args[] = {out, a, b, zc_x87_imm(c, op == TK_SLASH || op == TK_DIV_ASSIGN)};
        zc_emit_rt_call_4int(c, "zc_ext80_complex_product", args);
        return out;
    }
    ZcX87BinOp ext_op = op == TK_PLUS || op == TK_ADD_ASSIGN ? ZC_X87_ADD : ZC_X87_SUB;
    int real = zc_ext80_binop(c, a, b, ext_op);
    int imag = zc_ext80_binop(c, zc_ext80_part_addr(c, a, 16), zc_ext80_part_addr(c, b, 16), ext_op);
    return zc_ext80_make_complex(c, real, imag);
}

static inline void zc_ext80_spill_call_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                            bool is_complex, bool ms_abi, int *ms_slot, int *argc,
                                            int *stack_count, uint8_t *stack_pos, int32_t *offsets) {
    int addr;
    int32_t slot;
    if (is_complex) {
        int value = zc_ext80_complex_operand(c, arena, ref);
        addr = zc_ext80_new_complex(c, &slot);
        zc_emit_mem_copy(c, value, addr, 32);
    } else {
        int value = zc_ext80_exp_operand(c, arena, ref);
        slot = zc_ext80_stage(c, value, &addr);
    }
    if (ms_abi) {
        int fixed = (*ms_slot)++;
        if (fixed >= 4 && fixed - 3 > *stack_count) *stack_count = fixed - 3;
        if (*argc < IR_CALL_MAX_ARGS) {
            c->loc.stack_frame += 8;
            ir_emit_store(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
            stack_pos[*argc] = (uint8_t)(fixed < 4 ? 240 + fixed : fixed - 4);
            offsets[(*argc)++] = c->loc.stack_frame;
        }
        return;
    }
    if (*stack_count & 1) (*stack_count)++;
    for (int j = 0; j < (is_complex ? 4 : 2) && *argc < IR_CALL_MAX_ARGS; j++) {
        stack_pos[*argc] = (uint8_t)(*stack_count)++;
        offsets[(*argc)++] = slot - 8 * j;
    }
}

static inline bool zc_ext80_return_abi(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                       const ZeroCCFunction *fn) {
    if (!fn) return false;
    bool is_complex = zc_zt_is_ext80_complex(c, &fn->return_type);
    if (!is_complex && !zc_zt_is_ext80(c, &fn->return_type)) return false;
    int value = is_complex ? zc_ext80_complex_operand(c, arena, ref) : zc_ext80_exp_operand(c, arena, ref);
    if (fn->is_ms_abi) {
        int dst = zc_alloc_temp(c);
        ir_emit_load(c, dst, BE(c)->fp_reg, -fn->sret_stack_offset);
        zc_emit_mem_copy(c, value, dst, is_complex ? 32 : 16);
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -fn->sret_stack_offset);
    } else if (is_complex) {
        zc_ext80_complex_to_st(c, value);
    } else {
        zc_ext80_to_st0(c, value);
    }
    c->expr.is_float = 0;
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

static inline bool zc_ext80_complex_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                                 const char *base, int kind, int *out) {
    if (!c->opts.ext80_long_double || (strcmp(base, "creall") != 0 &&
        strcmp(base, "cimagl") != 0 && strcmp(base, "conjl") != 0)) return false;
    int obj = zc_ext80_complex_operand(c, arena, ref);
    int imag = zc_ext80_part_addr(c, obj, 16);
    if (kind == 1) *out = zc_ext80_make_complex(c, obj, zc_ext80_negate(c, imag));
    else *out = zc_emit_f128_copy(c, kind == 3 ? imag : obj);
    c->expr.is_float = 0;
    return true;
}

static inline bool zc_ext80_complex_lower(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                         ZeroCCASTNode *node, int *result) {
    const TypeInfo *ti = ast_node_get_typeinfo(c, node);
    bool result_cx = zc_ti_is_ext80_complex(c, ti);
    bool result_ext = zc_ext80_exp_type(c, ti);
    if (node->tag == NODE_CALL && result_ext) {
        const ZeroCCASTNode *fn = zero_cc_ast_get(arena, node->left);
        if (fn && fn->tag == NODE_IDENT && fn->s.str &&
            (strcmp(fn->s.str, "__real") == 0 || strcmp(fn->s.str, "__real__") == 0 ||
             strcmp(fn->s.str, "__imag") == 0 || strcmp(fn->s.str, "__imag__") == 0)) {
            int src = zero_cc_lower_lvalue_addr(c, arena, ref);
            *result = src == (int)TEMP_NONE ? zc_ext80_exp_unsupported(c) : zc_emit_f128_copy(c, src);
            c->expr.is_float = 0;
            return true;
        }
    }
    if (node->tag == NODE_BINOP && (node->aux.op == TK_EQ || node->aux.op == TK_NE) &&
        (zc_ti_is_ext80_complex(c, zc_ext80_exp_typeof(c, arena, node->left)) ||
         zc_ti_is_ext80_complex(c, zc_ext80_exp_typeof(c, arena, node->right)))) {
        int a = zc_ext80_complex_operand(c, arena, node->left);
        int b = zc_ext80_complex_operand(c, arena, node->right);
        int left = zc_ext80_compare(c, a, b, node->aux.op);
        int right = zc_ext80_compare(c, zc_ext80_part_addr(c, a, 16), zc_ext80_part_addr(c, b, 16), node->aux.op);
        *result = zc_alloc_temp(c);
        if (node->aux.op == TK_EQ) ir_emit_and(c, *result, left, right);
        else ir_emit_or(c, *result, left, right);
        return true;
    }
    if (node->tag == NODE_UNOP && node->aux.op == TK_BANG &&
        zc_ti_is_ext80_complex(c, zc_ext80_exp_typeof(c, arena, node->left))) {
        const TypeInfo *type = zc_ext80_exp_typeof(c, arena, node->left);
        int value = lower_expr(c, arena, node->left);
        int truth = zc_lower_complex_truth(c, type, value);
        *result = zc_ovf_cmp_set_imm(c, truth, 0, CC_EQ);
        return true;
    }
    /* A cast to a narrower complex type converts each part in cast.c. */
    if (node->tag == NODE_CAST && !result_cx && ti && ti->kind != TYPE_KIND_COMPLEX &&
        zc_ti_is_ext80_complex(c, zc_ext80_exp_typeof(c, arena, node->left))) {
        const TypeInfo *src = zc_ext80_exp_typeof(c, arena, node->left);
        int val = lower_expr(c, arena, node->left);
        if (ti->kind == TYPE_KIND_VOID) *result = val;
        else if (result_ext) *result = zc_emit_f128_copy(c, val);
        else if (ti->kind == TYPE_KIND_BOOL) *result = zc_lower_complex_truth(c, src, val);
        else if (type_is_integer(ti)) *result = zc_ext80_to_int(c, val, type_size(ti), type_is_unsigned(ti));
        else if (zc_ti_is_quad(c, ti)) *result = zc_ext80_as_quad(c, val);
        else if (type_is_floating(ti) && !ti->is_decimal) *result = zc_ext80_to_scalar(c, val, ti->kind == TYPE_KIND_FLOAT);
        else *result = zc_ext80_exp_unsupported(c);
        return true;
    }
    if (!result_cx || node->tag == NODE_CALL || node->tag == NODE_VA_ARG || node->tag == NODE_DECL) return false;
    if (node->tag == NODE_FLOAT && node->ext80_idx && node->ext80_idx <= c->quad_const_count) {
        const uint64_t *bits = c->quad_consts[node->ext80_idx - 1];
        *result = zc_ext80_make_complex(c, zc_emit_f128_const(c, 0, 0), zc_emit_f128_const(c, bits[0], bits[1]));
    } else if (node->tag == NODE_CAST) {
        *result = zc_ext80_complex_operand(c, arena, node->left);
    } else if (node->tag == NODE_IDENT || node->tag == NODE_INDEX || node->tag == NODE_MEMBER ||
               (node->tag == NODE_UNOP && node->aux.op == TK_STAR)) {
        int src = zero_cc_lower_lvalue_addr(c, arena, ref), slot;
        if (src == (int)TEMP_NONE) *result = zc_ext80_exp_unsupported(c);
        else if (ti->modifiers & TYPE_MOD_ATOMIC) *result = zc_atomic_cx_snapshot(c, src, 16);
        else {
            if (zc_ext80_volatile_ti(ti)) {
                int re = zc_ext80_qualified_copy(c, src, true);
                int im = zc_ext80_qualified_copy(c, zc_ext80_part_addr(c, src, 16), true);
                *result = zc_ext80_make_complex(c, re, im);
            } else {
                *result = zc_ext80_new_complex(c, &slot);
                zc_emit_mem_copy(c, src, *result, 32);
            }
        }
    } else if (node->tag == NODE_UNOP && (node->aux.op == TK_PLUS || node->aux.op == TK_MINUS || node->aux.op == TK_TILDE)) {
        int v = zc_ext80_complex_operand(c, arena, node->left);
        if (node->aux.op == TK_PLUS) *result = v;
        else {
            int real = node->aux.op == TK_MINUS ? zc_ext80_negate(c, v) : v;
            int imag = zc_ext80_negate(c, zc_ext80_part_addr(c, v, 16));
            *result = zc_ext80_make_complex(c, real, imag);
        }
    } else if (node->tag == NODE_ASSIGN) {
        ZeroCCASTNode *lhs = zero_cc_ast_get(arena, node->left);
        if (node->aux.op == TK_ASSIGN ? zc_assign_atomic_plain(c, arena, node, lhs, result)
                                     : zc_assign_atomic_compound(c, arena, node, lhs, result)) return true;
        int dst = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (dst == (int)TEMP_NONE) *result = zc_ext80_exp_unsupported(c);
        else {
            int rhs = zc_ext80_complex_operand(c, arena, node->right);
            *result = node->aux.op == TK_ASSIGN ? rhs : zc_ext80_complex_binop(c, dst, rhs, node->aux.op);
            zc_emit_mem_copy(c, *result, dst, 32);
        }
    } else if (node->tag == NODE_BINOP && (node->aux.op == TK_PLUS || node->aux.op == TK_MINUS ||
               node->aux.op == TK_STAR || node->aux.op == TK_SLASH)) {
        int a = zc_ext80_complex_operand(c, arena, node->left);
        int b = zc_ext80_complex_operand(c, arena, node->right);
        *result = zc_ext80_complex_binop(c, a, b, node->aux.op);
    } else if (node->tag == NODE_COMPOUND_LIT && node->left != AST_NULL) {
        *result = zc_ext80_complex_operand(c, arena, node->left);
        ZeroCCSym *sym = lowering_local_sym(c, node, node->s.str);
        if (sym && !sym->is_static_local) zc_emit_mem_copy(c, *result, zc_sym_addr(c, sym, 0), 32);
    } else if (node->tag == NODE_STMT_EXPR) {
        *result = zc_lower_expr_stmt_expr(c, arena, ref, node);
    } else if (node->tag == NODE_COMMA) {
        (void)lower_expr(c, arena, node->left);
        *result = zc_ext80_complex_operand(c, arena, node->right);
    } else if (node->tag == NODE_TERNARY) {
        /* GNU `a ?: b`: the condition is also the first arm, evaluated once. */
        ASTRef then_ref = node->right ? node->right : node->left;
        struct ZcSavedOperand outer = c->expr.saved;
        if (!node->right) c->expr.saved = (struct ZcSavedOperand){.ref = node->left};
        int test = zc_lower_condition_as_int(c, arena, node->left), slot;
        *result = zc_ext80_new_complex(c, &slot);
        uint16_t other = c->ir.next_label++, done = c->ir.next_label++;
        ir_emit_je(c, test, other);
        zc_emit_mem_copy(c, zc_ext80_complex_operand(c, arena, then_ref), *result, 32);
        ir_emit_jmp(c, done);
        ir_emit_label(c, other);
        zc_emit_mem_copy(c, zc_ext80_complex_operand(c, arena, node->aux.alt), *result, 32);
        ir_emit_label(c, done);
        c->expr.saved = outer;
    } else {
        *result = zc_ext80_exp_unsupported(c);
    }
    c->expr.is_float = 0;
    return true;
}

#endif
