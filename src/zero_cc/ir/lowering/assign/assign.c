/* AST Lowering - Assignment Expression Lowering (AST to IR) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Apply a compound-assignment op (+=, -=, *=, /=, %=, &=, |=, ^=, <<=, >>=)
 * to the member value at address temp `addr` (m_size bytes; float members
 * use the double-width FP model). Loads the current value with the
 * width-correct load, applies the op, and updates *right_temp. Mirrors the
 * multi-segment chain handling (C5). */
/* Per-lane in-place compound op (v OP= rhs) on a GNU vector object whose
 * base address is in base_t. The RHS is either a scalar value in rhs_t
 * (broadcast to every lane) or a vector in address form (each lane reads
 * its own amount from rhs_t + i*esz). Element sizes 1-8; float elements
 * run in the double-width FP model (VLOADSS/VSTORESS widen/narrow).
 * Shared by the plain-local, global, and pointer-deref compound paths so
 * all three keep identical lane semantics (c-torture execute/pr108292:
 * `x >>= ((V){} != x) & 31` on a 64-byte global vector). */
void zc_emit_vector_compound_inplace(ZeroCCCompiler *c, int base_t, size_t vsize,
                                            const ZeroCCType *vel, int op,
                                            int rhs_t, bool rhs_is_vec, bool rhs_is_flt) {
    size_t esz = (vel && vel->size > 0) ? vel->size : 4;
    size_t lanes = (esz > 0) ? (vsize / esz) : 0;
    if (lanes == 0 || lanes > 64) return;
    bool el_flt = vel && (vel->tag == TYPE_FLOAT || vel->tag == TYPE_DOUBLE);
    bool el_uns = vel && (vel->tag == TYPE_UINT8 || vel->tag == TYPE_UINT16 ||
                          vel->tag == TYPE_UINT32 || vel->tag == TYPE_UINT64);
    for (size_t i = 0; i < lanes; i++) {
        int la = zc_alloc_temp(c);
        if (i == 0) { ir_emit_mov_reg(c, la, base_t); }
        else { int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, (int32_t)(i * esz));
               ir_emit_add(c, la, base_t, o); }
        int lv = zc_alloc_temp(c);
        int rv = zc_alloc_temp(c);
        if (el_flt) {
            if (esz == 4) ir_emit_vloadss(c, (uint32_t)lv, (uint32_t)la);
            else ir_emit_vloadsd(c, (uint32_t)lv, (uint32_t)la);
            if (rhs_is_vec) {
                int ra = zc_alloc_temp(c);
                if (i == 0) { ir_emit_mov_reg(c, ra, rhs_t); }
                else { int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)(i * esz));
                         ir_emit_add(c, ra, rhs_t, o2); }
                if (esz == 4) ir_emit_vloadss(c, (uint32_t)rv, (uint32_t)ra);
                else ir_emit_vloadsd(c, (uint32_t)rv, (uint32_t)ra);
            } else if (rhs_is_flt) {
                ir_emit_mov_reg(c, rv, rhs_t);
            } else {
                ir_emit_cvtsi2sd(c, (uint32_t)rv, (uint32_t)rhs_t);
            }
            int ov = zc_alloc_temp(c);
            switch (op) {
                case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)ov, (uint32_t)lv, (uint32_t)rv); break;
                case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)ov, (uint32_t)lv, (uint32_t)rv); break;
                case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)ov, (uint32_t)lv, (uint32_t)rv); break;
                default:            ir_emit_fdiv(c, (uint32_t)ov, (uint32_t)lv, (uint32_t)rv); break;
            }
            if (esz == 4) ir_emit_vstoress(c, la, (uint32_t)ov);
            else ir_emit_vstoresd(c, la, (uint32_t)ov);
            continue;
        }
        if (esz == 1) { ir_emit_load_byte(c, lv, la); if (el_uns) ir_emit_zext(c, lv, 1); else ir_emit_sext(c, lv, 1); }
        else if (esz == 2) { ir_emit_load_16(c, lv, la); if (el_uns) ir_emit_zext(c, lv, 2); else ir_emit_sext(c, lv, 2); }
        else if (esz == 4) { ir_emit_load_32(c, lv, la); if (el_uns) ir_emit_zext(c, lv, 4); else ir_emit_sext(c, lv, 4); }
        else ir_emit_deref(c, lv, la);
        if (rhs_is_vec) {
            int ra = zc_alloc_temp(c);
            if (i == 0) { ir_emit_mov_reg(c, ra, rhs_t); }
            else { int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)(i * esz));
                    ir_emit_add(c, ra, rhs_t, o2); }
            if (esz == 1) { ir_emit_load_byte(c, rv, ra); if (el_uns) ir_emit_zext(c, rv, 1); else ir_emit_sext(c, rv, 1); }
            else if (esz == 2) { ir_emit_load_16(c, rv, ra); if (el_uns) ir_emit_zext(c, rv, 2); else ir_emit_sext(c, rv, 2); }
            else if (esz == 4) { ir_emit_load_32(c, rv, ra); if (el_uns) ir_emit_zext(c, rv, 4); else ir_emit_sext(c, rv, 4); }
            else ir_emit_deref(c, rv, ra);
        } else {
            ir_emit_mov_reg(c, rv, rhs_t);
        }
        int ov = zc_alloc_temp(c);
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_add(c, ov, lv, rv); break;
            case TK_SUB_ASSIGN: ir_emit_sub(c, ov, lv, rv); break;
            case TK_MUL_ASSIGN: ir_emit_mul(c, ov, lv, rv); break;
            case TK_DIV_ASSIGN: ir_emit_div(c, ov, lv, rv); if (el_uns) ir_mark_last_unsigned(c, 1); break;
            case TK_MOD_ASSIGN: ir_emit_mod(c, ov, lv, rv); if (el_uns) ir_mark_last_unsigned(c, 1); break;
            case TK_AND_ASSIGN: ir_emit_and(c, ov, lv, rv); break;
            case TK_OR_ASSIGN:  ir_emit_or(c, ov, lv, rv); break;
            case TK_XOR_ASSIGN: ir_emit_xor(c, ov, lv, rv); break;
            case TK_SHL_ASSIGN: ir_emit_shl(c, ov, lv, rv); break;
            case TK_SHR_ASSIGN: if (el_uns) ir_emit_shr(c, ov, lv, rv); else ir_emit_sar(c, ov, lv, rv); break;
            default: ir_emit_mov_reg(c, ov, lv); break;
        }
        if (esz == 1) ir_emit_store_byte(c, ov, la);
        else if (esz == 2) ir_emit_store_16(c, ov, la);
        else if (esz == 4) ir_emit_store_32(c, ov, la);
        else ir_emit_store_64(c, ov, la);
    }
}

