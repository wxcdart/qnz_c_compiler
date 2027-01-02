/* AST Lowering - atomic compound assignment (Sprint 539) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"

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
 * Sprint 574: _Complex double compound is a 128-bit CAS loop on
 * x86-64/AArch64 and a hashed spinlock-pool RMW on RISC-V64;
 * _Complex long double compound is lock-pool on every 64-bit target
 * (zero_rt/complex/complex.c). Excluded (existing paths keep their
 * semantics): complex RHS on a scalar LHS,
 * decimal/long-double/float128, bitfields, and objects wider than the
 * target slot (64-bit on 32-bit targets, which also excludes the
 * 8-byte _Complex float CAS there). Sprint 569: _Atomic _Complex float
 * compound is a width-8 CAS loop on 64-bit targets (below). */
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

bool zc_atomic_narrow_width(const ZeroCCCompiler *c, int width) {
    return width < 4 || (width == 4 && c->tgt.isa == ISA_RISCV64);
}

/* Sprint 1392: match the compare value to what the load-exclusive yields:
 * zero-extended below a word, sign-extended for riscv64 words. */
uint32_t zc_atomic_narrow_expected(ZeroCCCompiler *c, uint32_t expected, int width) {
    if (width < 4) return (uint32_t)zc_atomic_mask_width(c, (int)expected, (size_t)width);
    int r = zc_alloc_temp(c);
    ir_emit_mov_reg(c, r, (int)expected);
    ir_emit_sext(c, r, 4);
    return (uint32_t)r;
}

/* Sprint 1392: the riscv base A extension has no byte/half LR/SC or AMO,
 * so a sub-word operation loops a word CAS over the containing aligned
 * word. dest receives the zero-extended old field (or the bool result). */
bool zc_atomic_riscv_subword(ZeroCCCompiler *c, int op, uint32_t dest, uint32_t addr,
                             uint32_t expected, uint32_t val, int width) {
    if (width >= 4 || (c->tgt.isa != ISA_RISCV32 && c->tgt.isa != ISA_RISCV64)) return false;
    bool is_cas = op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL;
    int three = zc_alloc_temp(c);
    ir_emit_mov_imm(c, three, 3);
    int off = zc_alloc_temp(c);
    ir_emit_and(c, off, (int)addr, three);
    int eight = zc_alloc_temp(c);
    ir_emit_mov_imm(c, eight, 8);
    int shift = zc_alloc_temp(c);
    ir_emit_mul(c, shift, off, eight);
    int align = zc_alloc_temp(c);
    ir_emit_mov_imm(c, align, -4);
    int word_addr = zc_alloc_temp(c);
    ir_emit_and(c, word_addr, (int)addr, align);
    int field = zc_alloc_temp(c);
    ir_emit_mov_imm(c, field, (int32_t)((1u << (width * 8)) - 1u));
    int placed = zc_alloc_temp(c);
    ir_emit_shl(c, placed, field, shift);
    int ones = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ones, -1);
    int keep = zc_alloc_temp(c);
    ir_emit_xor(c, keep, placed, ones);

    int word = zc_atomic_load_width(c, word_addr, 4);
    int old = zc_alloc_temp(c);
    uint16_t loop = c->ir.next_label++;
    uint16_t done = c->ir.next_label++;
    ir_emit_label(c, loop);
    int shifted = zc_alloc_temp(c);
    ir_emit_shr(c, shifted, word, shift);
    ir_emit_and(c, old, shifted, field);
    if (is_cas) {
        int differs = zc_alloc_temp(c);
        ir_emit_cmp(c, old, (int)expected);
        ir_emit_cond_set(c, differs, CC_NE);
        ir_emit_jne(c, (uint32_t)differs, done);
    }
    int next = (int)val;
    if (op != OP_ATOMIC_XCHG && !is_cas) {
        next = zc_alloc_temp(c);
        if (op == OP_ATOMIC_XADD) ir_emit_add(c, next, old, (int)val);
        else if (op == OP_ATOMIC_OR) ir_emit_or(c, next, old, (int)val);
        else if (op == OP_ATOMIC_AND) ir_emit_and(c, next, old, (int)val);
        else ir_emit_xor(c, next, old, (int)val);
    }
    int low = zc_atomic_mask_width(c, next, (size_t)width);
    int ins = zc_alloc_temp(c);
    ir_emit_shl(c, ins, low, shift);
    int kept = zc_alloc_temp(c);
    ir_emit_and(c, kept, word, keep);
    int desired = zc_alloc_temp(c);
    ir_emit_or(c, desired, kept, ins);
    int actual = zc_alloc_temp(c);
    ir_emit_atomic_cmpxchg(c, actual, word_addr, word, desired, 4);
    int raced = zc_alloc_temp(c);
    ir_emit_cmp(c, actual, word);
    ir_emit_cond_set(c, raced, CC_NE);
    ir_emit_je(c, (uint32_t)raced, done);
    ir_emit_mov_reg(c, word, actual);
    ir_emit_jmp(c, loop);
    ir_emit_label(c, done);
    if (op == OP_ATOMIC_CMPXCHG_BOOL) {
        ir_emit_cmp(c, old, (int)expected);
        ir_emit_cond_set(c, (int)dest, CC_EQ);
    } else {
        ir_emit_mov_reg(c, (int)dest, old);
    }
    return true;
}

/* Sprint 1613: a long double or _Float128 right side. Its value lives in a
 * 16-byte object, so the operation runs in that type on a copy taken before
 * the loop, and the result is converted to the atomic object's type. */
static bool zc_atomic_wide_type(ZeroCCCompiler *c, const TypeInfo *ti) {
    return ti && (zc_ext80_exp_type(c, ti) || zc_ti_is_quad(c, ti));
}

static int zc_atomic_wide_operand(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    int copy = zc_emit_f128_copy(c, lower_expr(c, arena, ref));
    c->expr.is_float = 0;
    return copy;
}

