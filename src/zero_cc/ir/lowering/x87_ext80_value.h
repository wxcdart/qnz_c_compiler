#ifndef ZERO_CC_X87_EXT80_VALUE_H
#define ZERO_CC_X87_EXT80_VALUE_H

#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/lowering/x87_ext80_int.h"
#include "zero_cc/ir/lowering/x87_ext80_bridge.h"
#include "zero_cc/semantic/diagnostics.h"

/* Local-only address-form lowering. Full conversion and ABI coverage is
 * required before enabling it as the default target representation. */
static inline bool zc_ext80_exp_type(const ZeroCCCompiler *c, const TypeInfo *ti) {
    return c->opts.ext80_long_double && ti && ti->kind == TYPE_KIND_DOUBLE && ti->is_long_double;
}

static inline const TypeInfo *zc_ext80_exp_typeof(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    return node ? ast_node_get_typeinfo(c, node) : NULL;
}

static inline void zc_ext80_exp_copy(ZeroCCCompiler *c, int dst, int src) {
    int bits = zc_alloc_temp(c);
    ir_emit_load128(c, bits, src);
    ir_emit_store128(c, bits, dst);
}

static inline bool zc_ext80_volatile_ti(const TypeInfo *ti) {
    return ti && (ti->modifiers & TYPE_MOD_VOLATILE) != 0;
}

static inline int zc_ext80_qualified_copy(ZeroCCCompiler *c, int src, bool vol) {
    if (!vol) return zc_emit_f128_copy(c, src);
    int t = zc_alloc_temp(c), dst = zc_f128_new_obj(c);
    ir_emit_volatile_load128(c, t, src);
    ir_emit_store128(c, t, dst);
    return dst;
}

static inline int zc_ext80_exp_unsupported(ZeroCCCompiler *c) {
    diag_report_error_at_token(c, "unsupported conversion or operation on x86-64 long double");
    c->expr.is_float = 0;
    return zc_emit_f128_const(c, 0, 0);
}

static inline int zc_ext80_exp_convert(ZeroCCCompiler *c, int value, const TypeInfo *ti) {
    if (zc_ext80_exp_type(c, ti)) return value;
    if (ti && ti->kind == TYPE_KIND_COMPLEX) {
        ti = ti->details.array.base;
        if (zc_ext80_exp_type(c, ti)) return value;
        /* Sprint 1430: _Complex _Float128 -> long double takes the
         * real binary128 part. */
        if (zc_ti_is_quad(c, ti)) return zc_ext80_from_quad(c, value);
        if (ti && type_is_floating(ti) && !zc_ti_is_quad(c, ti)) {
            value = zc_cx_load_fp_part(c, value, type_size(ti), zc_cx_elem_half_ti(ti));
            c->expr.is_float = 1;
        } else return zc_ext80_exp_unsupported(c);
    }
    if (ti && type_is_integer(ti) && !c->expr.is_float)
        return zc_ext80_from_int(c, value, ti);
    if (zc_ti_is_quad(c, ti)) return zc_ext80_from_quad(c, value);
    if (!ti || (!type_is_floating(ti) && !ti->is_half && !ti->is_bf16) || ti->is_decimal)
        return zc_ext80_exp_unsupported(c);
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
    int32_t dst = c->loc.stack_frame, temp = dst - 16;
    ir_emit_fstore(c, value, TEMP_NONE, -temp);
    zc_x87_ld_out(c, -temp, -dst);
    int out = zc_alloc_temp(c);
    ir_emit_lea(c, out, BE(c)->fp_reg, -dst);
    c->expr.is_float = 0;
    return out;
}

static inline int zc_ext80_exp_operand(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    const TypeInfo *ti = zc_ext80_exp_typeof(c, arena, ref);
    int value = lower_expr(c, arena, ref);
    return zc_ext80_exp_convert(c, value, ti);
}

static inline int zc_ext80_exp_to_ti(ZeroCCCompiler *c, int value, const TypeInfo *dst) {
    if (!dst) return zc_ext80_exp_unsupported(c);
    if (zc_ext80_exp_type(c, dst) || dst->kind == TYPE_KIND_VOID) return value;
    if (zc_ti_is_quad(c, dst)) return zc_ext80_as_quad(c, value);
    if (dst->kind == TYPE_KIND_BOOL) return zc_ext80_truth(c, value, false);
    if (dst->is_half || dst->is_bf16)
        return zc_ext80_to_narrow16(c, value, dst->is_bf16);
    if (type_is_integer(dst)) return zc_ext80_to_int(c, value, type_size(dst), type_is_unsigned(dst));
    if (dst->is_decimal) return zc_dec_from_value(c, zc_ext80_to_scalar(c, value, false), NULL, dst->dec_width);
    if (type_is_floating(dst)) return zc_ext80_to_scalar(c, value, dst->kind == TYPE_KIND_FLOAT);
    return zc_ext80_exp_unsupported(c);
}