void member_apply_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                  ZeroCCASTNode *node, int op_tok, int addr,
                                  int *right_temp, size_t m_size, bool is_flt, bool rhs_is_flt,
                                  const TypeInfo *member_ti) {
    /* C99 6.5.16.1: an integer member with a FLOATING-POINT RHS
     * converts the member to FP before arithmetic, then converts the result
     * back to the member's integer type. Use the saved RHS classification:
     * resolving an indexed or call-based LHS can reset c->expr.is_float. */
    if (!is_flt && rhs_is_flt && member_ti &&
        !type_is_floating(member_ti) &&
        (op_tok == TK_ADD_ASSIGN || op_tok == TK_SUB_ASSIGN ||
         op_tok == TK_MUL_ASSIGN || op_tok == TK_DIV_ASSIGN)) {
        int curr = zc_alloc_temp(c);
        if (m_size == 1) ir_emit_load_byte(c, curr, addr);
        else if (m_size == 2) ir_emit_load_16(c, curr, addr);
        else if (m_size == 4) ir_emit_load_32(c, curr, addr);
        else ir_emit_deref(c, curr, addr);
        *right_temp = zc_emit_int_fp_compound(c, arena, node, op_tok,
                                               curr, *right_temp, member_ti);
        return;
    }

    if (is_flt) {
        int lhs_val = zc_alloc_temp(c);
        if (m_size == 4) ir_emit_vloadss(c, (uint32_t)lhs_val, (uint32_t)addr);
        else ir_emit_vloadsd(c, (uint32_t)lhs_val, (uint32_t)addr);
        int float_rhs = *right_temp;
        if (!rhs_is_flt) {
            float_rhs = zc_emit_int_to_double_node(c, arena, node ? node->right : AST_NULL, *right_temp, m_size == 4);
        }
        int op_res = zc_alloc_temp(c);
        switch (op_tok) {
            case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
            case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
            case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
            case TK_DIV_ASSIGN: ir_emit_fdiv(c, (uint32_t)op_res, (uint32_t)lhs_val, (uint32_t)float_rhs); break;
            default: op_res = float_rhs; break;
        }
        *right_temp = lower_round_float_result(c, op_res, member_ti);
        c->expr.is_float = 1;
    } else {
        int curr_val = zc_alloc_temp(c);
        if (m_size == 1) ir_emit_load_byte(c, curr_val, addr);
        else if (m_size == 2) ir_emit_load_16(c, curr_val, addr);
        else if (m_size == 4) ir_emit_load_32(c, curr_val, addr);
        else ir_emit_deref(c, curr_val, addr);
        lower_extend_narrow(c, curr_val, member_ti);
        int op_res = zc_alloc_temp(c);
        switch (op_tok) {
            case TK_ADD_ASSIGN: ir_emit_add(c, op_res, curr_val, *right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, *right_temp, ZC_OVF_OP_ADD); break;
            case TK_SUB_ASSIGN: ir_emit_sub(c, op_res, curr_val, *right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, *right_temp, ZC_OVF_OP_SUB); break;
            case TK_MUL_ASSIGN: ir_emit_mul(c, op_res, curr_val, *right_temp); zc_maybe_emit_ovf_trap(c, arena, node, (uint32_t)op_res, curr_val, *right_temp, ZC_OVF_OP_MUL); break;
            case TK_DIV_ASSIGN: ir_emit_div(c, op_res, curr_val, *right_temp); break;
            case TK_MOD_ASSIGN: ir_emit_mod(c, op_res, curr_val, *right_temp); break;
            case TK_AND_ASSIGN: ir_emit_and(c, op_res, curr_val, *right_temp); break;
            case TK_OR_ASSIGN:  ir_emit_or(c, op_res, curr_val, *right_temp); break;
            case TK_XOR_ASSIGN: ir_emit_xor(c, op_res, curr_val, *right_temp); break;
            case TK_SHL_ASSIGN: ir_emit_shl(c, op_res, curr_val, *right_temp); break;
            case TK_SHR_ASSIGN:
                if (node) {
                    lower_emit_shr_assign(c, arena, node->left, op_res, curr_val, *right_temp);
                } else if (member_ti && type_is_unsigned(member_ti)) {
                    ir_emit_shr(c, op_res, curr_val, *right_temp);
                } else {
                    ir_emit_sar(c, op_res, curr_val, *right_temp);
                }
                break;
            default: ir_emit_mov_reg(c, op_res, *right_temp); break;
        }
        *right_temp = op_res;
    }
}