static int zc_atomic_wide_step(ZeroCCCompiler *c, int old_val, bool old_float,
                               const TypeInfo *lhs_ti, int rhs,
                               const TypeInfo *rhs_ti, int op) {
    int which = op == TK_ADD_ASSIGN ? 0 : op == TK_SUB_ASSIGN ? 1 :
                op == TK_MUL_ASSIGN ? 2 : 3;
    c->expr.is_float = old_float;
    if (zc_ext80_exp_type(c, rhs_ti)) {
        static const ZcX87BinOp x87[] = {ZC_X87_ADD, ZC_X87_SUB, ZC_X87_MUL, ZC_X87_DIV};
        int a = zc_ext80_exp_convert(c, old_val, lhs_ti);
        return zc_ext80_exp_to_ti(c, zc_ext80_binop(c, a, rhs, x87[which]), lhs_ti);
    }
    static const char *const quad[] = {"__addtf3", "__subtf3", "__multf3", "__divtf3"};
    int a = zc_f128_convert_temp(c, old_val, lhs_ti);
    return zc_f128_convert_from_ti(c, zc_emit_f128_binop(c, quad[which], a, rhs), lhs_ti);
}

/* The 32-bit targets' 64-bit objects: load, compute wide, CAS until it holds. */
static int zc_atomic_wide_a64(ZeroCCCompiler *c, int addr, const TypeInfo *lhs_ti,
                              int rhs, const TypeInfo *rhs_ti, int op) {
    bool fp = type_is_floating(lhs_ti);
    int zero = zc_w32_a64_const(c, 0, false);
    /* A failed CAS leaves the value it saw in this slot. */
    int seen = zc_w32_a64_rmw(c, addr, zero, ZC_A64_LOAD);
    uint16_t loop = c->ir.next_label++;
    ir_emit_label(c, loop);
    int old = zc_w32_a64_result(c, seen, fp);
    int next = zc_atomic_wide_step(c, old, fp, lhs_ti, rhs, rhs_ti, op);
    int desired = zc_w32_a64_const(c, 0, false);
    if (fp) ir_emit_vstoresd(c, (uint32_t)desired, (uint32_t)next);
    else ir_emit_store64(c, next, desired, 0);
    int ok = zc_w32_a64_cas(c, addr, seen, desired);
    ir_emit_je(c, (uint32_t)ok, loop);
    return zc_w32_a64_result(c, desired, fp);
}

/* Compute desired bits from old bits for one CAS iteration. rhs is the
 * already-converted RHS temp (integer bits for int/pointer LHS, double
 * for float LHS, double for int LHS with floating RHS arithmetic). */
static int zc_atomic_compound_desired(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      ZeroCCASTNode *node, const TypeInfo *lhs_ti,
                                      int old_bits, int rhs, int scratch,
                                      bool lhs_float, bool rhs_float_arith,
                                      const TypeInfo *wide_ti) {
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
        if (wide_ti) {
            res_fp = zc_atomic_wide_step(c, old_fp, true, lhs_ti, rhs, wide_ti, op);
        } else switch (op) {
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
    if (wide_ti) {
        int r = zc_atomic_wide_step(c, old_val, false, lhs_ti, rhs, wide_ti, op);
        return lhs_ti->kind == TYPE_KIND_BOOL ? r : zc_atomic_mask_width(c, r, width);
    }
    if (rhs_float_arith) {
        int old_fp;
        if (zc_target_is_32bit(c) && width == 4 && type_is_unsigned(lhs_ti)) {
            old_fp = zc_emit_int_to_fp(c, old_val, lhs_ti, false);
        } else {
            old_fp = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)old_fp, (uint32_t)old_val);
        }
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
        int r = zc_emit_fp_to_int(c, res_fp, width, type_is_unsigned(lhs_ti));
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

/* Sprint 569: _Atomic _Complex float compound assignment as a width-8
 * CAS loop. The object is 8 bytes (two float parts, 8-aligned per
 * Sprint 524), so the existing OP_ATOMIC_CMPXCHG at width 8 is the
 * whole-object RMW on 64-bit targets: x86-64 lock cmpxchg, AArch64
 * ldaxr/stlxr, RISC-V64 lr.d/sc.d, both MC and asm-text twins (the
 * Sprint 539 backend completion). Each retry recomputes the desired
 * parts from the actual old bits in the double model, exactly the
 * Sprint 522 part arithmetic (Smith scaled division for /=), then
 * rounds the parts back to float through the scratch slot and CASes
 * the packed 8 bytes. The RHS parts are evaluated once, before the
 * loop; the LHS address is evaluated once. Result is the LHS address,
 * the address-form complex value the 522 path returns (so a chained
 * compound still targets the object). _Complex double/long double
 * stay on the 522 path: 16/32-byte CAS needs cmpxchg16b/casp pair
 * allocation (fixed rdx:rax/rcx:rbx on x86-64, even/odd pairs on
 * AArch64) plus a lock pool for RISC-V, none of which exists yet. */
static void zc_atomic_cx_parts(ZeroCCCompiler *c, int op,
                               int lr, int li, int rr, int ri,
                               int *out_r, int *out_i) {
    int r = zc_alloc_temp(c), i = zc_alloc_temp(c);
    if (op == TK_ADD_ASSIGN) {
        ir_emit_fadd(c, (uint32_t)r, (uint32_t)lr, (uint32_t)rr);
        ir_emit_fadd(c, (uint32_t)i, (uint32_t)li, (uint32_t)ri);
    } else if (op == TK_SUB_ASSIGN) {
        ir_emit_fsub(c, (uint32_t)r, (uint32_t)lr, (uint32_t)rr);
        ir_emit_fsub(c, (uint32_t)i, (uint32_t)li, (uint32_t)ri);
    } else if (op == TK_MUL_ASSIGN) {
        int p1 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)p1, (uint32_t)lr, (uint32_t)rr);
        int p2 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)p2, (uint32_t)li, (uint32_t)ri);
        ir_emit_fsub(c, (uint32_t)r, (uint32_t)p1, (uint32_t)p2);
        int p3 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)p3, (uint32_t)lr, (uint32_t)ri);
        int p4 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)p4, (uint32_t)li, (uint32_t)rr);
        ir_emit_fadd(c, (uint32_t)i, (uint32_t)p3, (uint32_t)p4);
    } else { /* TK_DIV_ASSIGN: Smith scaled division, as in the 522 path */
        int fab_br = zc_cx_fabs(c, rr);
        int fab_bi = zc_cx_fabs(c, ri);
        int ge = zc_alloc_temp(c);
        ir_emit_cmp(c, (uint32_t)fab_br, (uint32_t)fab_bi);
        ir_emit_cond_set(c, (uint32_t)ge, CC_GE);
        int qa1 = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)qa1, (uint32_t)li, (uint32_t)rr);
        int qa1b = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)qa1b, (uint32_t)qa1, (uint32_t)ri);
        int re_a = zc_alloc_temp(c); ir_emit_fadd(c, (uint32_t)re_a, (uint32_t)lr, (uint32_t)qa1b);
        int qa0 = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)qa0, (uint32_t)lr, (uint32_t)rr);
        int qa0b = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)qa0b, (uint32_t)qa0, (uint32_t)ri);
        int im_a = zc_alloc_temp(c); ir_emit_fsub(c, (uint32_t)im_a, (uint32_t)li, (uint32_t)qa0b);
        int da_m = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)da_m, (uint32_t)ri, (uint32_t)rr);
        int da_m2 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)da_m2, (uint32_t)da_m, (uint32_t)ri);
        int den_a = zc_alloc_temp(c); ir_emit_fadd(c, (uint32_t)den_a, (uint32_t)rr, (uint32_t)da_m2);
        int qb0a = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)qb0a, (uint32_t)lr, (uint32_t)ri);
        int qb0ab = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)qb0ab, (uint32_t)qb0a, (uint32_t)rr);
        int re_b = zc_alloc_temp(c); ir_emit_fadd(c, (uint32_t)re_b, (uint32_t)li, (uint32_t)qb0ab);
        int qb0b = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)qb0b, (uint32_t)li, (uint32_t)ri);
        int qb0bb = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)qb0bb, (uint32_t)qb0b, (uint32_t)rr);
        int im_b = zc_alloc_temp(c); ir_emit_fsub(c, (uint32_t)im_b, (uint32_t)qb0bb, (uint32_t)lr);
        int db_m = zc_alloc_temp(c); ir_emit_fdiv(c, (uint32_t)db_m, (uint32_t)rr, (uint32_t)ri);
        int db_m2 = zc_alloc_temp(c); ir_emit_fmul(c, (uint32_t)db_m2, (uint32_t)db_m, (uint32_t)rr);
        int den_b = zc_alloc_temp(c); ir_emit_fadd(c, (uint32_t)den_b, (uint32_t)ri, (uint32_t)db_m2);
        int num_r = zc_cx_fselect(c, ge, re_a, re_b);
        int num_i = zc_cx_fselect(c, ge, im_a, im_b);
        int den = zc_cx_fselect(c, ge, den_a, den_b);
        ir_emit_fdiv(c, (uint32_t)r, (uint32_t)num_r, (uint32_t)den);
        ir_emit_fdiv(c, (uint32_t)i, (uint32_t)num_i, (uint32_t)den);
    }
    *out_r = r;
    *out_i = i;
}

