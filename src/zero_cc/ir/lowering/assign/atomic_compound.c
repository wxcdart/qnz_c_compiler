/* AST Lowering - atomic compound assignment (Sprint 539) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 539: atomic compound assignment as hardware RMW.
 *
 * Pre-539 only a local _Atomic ident with +=/-= used a fetch-op; every
 * other shape (global/member/deref/index, *=, &=, float, ...) lowered to
 * a plain load/compute/store, losing updates under contention. This
 * intercept runs before the shape guards: evaluate the LHS address once,
 * then either a fetch-add (+=/-= on integer/pointer) or a CAS loop
 * (load; compute; cmpxchg; retry on mismatch) at the object's width.
 * Seq-cst is the compound-assignment order; the backend atomic ops are
 * seq-cst strength (lock-prefixed x86, ldaxr/stlxr aarch64, aq/rl AMO
 * riscv, ldrex/strex + barriers aarch32).
 *
 * Excluded (existing paths keep their semantics): complex LHS or RHS
 * (16-byte _Complex double has no cmpxchg16b machinery; the 522 path is
 * value-correct, not atomic), decimal/long-double/float128, bitfields,
 * and objects wider than the target slot (64-bit on 32-bit targets). */
static int zc_atomic_load_width(ZeroCCCompiler *c, int addr, size_t width) {
    int v = zc_alloc_temp(c);
    if (width == 1) ir_emit_load_byte(c, v, addr);
    else if (width == 2) ir_emit_load_16(c, v, addr);
    else if (width == 4) ir_emit_load_32(c, v, addr);
    else ir_emit_deref(c, v, addr);
    return v;
}

static int zc_atomic_mask_width(ZeroCCCompiler *c, int v, size_t width) {
    if (width >= 8) return v;
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int32_t)((1ull << (width * 8)) - 1ull));
    int r = zc_alloc_temp(c);
    ir_emit_and(c, r, v, m);
    return r;
}

/* Compute desired bits from old bits for one CAS iteration. rhs is the
 * already-converted RHS temp (integer bits for int/pointer LHS, double
 * for float LHS, double for int LHS with floating RHS arithmetic). */
static int zc_atomic_compound_desired(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      ZeroCCASTNode *node, const TypeInfo *lhs_ti,
                                      int old_bits, int rhs, int scratch,
                                      bool lhs_float, bool rhs_float_arith) {
    size_t width = type_size(lhs_ti);
    int op = node->aux.op;
    if (lhs_float) {
        /* Bitcast old bits to FP through the scratch slot, operate in
         * the double model, bitcast back. */
        if (width == 4) ir_emit_store_32(c, (uint32_t)old_bits, (uint32_t)scratch);
        else ir_emit_store_64(c, (uint32_t)old_bits, (uint32_t)scratch);
        int old_fp = zc_alloc_temp(c);
        if (width == 4) ir_emit_vloadss(c, (uint32_t)old_fp, (uint32_t)scratch);
        else ir_emit_vloadsd(c, (uint32_t)old_fp, (uint32_t)scratch);
        int res_fp = zc_alloc_temp(c);
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            default:            ir_emit_fdiv(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
        }
        if (width == 4) ir_emit_vstoress(c, (uint32_t)scratch, (uint32_t)res_fp);
        else ir_emit_vstoresd(c, (uint32_t)scratch, (uint32_t)res_fp);
        return zc_atomic_load_width(c, scratch, width);
    }
    int old_val = old_bits;
    lower_extend_narrow(c, old_val, lhs_ti);
    if (rhs_float_arith) {
        int old_fp = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)old_fp, (uint32_t)old_val);
        int res_fp = zc_alloc_temp(c);
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
            default:            ir_emit_fdiv(c, (uint32_t)res_fp, (uint32_t)old_fp, (uint32_t)rhs); break;
        }
        if (lhs_ti->kind == TYPE_KIND_BOOL) {
            int b = lower_bool_from_double(c, res_fp);
            return b;
        }
        int r = zc_alloc_temp(c);
        ir_emit_cvttsd2si(c, (uint32_t)r, (uint32_t)res_fp);
        return zc_atomic_mask_width(c, r, width);
    }
    int r = zc_alloc_temp(c);
    switch (op) {
        case TK_ADD_ASSIGN: ir_emit_add(c, r, old_val, rhs); break;
        case TK_SUB_ASSIGN: ir_emit_sub(c, r, old_val, rhs); break;
        case TK_MUL_ASSIGN: ir_emit_mul(c, r, old_val, rhs); break;
        case TK_DIV_ASSIGN:
            ir_emit_div(c, r, old_val, rhs);
            if (type_is_unsigned(lhs_ti) || type_is_pointer(lhs_ti)) ir_mark_last_unsigned(c, 1);
            break;
        case TK_MOD_ASSIGN:
            ir_emit_mod(c, r, old_val, rhs);
            if (type_is_unsigned(lhs_ti)) ir_mark_last_unsigned(c, 1);
            break;
        case TK_AND_ASSIGN: ir_emit_and(c, r, old_val, rhs); break;
        case TK_OR_ASSIGN:  ir_emit_or(c, r, old_val, rhs); break;
        case TK_XOR_ASSIGN: ir_emit_xor(c, r, old_val, rhs); break;
        case TK_SHL_ASSIGN: ir_emit_shl(c, r, old_val, rhs); break;
        case TK_SHR_ASSIGN:
            if (type_is_unsigned(lhs_ti)) ir_emit_shr(c, r, old_val, rhs);
            else ir_emit_sar(c, r, old_val, rhs);
            break;
        default: ir_emit_mov_reg(c, r, rhs); break;
    }
    if (lhs_ti->kind == TYPE_KIND_BOOL) {
        int z = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z, 0);
        int b = zc_alloc_temp(c);
        ir_emit_cmp(c, r, z);
        ir_emit_cond_set(c, b, CC_NE);
        return b;
    }
    (void)arena;
    return zc_atomic_mask_width(c, r, width);
}