static inline int zc_ext80_exp_to_zt(ZeroCCCompiler *c, int value, const ZeroCCType *dst) {
    if (zc_zt_is_ext80(c, dst) || dst->tag == TYPE_VOID) return value;
    if (zc_zt_is_quad(c, dst)) return zc_ext80_as_quad(c, value);
    if (dst->tag == TYPE_BOOL) return zc_ext80_truth(c, value, false);
    if (dst->is_half || dst->is_bf16)
        return zc_ext80_to_narrow16(c, value, dst->is_bf16);
    if (zero_cc_type_is_integer(dst))
        return zc_ext80_to_int(c, value, dst->size, zero_cc_type_is_unsigned(dst));
    if (dst->is_decimal) return zc_dec_from_value(c, zc_ext80_to_scalar(c, value, false), NULL, dst->dec_width);
    if (zero_cc_type_is_floating(dst)) return zc_ext80_to_scalar(c, value, dst->tag == TYPE_FLOAT);
    return zc_ext80_exp_unsupported(c);
}

static inline bool zc_ext80_return_small_struct(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                                 ASTRef ref, const ZeroCCFunction *fn) {
    if (!c->opts.ext80_long_double || !fn || fn->is_ms_abi || !zc_abi_struct_x87_return(&fn->return_type))
        return false;
    ZeroCCASTNode *expr = zero_cc_ast_get(arena, ref);
    bool lvalue = expr && (expr->tag == NODE_IDENT || expr->tag == NODE_INDEX ||
                          expr->tag == NODE_MEMBER || (expr->tag == NODE_UNOP && expr->aux.op == TK_STAR));
    int value = lvalue ? zero_cc_lower_lvalue_addr(c, arena, ref) : lower_expr(c, arena, ref);
    zc_ext80_to_st0(c, value);
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

static inline bool zc_ext80_exp_lower(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                     ZeroCCASTNode *node, int *out) {
    const TypeInfo *ti = ast_node_get_typeinfo(c, node);
    bool ext = zc_ext80_exp_type(c, ti);
    if (node->tag == NODE_CAST) {
        const TypeInfo *src = zc_ext80_exp_typeof(c, arena, node->left);
        if (ext) {
            *out = zc_ext80_exp_operand(c, arena, node->left);
            return true;
        }
        if (zc_ext80_exp_type(c, src) && (!ti || ti->kind != TYPE_KIND_COMPLEX)) {
            *out = zc_ext80_exp_to_ti(c, lower_expr(c, arena, node->left), ti);
            return true;
        }

    }
    if (node->tag == NODE_UNOP && node->aux.op == TK_BANG &&
        zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left))) {
        *out = zc_ext80_truth(c, lower_expr(c, arena, node->left), true);
        return true;
    }
    if (!ext && node->tag == NODE_BINOP &&
        (node->aux.op == TK_EQ || node->aux.op == TK_NE || node->aux.op == TK_LT ||
         node->aux.op == TK_LE || node->aux.op == TK_GT || node->aux.op == TK_GE) &&
        (zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left)) ||
         zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->right))) &&
        !zc_ti_is_quad(c, zc_ext80_exp_typeof(c, arena, node->left)) &&
        !zc_ti_is_quad(c, zc_ext80_exp_typeof(c, arena, node->right))) {
        int lhs = zc_ext80_exp_operand(c, arena, node->left);
        int rhs = zc_ext80_exp_operand(c, arena, node->right);
        *out = zc_ext80_compare(c, lhs, rhs, node->aux.op);
        return true;
    }
    if (!ext || node->tag == NODE_CALL || node->tag == NODE_VA_ARG || node->tag == NODE_DECL) return false;
    c->expr.is_float = 0;
    if (node->tag == NODE_FLOAT && node->ext80_idx > 0 && node->ext80_idx <= c->quad_const_count) {
        const uint64_t *bits = c->quad_consts[node->ext80_idx - 1];
        *out = zc_emit_f128_const(c, bits[0], bits[1]);
    } else if (node->tag == NODE_IDENT || node->tag == NODE_INDEX || node->tag == NODE_MEMBER ||
               (node->tag == NODE_UNOP && node->aux.op == TK_STAR)) {
        int src = zero_cc_lower_lvalue_addr(c, arena, ref);
        *out = src == (int)TEMP_NONE ? zc_ext80_exp_unsupported(c) : zc_ext80_qualified_copy(c, src, zc_ext80_volatile_ti(ti));
    } else if (node->tag == NODE_UNOP && (node->aux.op == TK_PLUS || node->aux.op == TK_MINUS)) {
        int value = zc_ext80_exp_operand(c, arena, node->left);
        *out = node->aux.op == TK_MINUS ? zc_ext80_negate(c, value) : value;
    } else if (node->tag == NODE_UNOP && (node->aux.op == TK_INC || node->aux.op == TK_DEC)) {
        int dst = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (dst == (int)TEMP_NONE) *out = zc_ext80_exp_unsupported(c);
        else {
            int old = zc_ext80_qualified_copy(c, dst, zc_ext80_volatile_ti(zc_ext80_exp_typeof(c, arena, node->left)));
            int one = zc_emit_f128_const(c, UINT64_C(0x8000000000000000), 0x3fff);
            int next = zc_ext80_binop(c, old, one, node->aux.op == TK_INC ? ZC_X87_ADD : ZC_X87_SUB);
            zc_ext80_exp_copy(c, dst, next);
            *out = (node->flags & 1) != 0 ? old : next;
        }
    } else if (node->tag == NODE_ASSIGN) {
        int dst = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (dst == (int)TEMP_NONE) *out = zc_ext80_exp_unsupported(c);
        else {
            *out = zc_ext80_exp_operand(c, arena, node->right);
            if (node->aux.op != TK_ASSIGN) {
                ZcX87BinOp op = node->aux.op == TK_ADD_ASSIGN ? ZC_X87_ADD :
                    node->aux.op == TK_SUB_ASSIGN ? ZC_X87_SUB :
                    node->aux.op == TK_MUL_ASSIGN ? ZC_X87_MUL : ZC_X87_DIV;
                bool vol = zc_ext80_volatile_ti(zc_ext80_exp_typeof(c, arena, node->left));
                int old = vol ? zc_ext80_qualified_copy(c, dst, true) : dst;
                *out = zc_ext80_binop(c, old, *out, op);
            }
            zc_ext80_exp_copy(c, dst, *out);
        }
    } else if (node->tag == NODE_BINOP &&
               (node->aux.op == TK_PLUS || node->aux.op == TK_MINUS ||
                node->aux.op == TK_STAR || node->aux.op == TK_SLASH)) {
        int left = zc_ext80_exp_operand(c, arena, node->left);
        int right = zc_ext80_exp_operand(c, arena, node->right);
        ZcX87BinOp op = node->aux.op == TK_PLUS ? ZC_X87_ADD : node->aux.op == TK_MINUS ? ZC_X87_SUB :
                       node->aux.op == TK_STAR ? ZC_X87_MUL : ZC_X87_DIV;
        *out = zc_ext80_binop(c, left, right, op);
    } else if (node->tag == NODE_COMPOUND_LIT && node->left != AST_NULL) {
        *out = zc_ext80_exp_operand(c, arena, node->left);
        ZeroCCSym *sym = lowering_local_sym(c, node, node->s.str);
        if (sym && !sym->is_static_local) zc_ext80_exp_copy(c, zc_sym_addr(c, sym, 0), *out);
    } else if (node->tag == NODE_STMT_EXPR) {
        *out = zc_lower_expr_stmt_expr(c, arena, ref, node);
    } else if (node->tag == NODE_COMMA) {
        (void)lower_expr(c, arena, node->left);
        *out = zc_ext80_exp_operand(c, arena, node->right);
    } else if (node->tag == NODE_TERNARY) {
        /* GNU `a ?: b`: the condition is also the first arm, evaluated once. */
        ASTRef then_ref = node->right ? node->right : node->left;
        struct ZcSavedOperand outer = c->expr.saved;
        if (!node->right) c->expr.saved = (struct ZcSavedOperand){.ref = node->left};
        int test = zc_lower_condition_as_int(c, arena, node->left);
        *out = zc_f128_new_obj(c);
        uint16_t other = c->ir.next_label++, done = c->ir.next_label++;
        ir_emit_je(c, test, other);
        zc_ext80_exp_copy(c, *out, zc_ext80_exp_operand(c, arena, then_ref));
        ir_emit_jmp(c, done);
        ir_emit_label(c, other);
        zc_ext80_exp_copy(c, *out, zc_ext80_exp_operand(c, arena, node->aux.alt));
        ir_emit_label(c, done);
        c->expr.saved = outer;
    } else {
        *out = zc_ext80_exp_unsupported(c);
    }
    c->expr.is_float = 0;
    return true;
}

#endif