/* Sprint 574: call a zero_rt lock-pool helper with the object
 * address. The prototype is registered on first use, like the
 * memcpy call in lvalue.c; the symbol lives in
 * zero_rt/complex/complex.c (host-compiled for the JIT, per-target
 * in every zero_rt archive). */
static void zc_atomic_lock_call(ZeroCCCompiler *c, const char *name, int addr) {
    if (!zero_cc_find_function(c, name) && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
        memset(fn, 0, sizeof(*fn));
        snprintf(fn->name, sizeof(fn->name), "%s", name);
        fn->is_prototype = true;
    }
    ir_emit_call(c, name);
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 1;
        li->temp_src1 = (uint32_t)addr;
        li->imm = 0x000000FF;
        li->cond = 0;
        li->width = 0;
    }
}

static bool zc_assign_atomic_complex(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                           ZeroCCASTNode *node, const TypeInfo *lhs_ti,
                                           int *res) {
    int op = node->aux.op;
    if (op != TK_ADD_ASSIGN && op != TK_SUB_ASSIGN &&
        op != TK_MUL_ASSIGN && op != TK_DIV_ASSIGN) return false;
    const TypeInfo *el = lhs_ti->details.array.base;
    if (!el || (el->kind != TYPE_KIND_FLOAT && el->kind != TYPE_KIND_DOUBLE) ||
        el->is_decimal || el->is_float128)
        return false;
    size_t elsz = type_size(el); /* 4 float, 8 double, 16 long double */
    if (elsz != 4 && elsz != 8 && elsz != 16) return false;
    if (zc_target_slot_size(c) < 8) return false; /* 32-bit: plain, as 64-bit atomics */
    /* Mechanism: float = width-8 CAS; double = 128-bit CAS where the
     * backend has one (x86-64 cmpxchg16b, AArch64 ldaxp/stlxp),
     * lock pool on RISC-V64 (no 128-bit CAS in the base A extension);
     * long double (32-byte object) = lock pool everywhere. */
    bool use_cas128 = elsz == 8 &&
        (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64);
    bool use_lock = elsz == 16 || (elsz == 8 && !use_cas128);
    ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
    bool rhs_cx = rhs_ti && rhs_ti->kind == TYPE_KIND_COMPLEX;
    if (!rhs_cx && rhs_node && rhs_node->tag == NODE_IDENT) {
        ZeroCCSym *rs = zero_cc_find_local(c, rhs_node->s.str);
        if (rs && zero_cc_type_is_complex(&rs->type)) rhs_cx = true;
        else {
            ZeroCCGlobalVar *rg = find_global_var(c, rhs_node->s.str);
            if (rg && zero_cc_type_is_complex(&rg->type)) rhs_cx = true;
        }
    }
    const TypeInfo *rel = rhs_cx && rhs_ti ? rhs_ti->details.array.base : NULL;
    size_t resz = rel ? type_size(rel) : 8;
    bool rhs_fp = rel ? type_is_floating(rel) : true;
    if (rhs_cx && !rhs_fp && resz > 8) return false; /* wide integer complex: 522 path */

    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (addr == TEMP_NONE) return false;
    if (zc_ext80_exp_type(c, el)) {
        int rhs = zc_ext80_complex_operand(c, arena, node->right);
        zc_atomic_lock_call(c, "__zc_atomic_lock_acquire", addr);
        *res = zc_ext80_complex_binop(c, addr, rhs, op);
        zc_emit_mem_copy(c, *res, addr, 32);
        zc_atomic_lock_call(c, "__zc_atomic_lock_release", addr);
        c->expr.is_float = 0;
        return true;
    }
    int rr = zc_alloc_temp(c), ri = zc_alloc_temp(c);
    if (rhs_cx) {
        int rhs_addr = lower_expr(c, arena, node->right);
        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)resz);
        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rhs_addr, o2);
        if (rhs_fp) {
            if (zc_rv_cx_quad_storage(c, resz) || resz == 16) {
                rr = zc_cx_load_fp_part(c, rhs_addr, resz, zc_cx_elem_half_ti(rel));
                ri = zc_cx_load_fp_part(c, a2, resz, zc_cx_elem_half_ti(rel));
            } else if (resz == 4) {
                ir_emit_vloadss(c, (uint32_t)rr, (uint32_t)rhs_addr);
                ir_emit_vloadss(c, (uint32_t)ri, (uint32_t)a2);
            } else {
                ir_emit_vloadsd(c, (uint32_t)rr, (uint32_t)rhs_addr);
                ir_emit_vloadsd(c, (uint32_t)ri, (uint32_t)a2);
            }
        } else {
            if (resz == 1) { ir_emit_load_byte(c, rr, rhs_addr); ir_emit_load_byte(c, ri, a2); }
            else if (resz == 2) { ir_emit_load_16(c, rr, rhs_addr); ir_emit_load_16(c, ri, a2); }
            else if (resz == 4) { ir_emit_load_32(c, rr, rhs_addr); ir_emit_load_32(c, ri, a2); }
            else { ir_emit_deref(c, rr, rhs_addr); ir_emit_deref(c, ri, a2); }
            if (rel) {
                lower_extend_narrow(c, rr, rel);
                lower_extend_narrow(c, ri, rel);
            }
            int fr = zc_alloc_temp(c), fi = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)fr, (uint32_t)rr);
            ir_emit_cvtsi2sd(c, (uint32_t)fi, (uint32_t)ri);
            rr = fr; ri = fi;
        }
    } else {
        ZcExprVal rval = lower_expr_val(c, arena, node->right);
        if (zc_ti_is_quad(c, rhs_ti)) {
            int d = zc_emit_f128_to_double(c, rval.temp);
            ir_emit_fmov(c, (uint32_t)rr, (uint32_t)d);
        } else if (rval.is_float) {
            ir_emit_fmov(c, (uint32_t)rr, (uint32_t)rval.temp);
        } else {
            ir_emit_cvtsi2sd(c, (uint32_t)rr, (uint32_t)rval.temp);
        }
        ir_emit_fmov_imm(c, (uint32_t)ri, (int64_t)zc_rodata_double_offset(c, 0.0));
    }

    if (use_lock) {
        /* Lock-pool RMW: acquire, plain part load/compute/store in the
         * double model, release. No user code runs inside, so the
         * non-reentrant hashed lock cannot self-deadlock. */
        zc_atomic_lock_call(c, "__zc_atomic_lock_acquire", addr);
        int addr_i = zc_alloc_temp(c);
        int eo = zc_alloc_temp(c); ir_emit_mov_imm(c, eo, (int32_t)elsz);
        ir_emit_add(c, addr_i, addr, eo);
        int lr = zc_alloc_temp(c), li = zc_alloc_temp(c);
        if (zc_rv_cx_quad_storage(c, elsz)) {
            lr = zc_cx_load_fp_part(c, addr, elsz, 0);
            li = zc_cx_load_fp_part(c, addr_i, elsz, 0);
        } else if (elsz == 4) {
            ir_emit_vloadss(c, (uint32_t)lr, (uint32_t)addr);
            ir_emit_vloadss(c, (uint32_t)li, (uint32_t)addr_i);
        } else {
            ir_emit_vloadsd(c, (uint32_t)lr, (uint32_t)addr);
            ir_emit_vloadsd(c, (uint32_t)li, (uint32_t)addr_i);
        }
        int out_r, out_i;
        zc_atomic_cx_parts(c, op, lr, li, rr, ri, &out_r, &out_i);
        if (zc_rv_cx_quad_storage(c, elsz)) {
            zc_cx_store_fp_part(c, addr, out_r, elsz, 0);
            zc_cx_store_fp_part(c, addr_i, out_i, elsz, 0);
        } else if (elsz == 4) {
            ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)out_r);
            ir_emit_vstoress(c, (uint32_t)addr_i, (uint32_t)out_i);
        } else {
            ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)out_r);
            ir_emit_vstoresd(c, (uint32_t)addr_i, (uint32_t)out_i);
        }
        zc_atomic_lock_call(c, "__zc_atomic_lock_release", addr);
        c->expr.is_float = 0;
        *res = addr;
        return true;
    }

    /* Bitcast scratch: fixed frame slot, never alloca (see scalar path). */
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int scratch = zc_alloc_temp(c);
    ir_emit_lea(c, scratch, BE(c)->fp_reg, -c->loc.stack_frame);
    int scratch_i = zc_alloc_temp(c);
    int part_off = zc_alloc_temp(c); ir_emit_mov_imm(c, part_off, elsz == 4 ? 4 : 8);
    ir_emit_add(c, scratch_i, scratch, part_off);

    if (use_cas128) {
        int old128 = zc_alloc_temp(c);
        ir_emit_load128(c, old128, addr);
        uint16_t loop = c->ir.next_label++;
        uint16_t done = c->ir.next_label++;
        ir_emit_label(c, loop);
        int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, old128);
        int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, old128);
        ir_emit_store_64(c, (uint32_t)lo, (uint32_t)scratch);
        ir_emit_store_64(c, (uint32_t)hi, (uint32_t)scratch_i);
        int lr = zc_alloc_temp(c), li = zc_alloc_temp(c);
        ir_emit_vloadsd(c, (uint32_t)lr, (uint32_t)scratch);
        ir_emit_vloadsd(c, (uint32_t)li, (uint32_t)scratch_i);
        int out_r, out_i;
        zc_atomic_cx_parts(c, op, lr, li, rr, ri, &out_r, &out_i);
        ir_emit_vstoresd(c, (uint32_t)scratch, (uint32_t)out_r);
        ir_emit_vstoresd(c, (uint32_t)scratch_i, (uint32_t)out_i);
        int desired128 = zc_alloc_temp(c);
        ir_emit_load128(c, desired128, scratch);
        int actual128 = zc_alloc_temp(c);
        ir_emit_atomic_cmpxchg(c, actual128, addr, old128, desired128, 16);
        int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, actual128);
        int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, actual128);
        int dlo = zc_alloc_temp(c);
        ir_emit_cmp(c, alo, lo);
        ir_emit_cond_set(c, dlo, CC_NE);
        int dhi = zc_alloc_temp(c);
        ir_emit_cmp(c, ahi, hi);
        ir_emit_cond_set(c, dhi, CC_NE);
        int diff = zc_alloc_temp(c);
        ir_emit_or(c, diff, dlo, dhi);
        ir_emit_je(c, (uint32_t)diff, done);
        ir_emit_mov128(c, old128, actual128);
        ir_emit_jmp(c, loop);
        ir_emit_label(c, done);
        c->expr.is_float = 0;
        *res = addr;
        return true;
    }

    int old_bits = zc_alloc_temp(c);
    ir_emit_deref(c, old_bits, addr);
    uint16_t loop = c->ir.next_label++;
    uint16_t done = c->ir.next_label++;
    ir_emit_label(c, loop);
    ir_emit_store_64(c, (uint32_t)old_bits, (uint32_t)scratch);
    int lr = zc_alloc_temp(c), li = zc_alloc_temp(c);
    ir_emit_vloadss(c, (uint32_t)lr, (uint32_t)scratch);
    ir_emit_vloadss(c, (uint32_t)li, (uint32_t)scratch_i);
    int out_r, out_i;
    zc_atomic_cx_parts(c, op, lr, li, rr, ri, &out_r, &out_i);
    ir_emit_vstoress(c, (uint32_t)scratch, (uint32_t)out_r);
    ir_emit_vstoress(c, (uint32_t)scratch_i, (uint32_t)out_i);
    int desired_bits = zc_alloc_temp(c);
    ir_emit_deref(c, desired_bits, scratch);
    int actual = zc_alloc_temp(c);
    ir_emit_atomic_cmpxchg(c, actual, addr, old_bits, desired_bits, 8);
    int diff = zc_alloc_temp(c);
    ir_emit_cmp(c, actual, old_bits);
    ir_emit_cond_set(c, diff, CC_NE);
    ir_emit_je(c, (uint32_t)diff, done);
    ir_emit_mov_reg(c, old_bits, actual);
    ir_emit_jmp(c, loop);
    ir_emit_label(c, done);
    c->expr.is_float = 0;
    *res = addr;
    return true;
}