/* Wide __int128 bitfield RMW (assign_member_bitfield + 128-bit div/mod/shift
 * helpers) -> lowering/bitfield.c (Sprint 114). */



/* AArch32 binary16 stores can use the bits paired with the double-model
 * temp. Renarrowing a received payload can change its representation. Do
 * not reuse a different expression's bits or substitute for a conversion. */
int zc_a32_reuse_half_store_bits(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int value) {
    if (c->tgt.isa != ISA_AARCH32 || !c->expr.is_float || value == TEMP_NONE ||
        c->expr.half_value_temp != value || c->expr.half_bits_temp == TEMP_NONE) return TEMP_NONE;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    TypeInfo *ti = node ? ast_node_get_typeinfo(c, node) : NULL;
    return ti && ti->kind == TYPE_KIND_SHORT && ti->is_half ? c->expr.half_bits_temp : TEMP_NONE;
}

/* _Float16 lvalue assignment (x86-64). The rvalue model is a double holding an
 * exactly representable binary16 value; storage is the 2-byte bit pattern.
 * Handles `=`, `+=`, `-=`, `*=`, `/=`. Returns TEMP_NONE when the operator is
 * not handled (caller falls through to the generic path). */
int lower_half_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound) {
    uint32_t op = node->aux.op;
    if (is_compound && op != TK_ADD_ASSIGN && op != TK_SUB_ASSIGN && op != TK_MUL_ASSIGN && op != TK_DIV_ASSIGN)
        return TEMP_NONE;
    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (target == TEMP_NONE) return TEMP_NONE;
    int old_val = TEMP_NONE;
    if (is_compound) {
        int ob = zc_alloc_temp(c);
        ir_emit_load_16(c, (uint32_t)ob, (uint32_t)target);
        old_val = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)old_val, (uint32_t)ob);
    }
    int rv = lower_expr(c, arena, node->right);
    if (rv == TEMP_NONE) return TEMP_NONE;
    if (zc_f128_active(c)) {
        /* Quad RHS: convert through the exact double value (the
         * address-form object is not an integer source). */
        ZeroCCASTNode *rnq = zero_cc_ast_get(arena, node->right);
        TypeInfo *rtiq = rnq ? ast_node_get_typeinfo(c, rnq) : NULL;
        if (zc_ti_is_quad(c, rtiq)) {
            rv = zc_emit_f128_to_double(c, rv);
            c->expr.is_float = 1;
        }
    }
    if (zc_dec_active(c)) {
        /* Decimal RHS: convert through the exact double value. */
        ZeroCCASTNode *rnd = zero_cc_ast_get(arena, node->right);
        TypeInfo *rtid = rnd ? ast_node_get_typeinfo(c, rnd) : NULL;
        int rw = zc_dec_width_ti(rtid);
        if (rw) {
            TypeInfo dti = {0};
            dti.kind = TYPE_KIND_DOUBLE;
            rv = zc_dec_to_value_ti(c, rv, rw, &dti);
            c->expr.is_float = 1;
        }
    }
    if (!c->expr.is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)rv);
        rv = f;
    }
    int val = rv;
    if (is_compound) {
        val = zc_alloc_temp(c);
        if (op == TK_ADD_ASSIGN) ir_emit_fadd(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else if (op == TK_SUB_ASSIGN) ir_emit_fsub(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else if (op == TK_MUL_ASSIGN) ir_emit_fmul(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else ir_emit_fdiv(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
    }
    int bits = is_compound ? TEMP_NONE : zc_a32_reuse_half_store_bits(c, arena, node->right, rv);
    if (bits == TEMP_NONE) {
        bits = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)bits, (uint32_t)val);
    }
    ir_emit_store_16(c, (uint32_t)bits, (uint32_t)target);
    int res = zc_alloc_temp(c);
    zc_emit_cvth2d(c, (uint32_t)res, (uint32_t)bits);
    c->expr.is_float = 1;
    return res;
}

/* __bf16 lvalue assignment: identical shape to lower_half_assign with
 * the bfloat16 conversions. */
int lower_bf16_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound) {
    uint32_t op = node->aux.op;
    if (is_compound && op != TK_ADD_ASSIGN && op != TK_SUB_ASSIGN && op != TK_MUL_ASSIGN && op != TK_DIV_ASSIGN)
        return TEMP_NONE;
    int target = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (target == TEMP_NONE) return TEMP_NONE;
    int old_val = TEMP_NONE;
    if (is_compound) {
        int ob = zc_alloc_temp(c);
        ir_emit_load_16(c, (uint32_t)ob, (uint32_t)target);
        old_val = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)old_val, (uint32_t)ob);
    }
    int rv = lower_expr(c, arena, node->right);
    if (rv == TEMP_NONE) return TEMP_NONE;
    if (zc_f128_active(c)) {
        /* Quad RHS: convert through the exact double value (the
         * address-form object is not an integer source). */
        ZeroCCASTNode *rnq = zero_cc_ast_get(arena, node->right);
        TypeInfo *rtiq = rnq ? ast_node_get_typeinfo(c, rnq) : NULL;
        if (zc_ti_is_quad(c, rtiq)) {
            rv = zc_emit_f128_to_double(c, rv);
            c->expr.is_float = 1;
        }
    }
    if (zc_dec_active(c)) {
        /* Decimal RHS: convert through the exact double value. */
        ZeroCCASTNode *rnd = zero_cc_ast_get(arena, node->right);
        TypeInfo *rtid = rnd ? ast_node_get_typeinfo(c, rnd) : NULL;
        int rw = zc_dec_width_ti(rtid);
        if (rw) {
            TypeInfo dti = {0};
            dti.kind = TYPE_KIND_DOUBLE;
            rv = zc_dec_to_value_ti(c, rv, rw, &dti);
            c->expr.is_float = 1;
        }
    }
    if (!c->expr.is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)rv);
        rv = f;
    }
    int val = rv;
    if (is_compound) {
        val = zc_alloc_temp(c);
        if (op == TK_ADD_ASSIGN) ir_emit_fadd(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else if (op == TK_SUB_ASSIGN) ir_emit_fsub(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else if (op == TK_MUL_ASSIGN) ir_emit_fmul(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
        else ir_emit_fdiv(c, (uint32_t)val, (uint32_t)old_val, (uint32_t)rv);
    }
    int bits = zc_alloc_temp(c);
    zc_emit_cvtd2bf(c, (uint32_t)bits, (uint32_t)val);
    ir_emit_store_16(c, (uint32_t)bits, (uint32_t)target);
    int res = zc_alloc_temp(c);
    zc_emit_cvtbf2d(c, (uint32_t)res, (uint32_t)bits);
    c->expr.is_float = 1;
    return res;
}

int lower_expr_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        /* Check if this is a compound assignment (+=, -=, etc.) */
        bool is_compound = (node->aux.op != TK_ASSIGN && node->aux.op != '=');
        ZeroCCASTNode *left_node = zero_cc_ast_get(arena, node->left);
        int guard_res = 0;
        if (is_compound && zc_assign_atomic_compound(c, arena, node, left_node, &guard_res)) return guard_res;
        if (!is_compound && zc_assign_atomic_plain(c, arena, node, left_node, &guard_res)) return guard_res;
        if (zc_assign_quad_cxld_part(c, arena, node, is_compound, left_node, &guard_res)) return guard_res;
        if (zc_assign_wide_scalar(c, arena, node, is_compound, left_node, &guard_res)) return guard_res;
        if (zc_assign_i64_vm_complex(c, arena, node, is_compound, left_node, &guard_res)) return guard_res;
        if (zc_assign_deref_store(c, arena, node, is_compound, left_node, &guard_res)) return guard_res;
        ZcExprVal rval = lower_expr_val(c, arena, node->right);
        int right_temp = rval.temp;
        int right_is_float = rval.is_float;
        int right_is_128 = rval.is_128; /* Sprint 113 wide bit-field RMW */
        int right_unsigned = 0;
        zero_cc_expr_int_info(c, arena, node->right, &right_unsigned);
        if (!is_compound) right_temp = zc_assign_round_plain(c, arena, node, left_node, right_temp, right_is_float);
        if (zc_assign_ptr_compound_scale(c, arena, node, is_compound, left_node, &right_temp, &right_is_float, right_is_128, &guard_res)) return guard_res;
        if (zc_assign_member_store(c, arena, node, is_compound, left_node, &right_temp, &right_is_float, right_is_128, rval.is_64, right_unsigned, &guard_res)) return guard_res;
        if (zc_assign_index_store(c, arena, node, is_compound, left_node, &right_temp, &right_is_float, right_is_128, &guard_res)) return guard_res;
        if (zc_assign_ident_store(c, arena, node, is_compound, left_node, &right_temp, &right_is_float, right_is_128, &guard_res)) return guard_res;
        c->expr.is_float = 0;
        return right_temp;
}