bool zc_assign_atomic_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      ZeroCCASTNode *node, ZeroCCASTNode *left_node,
                                      int *res) {
    int op = node->aux.op;
    if (op == TK_ASSIGN || op == '=') return false;
    if (!left_node || (left_node->flags & NODE_MEMBER_IS_BITFIELD)) return false;
    TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
    if (!lhs_ti || !(lhs_ti->modifiers & TYPE_MOD_ATOMIC)) return false;
    if (lhs_ti->is_decimal || lhs_ti->is_long_double || lhs_ti->is_float128) return false;
    bool lhs_float = type_is_floating(lhs_ti);
    if (!lhs_float && !type_is_integer(lhs_ti) && !type_is_pointer(lhs_ti) &&
        lhs_ti->kind != TYPE_KIND_BOOL && lhs_ti->kind != TYPE_KIND_ENUM) return false;
    if (lhs_float && op != TK_ADD_ASSIGN && op != TK_SUB_ASSIGN &&
        op != TK_MUL_ASSIGN && op != TK_DIV_ASSIGN) return false;
    size_t width = type_size(lhs_ti);
    if (width != 1 && width != 2 && width != 4 && width != 8) return false;
    if (width > (size_t)zc_target_slot_size(c)) return false;
    ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
    if (rhs_ti && rhs_ti->kind == TYPE_KIND_COMPLEX) return false;

    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (addr == TEMP_NONE) return false;
    ZcExprVal rval = lower_expr_val(c, arena, node->right);
    int rhs = rval.temp;
    bool rhs_float_arith = !lhs_float && rval.is_float &&
        (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
         op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN);
    if (lhs_float) {
        if (!rval.is_float)
            rhs = zc_emit_int_to_double_node(c, arena, node->right, rhs, width == 4);
    } else if (rval.is_float && !rhs_float_arith) {
        /* Bitwise/shift compound with floating RHS converts first. */
        if (lhs_ti->kind == TYPE_KIND_BOOL) rhs = lower_bool_from_double(c, rhs);
        else {
            int t = zc_alloc_temp(c);
            ir_emit_cvttsd2si(c, (uint32_t)t, (uint32_t)rhs);
            rhs = t;
        }
    }
    if (type_is_pointer(lhs_ti) && (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN)) {
        size_t psz = lhs_ti->details.pointer.base ? type_size(lhs_ti->details.pointer.base) : 1;
        if (psz > 1) {
            int si = zc_alloc_temp(c);
            ir_emit_mov_imm(c, si, (int32_t)psz);
            int s = zc_alloc_temp(c);
            ir_emit_mul(c, s, rhs, si);
            rhs = s;
        }
    }

    bool riscv = (c->tgt.isa == ISA_RISCV32 || c->tgt.isa == ISA_RISCV64);
    /* Fetch-add fast path: integer/pointer += and -= where the backend
     * has a width-correct fetch-add (riscv AMO is word/dword only). */
    if (!lhs_float && !rhs_float_arith && lhs_ti->kind != TYPE_KIND_BOOL &&
        (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN) &&
        !(riscv && width < 4)) {
        int delta = rhs;
        if (op == TK_SUB_ASSIGN) {
            delta = zc_alloc_temp(c);
            ir_emit_neg(c, delta, rhs);
        }
        int delta_copy = zc_alloc_temp(c);
        ir_emit_mov_reg(c, delta_copy, delta);
        int old_temp = zc_alloc_temp(c);
        ir_emit_atomic_xadd(c, old_temp, addr, delta, (int16_t)width);
        int new_temp = zc_alloc_temp(c);
        ir_emit_add(c, new_temp, old_temp, delta_copy);
        new_temp = zc_atomic_mask_width(c, new_temp, width);
        lower_extend_narrow(c, new_temp, lhs_ti);
        *res = new_temp;
        c->expr.is_float = 0;
        return true;
    }

    /* CAS loop. On riscv, sub-word objects CAS the containing aligned
     * word with mask/shift (no byte/half AMO in the base A extension). */
    bool masked_word = riscv && width < 4;
    int cas_addr = addr;
    int shift = TEMP_NONE;
    if (masked_word) {
        int m3 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, m3, 3);
        int off = zc_alloc_temp(c);
        ir_emit_and(c, off, addr, m3);
        int eight = zc_alloc_temp(c);
        ir_emit_mov_imm(c, eight, 8);
        shift = zc_alloc_temp(c);
        ir_emit_mul(c, shift, off, eight);
        int nm3 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, nm3, -4);
        cas_addr = zc_alloc_temp(c);
        ir_emit_and(c, cas_addr, addr, nm3);
    }
    int scratch = TEMP_NONE;
    if (lhs_float) {
        /* Bitcast scratch: a fixed frame slot, not alloca -- a
         * compound inside a user loop would otherwise grow the
         * stack by 16 bytes per iteration. */
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += 16;
        scratch = zc_alloc_temp(c);
        ir_emit_lea(c, scratch, BE(c)->fp_reg, -c->loc.stack_frame);
    }
    size_t cas_width = masked_word ? 4 : width;
    int old_word = zc_atomic_load_width(c, cas_addr, cas_width);
    uint16_t loop = c->ir.next_label++;
    uint16_t done = c->ir.next_label++;
    ir_emit_label(c, loop);
    int old_bits = old_word;
    if (masked_word) {
        int sh = zc_alloc_temp(c);
        ir_emit_shr(c, sh, old_word, shift);
        old_bits = zc_atomic_mask_width(c, sh, width);
    }
    int desired_bits = zc_atomic_compound_desired(c, arena, node, lhs_ti,
                                                  old_bits, rhs, scratch,
                                                  lhs_float, rhs_float_arith);
    int desired_word = desired_bits;
    if (masked_word) {
        int field_mask = (int)((1ull << (width * 8)) - 1ull);
        int fm = zc_alloc_temp(c);
        ir_emit_mov_imm(c, fm, field_mask);
        int fms = zc_alloc_temp(c);
        ir_emit_shl(c, fms, fm, shift);
        int neg1 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, neg1, -1);
        int nfm = zc_alloc_temp(c);
        ir_emit_xor(c, nfm, fms, neg1);
        int kept = zc_alloc_temp(c);
        ir_emit_and(c, kept, old_word, nfm);
        int ins = zc_alloc_temp(c);
        ir_emit_shl(c, ins, desired_bits, shift);
        desired_word = zc_alloc_temp(c);
        ir_emit_or(c, desired_word, kept, ins);
    }
    int actual = zc_alloc_temp(c);
    ir_emit_atomic_cmpxchg(c, actual, cas_addr, old_word, desired_word,
                           (int16_t)cas_width);
    int diff = zc_alloc_temp(c);
    ir_emit_cmp(c, actual, old_word);
    ir_emit_cond_set(c, diff, CC_NE);
    ir_emit_je(c, (uint32_t)diff, done);
    ir_emit_mov_reg(c, old_word, actual);
    ir_emit_jmp(c, loop);
    ir_emit_label(c, done);

    if (lhs_float) {
        if (width == 4) ir_emit_store_32(c, (uint32_t)desired_bits, (uint32_t)scratch);
        else ir_emit_store_64(c, (uint32_t)desired_bits, (uint32_t)scratch);
        int res_fp = zc_alloc_temp(c);
        if (width == 4) ir_emit_vloadss(c, (uint32_t)res_fp, (uint32_t)scratch);
        else ir_emit_vloadsd(c, (uint32_t)res_fp, (uint32_t)scratch);
        c->expr.is_float = 1;
        *res = res_fp;
    } else {
        int r = desired_bits;
        lower_extend_narrow(c, r, lhs_ti);
        c->expr.is_float = 0;
        *res = r;
    }
    return true;
}