/* Compound RMW; node->right == AST_NULL means "by one" (++/--). old_out,
 * when set, receives the value the update replaced. */
static bool zc_atomic_compound_core(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                    ZeroCCASTNode *node, ZeroCCASTNode *left_node,
                                    int *res, int *old_out) {
    int op = node->aux.op;
    if (op == TK_ASSIGN || op == '=') return false;
    if (!left_node || (left_node->flags & NODE_MEMBER_IS_BITFIELD)) return false;
    TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
    if (!lhs_ti || !(lhs_ti->modifiers & TYPE_MOD_ATOMIC)) return false;
    if (lhs_ti->kind == TYPE_KIND_COMPLEX)
        return zc_assign_atomic_complex(c, arena, node, lhs_ti, res);
    if (lhs_ti->is_decimal || lhs_ti->is_long_double || lhs_ti->is_float128) return false;
    bool lhs_float = type_is_floating(lhs_ti);
    if (!lhs_float && !type_is_integer(lhs_ti) && !type_is_pointer(lhs_ti) &&
        lhs_ti->kind != TYPE_KIND_BOOL && lhs_ti->kind != TYPE_KIND_ENUM) return false;
    if (lhs_float && op != TK_ADD_ASSIGN && op != TK_SUB_ASSIGN &&
        op != TK_MUL_ASSIGN && op != TK_DIV_ASSIGN) return false;
    size_t width = type_size(lhs_ti);
    if (width != 1 && width != 2 && width != 4 && width != 8) return false;
    ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
    const TypeInfo *wide_ti = zc_atomic_wide_type(c, rhs_ti) &&
        (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
         op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN) ? rhs_ti : NULL;
    if (width == 8 && zc_target_is_32bit(c)) {
        if (!wide_ti) return zc_w32_a64_compound(c, arena, node, lhs_ti, res, old_out);
        int obj = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (obj == TEMP_NONE) return false;
        int value = zc_atomic_wide_operand(c, arena, node->right);
        *res = zc_atomic_wide_a64(c, obj, lhs_ti, value, wide_ti, op);
        return true;
    }
    if (width > (size_t)zc_target_slot_size(c)) return false;
    if (rhs_ti && rhs_ti->kind == TYPE_KIND_COMPLEX) return false;

    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (addr == TEMP_NONE) return false;
    ZcExprVal rval = {0};
    if (wide_ti) rval.temp = zc_atomic_wide_operand(c, arena, node->right);
    else if (rhs_node) rval = lower_expr_val(c, arena, node->right);
    else {
        rval.temp = zc_alloc_temp(c);
        ir_emit_mov_imm(c, rval.temp, 1);
        if (lhs_float) {
            int one_f = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)one_f, (uint32_t)rval.temp);
            rval.temp = one_f;
            rval.is_float = true;
        }
    }
    int rhs = rval.temp;
    bool rhs_float_arith = !lhs_float && (rval.is_float || wide_ti) &&
        (op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
         op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN);
    if (lhs_float) {
        if (!rval.is_float && !wide_ti)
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
        if (old_out) { lower_extend_narrow(c, old_temp, lhs_ti); *old_out = old_temp; }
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
    if (cas_width < 4) old_word = zc_atomic_mask_width(c, old_word, cas_width);
    uint16_t loop = c->ir.next_label++;
    uint16_t done = c->ir.next_label++;
    ir_emit_label(c, loop);
    int old_bits = old_word;
    if (masked_word) {
        int sh = zc_alloc_temp(c);
        ir_emit_shr(c, sh, old_word, shift);
        old_bits = zc_atomic_mask_width(c, sh, width);
    }
    /* The arithmetic extends its input in place, so it gets a copy:
     * old_word must stay what the CAS compares. */
    if (!masked_word) {
        old_bits = zc_alloc_temp(c);
        ir_emit_mov_reg(c, old_bits, old_word);
    }
    /* On a 64-bit target the first load and the CAS need not extend a
     * 32-bit word the same way. */
    bool wide_slot_word = cas_width == 4 && zc_target_slot_size(c) == 8;
    if (wide_slot_word && !masked_word && !lhs_float)
        lower_extend_narrow(c, old_bits, lhs_ti);
    int desired_bits = zc_atomic_compound_desired(c, arena, node, lhs_ti,
                                                  old_bits, rhs, scratch,
                                                  lhs_float, rhs_float_arith, wide_ti);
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
    if (cas_width < 4) actual = zc_atomic_mask_width(c, actual, cas_width);
    int diff = zc_alloc_temp(c);
    int cas_seen = actual, cas_expected = old_word;
    if (wide_slot_word) {
        /* Compare only the 32 bits the CAS compared. */
        cas_seen = zc_alloc_temp(c);
        ir_emit_mov_reg(c, cas_seen, actual);
        ir_emit_sext(c, cas_seen, 4);
        cas_expected = zc_alloc_temp(c);
        ir_emit_mov_reg(c, cas_expected, old_word);
        ir_emit_sext(c, cas_expected, 4);
    }
    ir_emit_cmp(c, cas_seen, cas_expected);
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
        if (old_out) {
            if (width == 4) ir_emit_store_32(c, (uint32_t)old_bits, (uint32_t)scratch);
            else ir_emit_store_64(c, (uint32_t)old_bits, (uint32_t)scratch);
            *old_out = zc_alloc_temp(c);
            if (width == 4) ir_emit_vloadss(c, (uint32_t)*old_out, (uint32_t)scratch);
            else ir_emit_vloadsd(c, (uint32_t)*old_out, (uint32_t)scratch);
        }
        c->expr.is_float = 1;
        *res = res_fp;
    } else {
        if (old_out) { lower_extend_narrow(c, old_bits, lhs_ti); *old_out = old_bits; }
        int r = desired_bits;
        lower_extend_narrow(c, r, lhs_ti);
        c->expr.is_float = 0;
        *res = r;
    }
    return true;
}

bool zc_assign_atomic_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                               ZeroCCASTNode *node, ZeroCCASTNode *left_node, int *res) {
    return zc_atomic_compound_core(c, arena, node, left_node, res, NULL);
}

/* Sprint 1396: ++/-- on any scalar _Atomic lvalue is the same atomic RMW. */
bool zc_incdec_atomic(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                      ZeroCCASTNode *operand, int *res) {
    TypeInfo *ti = ast_node_get_typeinfo(c, operand);
    if (!ti || !(ti->modifiers & TYPE_MOD_ATOMIC) || (ti->modifiers & TYPE_MOD_CONST) ||
        ti->kind == TYPE_KIND_COMPLEX || ti->is_half || ti->is_bf16) return false;
    ZeroCCASTNode by_one = *node;
    by_one.aux.op = node->aux.op == TK_INC ? TK_ADD_ASSIGN : TK_SUB_ASSIGN;
    by_one.right = AST_NULL;
    int updated = TEMP_NONE, old = TEMP_NONE;
    bool postfix = (node->flags & 1) != 0;
    if (!zc_atomic_compound_core(c, arena, &by_one, operand, &updated, postfix ? &old : NULL))
        return false;
    *res = postfix ? old : updated;
    return true;
}


/* Sprint 579: plain atomic load/store of wide _Complex objects.
 * Compound assignment got CAS128/lock-pool RMWs in 574, but a plain
 * read (address-form: consumers load parts separately) or plain
 * store (part stores) could still tear against a compound writer,
 * and __atomic_load_n/store_n on a 16/32-byte complex object fell
 * back to width 4. These helpers route the whole object through
 * the same mechanism per target: float = width-8 xchg/CAS,
 * double = CAS128 on x86-64/AArch64 and lock pool on RISC-V64,
 * long double = lock pool. 32-bit targets keep plain lowering,
 * matching the compound exclusion. */
bool zc_atomic_cx_wide(ZeroCCCompiler *c, size_t elsz) {
    return zc_target_slot_size(c) >= 8 &&
           (elsz == 4 || elsz == 8 || elsz == 16);
}

static bool zc_atomic_cx_use_cas128(ZeroCCCompiler *c, size_t elsz) {
    return elsz == 8 &&
           (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64);
}

static int zc_atomic_cx_slot(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 32;
    int slot = zc_alloc_temp(c);
    ir_emit_lea(c, slot, BE(c)->fp_reg, -c->loc.stack_frame);
    return slot;
}

static void zc_atomic_cx_copy(ZeroCCCompiler *c, int src, int dst, size_t elsz) {
    size_t total = elsz * 2;
    for (size_t off = 0; off < total; off += 8) {
        int sa = src, da = dst;
        if (off) {
            int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, (int32_t)off);
            sa = zc_alloc_temp(c); ir_emit_add(c, sa, src, o);
            int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)off);
            da = zc_alloc_temp(c); ir_emit_add(c, da, dst, o2);
        }
        int v = zc_alloc_temp(c);
        ir_emit_deref(c, v, sa);
        ir_emit_store_64(c, (uint32_t)v, (uint32_t)da);
    }
}

/* Atomic snapshot: returns address of a frame slot holding a
 * consistent copy of the object at addr. */
int zc_atomic_cx_snapshot(ZeroCCCompiler *c, int addr, size_t elsz) {
    int slot = zc_atomic_cx_slot(c);
    if (elsz == 4) {
        int v = zc_alloc_temp(c);
        ir_emit_deref(c, v, addr);
        ir_emit_store_64(c, (uint32_t)v, (uint32_t)slot);
        return slot;
    }
    if (zc_atomic_cx_use_cas128(c, elsz)) {
        /* One CAS128 returns the consistent old 128 bits even on
         * mismatch; on match it rewrites the same value. */
        int expected = zc_alloc_temp(c);
        ir_emit_load128(c, expected, addr);
        int actual = zc_alloc_temp(c);
        ir_emit_atomic_cmpxchg(c, actual, addr, expected, expected, 16);
        ir_emit_store128(c, actual, slot);
        return slot;
    }
    zc_atomic_lock_call(c, "__zc_atomic_lock_acquire", addr);
    zc_atomic_cx_copy(c, addr, slot, elsz);
    zc_atomic_lock_call(c, "__zc_atomic_lock_release", addr);
    return slot;
}

/* Atomic whole-object store from src_addr; when old_slot is
 * non-NULL it receives a frame slot holding the previous value
 * (exchange semantics). */
int zc_atomic_cx_store(ZeroCCCompiler *c, int addr, int src_addr,
                       size_t elsz, bool want_old) {
    int old_slot = want_old ? zc_atomic_cx_slot(c) : TEMP_NONE;
    if (elsz == 4) {
        int v = zc_alloc_temp(c);
        ir_emit_deref(c, v, src_addr);
        int old = zc_alloc_temp(c);
        ir_emit_atomic_xchg(c, old, addr, v, 8);
        if (want_old) ir_emit_store_64(c, (uint32_t)old, (uint32_t)old_slot);
        return old_slot;
    }
    if (zc_atomic_cx_use_cas128(c, elsz)) {
        int desired = zc_alloc_temp(c);
        ir_emit_load128(c, desired, src_addr);
        int expected = zc_alloc_temp(c);
        ir_emit_load128(c, expected, addr);
        uint16_t loop = c->ir.next_label++;
        uint16_t done = c->ir.next_label++;
        ir_emit_label(c, loop);
        int actual = zc_alloc_temp(c);
        ir_emit_atomic_cmpxchg(c, actual, addr, expected, desired, 16);
        int elo = zc_alloc_temp(c); ir_emit_lo128(c, elo, expected);
        int ehi = zc_alloc_temp(c); ir_emit_hi128(c, ehi, expected);
        int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, actual);
        int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, actual);
        int dlo = zc_alloc_temp(c);
        ir_emit_cmp(c, alo, elo);
        ir_emit_cond_set(c, dlo, CC_NE);
        int dhi = zc_alloc_temp(c);
        ir_emit_cmp(c, ahi, ehi);
        ir_emit_cond_set(c, dhi, CC_NE);
        int diff = zc_alloc_temp(c);
        ir_emit_or(c, diff, dlo, dhi);
        ir_emit_je(c, (uint32_t)diff, done);
        ir_emit_mov128(c, expected, actual);
        ir_emit_jmp(c, loop);
        ir_emit_label(c, done);
        if (want_old) ir_emit_store128(c, actual, old_slot);
        return old_slot;
    }
    zc_atomic_lock_call(c, "__zc_atomic_lock_acquire", addr);
    if (want_old) zc_atomic_cx_copy(c, addr, old_slot, elsz);
    zc_atomic_cx_copy(c, src_addr, addr, elsz);
    zc_atomic_lock_call(c, "__zc_atomic_lock_release", addr);
    return old_slot;
}

/* Plain assignment to an _Atomic _Complex object: evaluate RHS
 * parts once (double model, as compound), materialize at the
 * destination width in a frame slot, whole-object atomic store.
 * Result is the LHS address (address-form complex value). */
bool zc_assign_atomic_plain(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            ZeroCCASTNode *node, ZeroCCASTNode *left_node,
                            int *res) {
    if (!left_node || (left_node->flags & NODE_MEMBER_IS_BITFIELD)) return false;
    TypeInfo *lhs_ti = ast_node_get_typeinfo(c, left_node);
    if (!lhs_ti || !(lhs_ti->modifiers & TYPE_MOD_ATOMIC)) return false;
    if (zc_w32_a64_object(c, lhs_ti)) {
        /* Sprint 1406: one atomic exchange instead of two word stores. */
        bool fp = type_is_floating(lhs_ti);
        int obj = zero_cc_lower_lvalue_addr(c, arena, node->left);
        if (obj == TEMP_NONE) return false;
        int value = zc_w32_a64_operand(c, arena, node->right, fp);
        (void)zc_w32_a64_rmw(c, obj, value, ZC_A64_XCHG);
        *res = zc_w32_a64_result(c, value, fp);
        return true;
    }
    if (lhs_ti->kind != TYPE_KIND_COMPLEX) return false;
    const TypeInfo *el = lhs_ti->details.array.base;
    if (!el || (el->kind != TYPE_KIND_FLOAT && el->kind != TYPE_KIND_DOUBLE) ||
        el->is_decimal || el->is_float128)
        return false;
    size_t elsz = type_size(el);
    if (!zc_atomic_cx_wide(c, elsz)) return false;
    ZeroCCASTNode *rhs_node = (node->right != AST_NULL) ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rhs_ti = rhs_node ? ast_node_get_typeinfo(c, rhs_node) : NULL;
    bool rhs_cx = rhs_ti && rhs_ti->kind == TYPE_KIND_COMPLEX;
    const TypeInfo *rel = rhs_cx && rhs_ti ? rhs_ti->details.array.base : NULL;
    size_t resz = rel ? type_size(rel) : 8;
    bool rhs_fp = rel ? type_is_floating(rel) : true;
    if (rhs_cx && !rhs_fp && resz > 8) return false;

    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (addr == TEMP_NONE) return false;
    if (zc_ext80_exp_type(c, el)) {
        *res = zc_ext80_complex_operand(c, arena, node->right);
        zc_atomic_cx_store(c, addr, *res, 16, false);
        c->expr.is_float = 0;
        return true;
    }
    int rr = zc_alloc_temp(c), ri = zc_alloc_temp(c);
    if (rhs_cx) {
        int rhs_addr = lower_expr(c, arena, node->right);
        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)resz);
        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, rhs_addr, o2);
        if (rhs_fp) {
            if (resz == 16) {
                rr = zc_cx_load_fp_part(c, rhs_addr, resz, zc_cx_elem_half_ti(rel));
                ri = zc_cx_load_fp_part(c, a2, resz, zc_cx_elem_half_ti(rel));
            } else if (resz == 4) {
                ir_emit_vloadss(c, (uint32_t)rr, (uint32_t)rhs_addr);
                ir_emit_vloadss(c, (uint32_t)ri, (uint32_t)a2);
            } else {
                ir_emit_vloadsd(c, (uint32_t)rr, (uint32_t)rhs_addr);
                ir_emit_vloadsd(c, (uint32_t)ri, (uint32_t)a2);
            }
        } else {
            if (resz == 1) { ir_emit_load_byte(c, rr, rhs_addr); ir_emit_load_byte(c, ri, a2); }
            else if (resz == 2) { ir_emit_load_16(c, rr, rhs_addr); ir_emit_load_16(c, ri, a2); }
            else if (resz == 4) { ir_emit_load_32(c, rr, rhs_addr); ir_emit_load_32(c, ri, a2); }
            else { ir_emit_deref(c, rr, rhs_addr); ir_emit_deref(c, ri, a2); }
            if (rel) {
                lower_extend_narrow(c, rr, rel);
                lower_extend_narrow(c, ri, rel);
            }
            int fr = zc_alloc_temp(c), fi = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)fr, (uint32_t)rr);
            ir_emit_cvtsi2sd(c, (uint32_t)fi, (uint32_t)ri);
            rr = fr; ri = fi;
        }
    } else {
        ZcExprVal rval = lower_expr_val(c, arena, node->right);
        if (zc_ti_is_quad(c, rhs_ti)) {
            int d = zc_emit_f128_to_double(c, rval.temp);
            ir_emit_fmov(c, (uint32_t)rr, (uint32_t)d);
        } else if (rval.is_float) {
            ir_emit_fmov(c, (uint32_t)rr, (uint32_t)rval.temp);
        } else {
            ir_emit_cvtsi2sd(c, (uint32_t)rr, (uint32_t)rval.temp);
        }
        ir_emit_fmov_imm(c, (uint32_t)ri, (int64_t)zc_rodata_double_offset(c, 0.0));
    }
    int slot = zc_atomic_cx_slot(c);
    {
        /* Zero padding halves (LD stride 16) for CAS compare. */
        int zero = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zero, 0);
        for (int off = 0; off < 32; off += 8) {
            int a = slot;
            if (off) {
                int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, off);
                a = zc_alloc_temp(c); ir_emit_add(c, a, slot, o);
            }
            ir_emit_store_64(c, (uint32_t)zero, (uint32_t)a);
        }
    }
    int slot_i = zc_alloc_temp(c);
    int eo = zc_alloc_temp(c); ir_emit_mov_imm(c, eo, (int32_t)elsz);
    ir_emit_add(c, slot_i, slot, eo);
    if (elsz == 4) {
        ir_emit_vstoress(c, (uint32_t)slot, (uint32_t)rr);
        ir_emit_vstoress(c, (uint32_t)slot_i, (uint32_t)ri);
    } else {
        ir_emit_vstoresd(c, (uint32_t)slot, (uint32_t)rr);
        ir_emit_vstoresd(c, (uint32_t)slot_i, (uint32_t)ri);
    }
    zc_atomic_cx_store(c, addr, slot, elsz, false);
    c->expr.is_float = 0;
    *res = addr;
    return true;
}

void zc_atomic_cx_copy_pub(ZeroCCCompiler *c, int src, int dst, size_t elsz) {
    zc_atomic_cx_copy(c, src, dst, elsz);
}

/* Lock-pool whole-object CAS: returns old-value slot, sets
 * *bool_temp to success. Caller handles expected writeback. */
int zc_atomic_cx_cas_lock(ZeroCCCompiler *c, int addr, int exp_addr,
                          int des_addr, size_t elsz, int *bool_temp) {
    int old_slot = zc_atomic_cx_slot(c);
    zc_atomic_lock_call(c, "__zc_atomic_lock_acquire", addr);
    zc_atomic_cx_copy(c, addr, old_slot, elsz);
    /* Byte-compare old vs expected, accumulate mismatch. */
    int diff = zc_alloc_temp(c);
    ir_emit_mov_imm(c, diff, 0);
    /* Compare the value halves only: long-double padding bytes in
     * the expected object are unspecified and must not fail CAS. */
    for (size_t off = 0; off < elsz * 2; off += elsz) {
        int oa = old_slot, ea = exp_addr;
        if (off) {
            int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, (int32_t)off);
            oa = zc_alloc_temp(c); ir_emit_add(c, oa, old_slot, o);
            int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)off);
            ea = zc_alloc_temp(c); ir_emit_add(c, ea, exp_addr, o2);
        }
        int ov = zc_alloc_temp(c); ir_emit_deref(c, ov, oa);
        int ev = zc_alloc_temp(c); ir_emit_deref(c, ev, ea);
        int x = zc_alloc_temp(c); ir_emit_xor(c, x, ov, ev);
        int nd = zc_alloc_temp(c); ir_emit_or(c, nd, diff, x);
        diff = nd;
    }
    int eq = zc_alloc_temp(c);
    int zero = zc_alloc_temp(c); ir_emit_mov_imm(c, zero, 0);
    ir_emit_cmp(c, diff, zero);
    ir_emit_cond_set(c, eq, CC_EQ);
    *bool_temp = eq;
    /* Conditional store: branch over the copy when mismatched. */
    uint16_t skip = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)eq, skip);
    zc_atomic_cx_copy(c, des_addr, addr, elsz);
    ir_emit_label(c, skip);
    zc_atomic_lock_call(c, "__zc_atomic_lock_release", addr);
    return old_slot;
}
