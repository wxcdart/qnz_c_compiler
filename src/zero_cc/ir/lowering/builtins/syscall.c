/* AST Lowering - syscall builtins (Sprint 378, from lowering/builtins/g3.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/builtins/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/ir/lowering/builtins/sve_pred.h"


/* Wide aggregates use a pointer-only runtime ABI. Read all operands once,
 * in normal lowering order, including weak and memory-order expressions.
 * The locked implementation may strengthen weak and relaxed operations. */
static int zc_lower_wide_atomic(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                               ZCAtomicKind kind, ASTRef first, int obj, size_t size) {
    int args[4];
    args[0] = obj;
    args[1] = lower_expr(c, arena, first);
    ASTRef rest = zero_cc_ast_get(arena, first)->next;
    bool third_ptr = kind == ZC_AT_EXCHANGE || kind == ZC_AT_CAS_BOOL;
    if (third_ptr) {
        args[2] = lower_expr(c, arena, rest);
        rest = zero_cc_ast_get(arena, rest)->next;
    }
    for (; rest != AST_NULL; rest = zero_cc_ast_get(arena, rest)->next)
        (void)lower_expr(c, arena, rest);
    int bytes = zc_alloc_temp(c);
    ir_emit_mov_imm(c, bytes, (int64_t)size);
    args[3] = bytes;
    if (!third_ptr) args[2] = bytes;
    const char *helper = kind == ZC_AT_LOAD ? "__zc_wide_atomic_load"
                       : kind == ZC_AT_STORE ? "__zc_wide_atomic_store"
                       : kind == ZC_AT_EXCHANGE ? "__zc_wide_atomic_exchange"
                       : "__zc_wide_atomic_compare_exchange";
    zc_emit_rt_call_4int(c, helper, args);
    int result = zc_alloc_temp(c);
    if (kind == ZC_AT_CAS_BOOL) ir_emit_mov_reg(c, result, VREG_0);
    else ir_emit_mov_imm(c, result, 0);
    return result;
}

/* Sprint 1402: the _n / __sync forms on a 64-bit object, 32-bit target. */
static int zc_atomic_ilp32_i64(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZCAtomicKind kind,
                               ASTRef a0, ASTRef a1, ASTRef a2, bool fp) {
    int obj = lower_expr(c, arena, a0);
    int op = ZC_A64_XCHG;
    switch (kind) {
    case ZC_AT_LOAD:      op = ZC_A64_LOAD; break;
    case ZC_AT_FETCH_ADD: case ZC_AT_ADD_FETCH: op = ZC_A64_ADD; break;
    case ZC_AT_FETCH_SUB: case ZC_AT_SUB_FETCH: op = ZC_A64_SUB; break;
    case ZC_AT_FETCH_AND: case ZC_AT_AND_FETCH: op = ZC_A64_AND; break;
    case ZC_AT_FETCH_OR:  case ZC_AT_OR_FETCH:  op = ZC_A64_OR; break;
    case ZC_AT_FETCH_XOR: case ZC_AT_XOR_FETCH: op = ZC_A64_XOR; break;
    default: break;
    }
    if (kind == ZC_AT_ADD_FETCH || kind == ZC_AT_SUB_FETCH || kind == ZC_AT_AND_FETCH ||
        kind == ZC_AT_OR_FETCH || kind == ZC_AT_XOR_FETCH)
        op |= ZC_A64_NEW;

    if (kind == ZC_AT_CAS_OLD || kind == ZC_AT_CAS_BOOL_SYNC) {
        int exp = zc_w32_a64_operand(c, arena, a1, fp);
        int des = zc_w32_a64_operand(c, arena, a2, fp);
        int ok = zc_w32_a64_cas(c, obj, exp, des);
        if (kind == ZC_AT_CAS_OLD) return zc_w32_a64_result(c, exp, fp);
        c->expr.is_float = 0;
        c->expr.is_64 = 0;
        return ok;
    }
    if (kind == ZC_AT_CAS_BOOL) {
        int exp = lower_expr(c, arena, a1);
        int des = zc_w32_a64_operand(c, arena, a2, fp);
        int ok = zc_w32_a64_cas(c, obj, exp, des);
        c->expr.is_float = 0;
        c->expr.is_64 = 0;
        return ok;
    }
    int value = (kind == ZC_AT_LOAD || kind == ZC_AT_STORE_0)
                    ? zc_w32_a64_const(c, 0, false)
                    : zc_w32_a64_operand(c, arena, a1, fp);
    return zc_w32_a64_result(c, zc_w32_a64_rmw(c, obj, value, op), fp);
}

/* Sprint 539: float/double atomic builtins. The value operand of
 * __atomic_exchange_n/__atomic_store_n and the desired operand of
 * the CAS builtins arrive in an FP register, and load/exchange
 * results must return in one; the atomic ops themselves work on
 * the integer bit pattern. Bitcast through a fixed frame slot
 * (same shape as atomic compound assignment in assign.c). */
static int zc_atomic_fp_scratch(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int scratch = zc_alloc_temp(c);
    ir_emit_lea(c, scratch, BE(c)->fp_reg, -c->loc.stack_frame);
    return scratch;
}
static int zc_atomic_fp_to_bits(ZeroCCCompiler *c, int fp_temp, int width) {
    int scratch = zc_atomic_fp_scratch(c);
    if (width == 4) ir_emit_vstoress(c, (uint32_t)scratch, (uint32_t)fp_temp);
    else ir_emit_vstoresd(c, (uint32_t)scratch, (uint32_t)fp_temp);
    int bits = zc_alloc_temp(c);
    if (width == 4) ir_emit_load_32(c, (uint32_t)bits, (uint32_t)scratch);
    else ir_emit_deref(c, bits, scratch);
    return bits;
}
static int zc_atomic_bits_to_fp(ZeroCCCompiler *c, int bits, int width) {
    int scratch = zc_atomic_fp_scratch(c);
    if (width == 4) ir_emit_store_32(c, (uint32_t)bits, (uint32_t)scratch);
    else ir_emit_store_64(c, (uint32_t)bits, (uint32_t)scratch);
    int fp = zc_alloc_temp(c);
    if (width == 4) ir_emit_vloadss(c, (uint32_t)fp, (uint32_t)scratch);
    else ir_emit_vloadsd(c, (uint32_t)fp, (uint32_t)scratch);
    /* The builtin call node's semantic type is not the FP pointee
     * type, so stamp the result temp's tag explicitly. */
    zc_temp_tag_set(c, (uint32_t)fp,
                    ZC_TAG_FLOAT(width == 4 ? ZC_TAGW_4 : ZC_TAGW_8));
    return fp;
}


/* Sprint 579: materialize a complex value operand (desired/expected
 * of the wide-complex atomic builtins) as an address-form object at
 * the destination element width. A complex binop result arrives as
 * part temps (cx_valid), an ident/member/call as an address, and a
 * scalar converts to (value, 0). */
static int zc_atomic_cx_value_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                   ASTRef ref, ZeroCCASTNode *ref_node,
                                   size_t elsz) {
    TypeInfo *vti = ref_node ? ast_node_get_typeinfo(c, ref_node) : NULL;
    ZcExprVal vv = lower_expr_val(c, arena, ref);
    if (vti && vti->kind == TYPE_KIND_COMPLEX && !vv.cx_valid)
        return vv.temp; /* address-form object */
    /* 32-byte slot, zeroed: long-double parts sit at stride 16 and
     * the padding halves must compare equal in a lock-pool CAS. */
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 32;
    int slot = zc_alloc_temp(c);
    ir_emit_lea(c, slot, BE(c)->fp_reg, -c->loc.stack_frame);
    {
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
    int eo = zc_alloc_temp(c);
    ir_emit_mov_imm(c, eo, (int32_t)elsz);
    ir_emit_add(c, slot_i, slot, eo);
    int rr, ri;
    if (vv.cx_valid) {
        rr = vv.cx_rr;
        ri = vv.cx_ri;
    } else {
        rr = vv.temp;
        if (!vv.is_float) {
            rr = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)rr, (uint32_t)vv.temp);
        }
        ri = zc_alloc_temp(c);
        ir_emit_fmov_imm(c, (uint32_t)ri,
                         (int64_t)zc_rodata_double_offset(c, 0.0));
    }
    if (elsz == 4) {
        ir_emit_vstoress(c, (uint32_t)slot, (uint32_t)rr);
        ir_emit_vstoress(c, (uint32_t)slot_i, (uint32_t)ri);
    } else {
        ir_emit_vstoresd(c, (uint32_t)slot, (uint32_t)rr);
        ir_emit_vstoresd(c, (uint32_t)slot_i, (uint32_t)ri);
    }
    return slot;
}

/* Builtin lowering (syscall and clone): returns true when a builtin in this group was lowered. */
/* Sprint 581: whole-object plain copy in 4-byte chunks. On 32-bit
 * targets the wide-complex atomic helpers are gated off (plain
 * lowering exclusion), but the generic/_n atomic forms must still
 * move the whole 16/32-byte object; the scalar fallback clamps to
 * width 4 and corrupts the value. The 8-byte chunk copy in
 * zc_atomic_cx_copy is not 32-bit-safe either (deref/store_64 pair
 * semantics), hence 4-byte chunks here. Atomicity on 32-bit stays
 * plain, matching compound/plain. */
static void zc_atomic_plain_copy(ZeroCCCompiler *c, int src, int dst,
                                 size_t bytes) {
    for (size_t off = 0; off < bytes; off += 4) {
        int sa = src, da = dst;
        if (off) {
            int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, (int32_t)off);
            sa = zc_alloc_temp(c); ir_emit_add(c, sa, src, o);
            int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)off);
            da = zc_alloc_temp(c); ir_emit_add(c, da, dst, o2);
        }
        int v = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)v, (uint32_t)sa);
        ir_emit_store_32(c, (uint32_t)v, (uint32_t)da);
    }
}
static int zc_atomic_plain_slot(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 32;
    int slot = zc_alloc_temp(c);
    ir_emit_lea(c, slot, BE(c)->fp_reg, -c->loc.stack_frame);
    return slot;
}

bool zc_lower_builtin_syscall(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
        const char *name, ZeroCCASTNode *callee, bool callee_is_ident,
        int *out_temp) {
    (void)callee_is_ident;
    (void)callee;
    (void)name;

        if (callee_is_ident) {
            /* Intercept __zerocc_syscall (zero_rt OS boundary):
             * __zerocc_syscall(number, a, b, c, d, e, f) - 1..7 integer
             * arguments, returns the kernel result. Lowers to OP_SYSCALL;
             * the backend moves the arguments into the target's syscall
             * argument registers and issues the instruction. The result
             * is in VREG_0 (the ABI return register). */
            if (strcmp(name, "__zerocc_syscall") == 0) {
                int sys_arg_temps[8] = {0};
                int sys_arg_count = 0;
                ASTRef sys_arg = node->right;
                while (sys_arg != AST_NULL && sys_arg_count < 8) {
                    sys_arg_temps[sys_arg_count++] = (int)lower_expr(c, arena, sys_arg);
                    ZeroCCASTNode *an = zero_cc_ast_get(arena, sys_arg);
                    sys_arg = (an && an->next != AST_NULL) ? an->next : AST_NULL;
                }
                if (sys_arg_count == 0) {
                    diag_report_error_at_token(c,
                        "__zerocc_syscall requires a syscall number argument");
                    *out_temp = VREG_0;
                    return true;
                }
                if (sys_arg_count > 7) {
                    diag_report_error_at_token(c,
                        "__zerocc_syscall takes at most 7 arguments (number + 6 operands)");
                    *out_temp = VREG_0;
                    return true;
                }
                ir_emit_syscall(c, sys_arg_count, sys_arg_temps);
                c->expr.is_float = 0;
                *out_temp = VREG_0;
                return true;
            }

            /* Intercept __zerocc_clone (zero_rt thread boundary):
             * __zerocc_clone(flags, child_sp, ptid, tls, ctid) - 5 integer
             * arguments, returns child TID in parent (0 in child). Lowers
             * to OP_CLONE; backend sets up SYS_clone arguments and emits
             * the child entry trampoline. */
            if (strcmp(name, "__zerocc_clone") == 0) {
                int clone_arg_temps[8] = {0};
                int clone_arg_count = 0;
                ASTRef clone_arg = node->right;
                while (clone_arg != AST_NULL && clone_arg_count < 8) {
                    clone_arg_temps[clone_arg_count++] = (int)lower_expr(c, arena, clone_arg);
                    ZeroCCASTNode *an = zero_cc_ast_get(arena, clone_arg);
                    clone_arg = (an && an->next != AST_NULL) ? an->next : AST_NULL;
                }
                if (clone_arg_count < 2) {
                    diag_report_error_at_token(c,
                        "__zerocc_clone requires at least flags and child_sp arguments");
                    *out_temp = VREG_0;
                    return true;
                }
                ir_emit_clone(c, clone_arg_count, clone_arg_temps);
                c->expr.is_float = 0;
                *out_temp = VREG_0;
                return true;
            }

            /* C11/GNU atomic-builtin intercept (table: zc_atomic_builtin_table).
             * Access width comes from the pointer operand's pointee type;
             * narrow integer value operands are extended at the value
             * boundary (C99 6.3.1.2, see lower_extend_narrow). */
            for (size_t zc_at_i = 0;
                 zc_at_i < sizeof(zc_atomic_builtin_table) / sizeof(zc_atomic_builtin_table[0]);
                 zc_at_i++) {
                if (strcmp(name, zc_atomic_builtin_table[zc_at_i].name) != 0) continue;
                ZCAtomicKind kind = zc_atomic_builtin_table[zc_at_i].kind;
                ASTRef a0 = node->right;
                ASTRef a1 = (a0 != AST_NULL) ? zero_cc_ast_get(arena, a0)->next : AST_NULL;
                ASTRef a2 = (a1 != AST_NULL) ? zero_cc_ast_get(arena, a1)->next : AST_NULL;
                ZeroCCASTNode *a0_node = zero_cc_ast_get(arena, a0);
                ZeroCCASTNode *a1_node = (a1 != AST_NULL) ? zero_cc_ast_get(arena, a1) : NULL;
                ZeroCCASTNode *a2_node = (a2 != AST_NULL) ? zero_cc_ast_get(arena, a2) : NULL;
                /* Sprint 579: GCC generic forms __atomic_load(ptr, ret, model),
                 * store(ptr, val, model), exchange(ptr, val, ret, model),
                 * compare_exchange(ptr, expected, desired, weak, ...) - the
                 * stdatomic macros expand to these so _Complex (and
                 * other >8-byte) pointees work under host gcc too,
                 * where __atomic_*_n rejects them. Value/result
                 * travel through pointers. */
                bool zc_generic = strcmp(name, "__atomic_load") == 0 ||
                                  strcmp(name, "__atomic_store") == 0 ||
                                  strcmp(name, "__atomic_exchange") == 0 ||
                                  strcmp(name, "__atomic_compare_exchange") == 0;
                if (zc_generic) {
                    TypeInfo *pti = ast_node_get_typeinfo(c, a0_node);
                    TypeInfo *base = (pti && pti->kind == TYPE_KIND_POINTER)
                                         ? pti->details.pointer.base : NULL;
                    const TypeInfo *cel = (base && base->kind == TYPE_KIND_COMPLEX)
                                              ? base->details.array.base : NULL;
                    size_t celsz = cel ? type_size(cel) : 0;
                    size_t size = type_size(base);
                    int ptr_temp = lower_expr(c, arena, a0);
                    if ((type_is_struct(base) || type_is_vector(base)) && (size == 32 || size == 64)) {
                        *out_temp = zc_lower_wide_atomic(c, arena, kind, a1, ptr_temp, size);
                        c->expr.is_float = 0;
                        c->expr.is_128 = 0;
                        c->expr.is_64 = 0;
                        c->expr.cx_valid = 0;
                        return true;
                    }
                    int res = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, res, 0);
                    if (c->tgt.isa == ISA_X86_64 && base &&
                        base->kind == TYPE_KIND_INT128 &&
                        (kind == ZC_AT_LOAD || kind == ZC_AT_STORE)) {
                        int value_addr = lower_expr(c, arena, a1);
                        /* Evaluate the order expression even though the
                         * locked CAS supplies sequential consistency. */
                        if (a2 != AST_NULL) (void)lower_expr(c, arena, a2);
                        uint16_t done = c->ir.next_label++;
                        if (!c->is_win64_abi) {
                            int store = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, store, kind == ZC_AT_STORE);
                            const char *helper = "__zc_atomic128_try_avx_or_lock";
                            zc_register_rt_helper(c, helper);
                            ir_emit_call(c, helper);
                            Instr *call = &((Instr *)ir_get_buffer(c))[ir_get_count(c) - 1];
                            call->temp_dest = 3;
                            call->temp_src1 = (uint32_t)ptr_temp;
                            call->temp_src2 = (uint32_t)value_addr;
                            call->imm = IR_CALL_ARG01_REG;
                            ir_emit_call_arg(c, (uint32_t)store, 0, 255);
                            int handled = zc_alloc_temp(c);
                            ir_emit_mov_reg(c, handled, VREG_0);
                            ir_emit_jne(c, (uint32_t)handled, done);
                        }
                        if (kind == ZC_AT_LOAD) {
                            int bits = zc_alloc_temp(c);
                            int guess = zc_alloc_temp(c);
                            ir_emit_mov128_imm(c, guess, 0);
                            ir_emit_atomic_cmpxchg(c, bits, ptr_temp, guess, guess, 16);
                            ir_emit_store128(c, bits, value_addr);
                        } else {
                            /* The same 16-byte CAS retry loop used for an
                             * eight-byte-component complex atomic. */
                            zc_atomic_cx_store(c, ptr_temp, value_addr, 8, false);
                        }
                        ir_emit_label(c, done);
                    } else if (cel && zc_atomic_cx_wide(c, celsz)) {
                        if (kind == ZC_AT_LOAD) {
                            int snap = zc_atomic_cx_snapshot(c, ptr_temp, celsz);
                            int ret = lower_expr(c, arena, a1);
                            zc_atomic_cx_copy_pub(c, snap, ret, celsz);
                        } else if (kind == ZC_AT_STORE) {
                            int val = lower_expr(c, arena, a1);
                            zc_atomic_cx_store(c, ptr_temp, val, celsz, false);
                        } else if (kind == ZC_AT_EXCHANGE) {
                            int val = lower_expr(c, arena, a1);
                            int old_slot = zc_atomic_cx_store(c, ptr_temp, val,
                                                              celsz, true);
                            int ret = lower_expr(c, arena, a2);
                            zc_atomic_cx_copy_pub(c, old_slot, ret, celsz);
                        } else if (kind == ZC_AT_CAS_BOOL) {
                            int exp_addr = lower_expr(c, arena, a1);
                            int des = lower_expr(c, arena, a2);
                            if (celsz == 8 &&
                                (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64)) {
                                int expected = zc_alloc_temp(c);
                                ir_emit_load128(c, expected, exp_addr);
                                int desired = zc_alloc_temp(c);
                                ir_emit_load128(c, desired, des);
                                int actual = zc_alloc_temp(c);
                                ir_emit_atomic_cmpxchg(c, actual, ptr_temp,
                                                       expected, desired, 16);
                                int slot = zc_atomic_fp_scratch(c);
                                ir_emit_store128(c, actual, slot);
                                zc_atomic_cx_copy_pub(c, slot, exp_addr, celsz);
                                int elo = zc_alloc_temp(c); ir_emit_lo128(c, elo, expected);
                                int ehi = zc_alloc_temp(c); ir_emit_hi128(c, ehi, expected);
                                int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, actual);
                                int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, actual);
                                int eqlo = zc_alloc_temp(c);
                                ir_emit_cmp(c, alo, elo);
                                ir_emit_cond_set(c, eqlo, CC_EQ);
                                int eqhi = zc_alloc_temp(c);
                                ir_emit_cmp(c, ahi, ehi);
                                ir_emit_cond_set(c, eqhi, CC_EQ);
                                res = zc_alloc_temp(c);
                                ir_emit_and(c, res, eqlo, eqhi);
                            } else {
                                int cas_bool = TEMP_NONE;
                                int old_slot = zc_atomic_cx_cas_lock(c, ptr_temp,
                                                                     exp_addr, des,
                                                                     celsz, &cas_bool);
                                zc_atomic_cx_copy_pub(c, old_slot, exp_addr, celsz);
                                res = cas_bool;
                            }
                        }
                    } else if (cel && (celsz == 8 || celsz == 16)) {
                        /* 32-bit plain whole-object forms (Sprint 581). */
                        size_t bytes = celsz * 2;
                        if (kind == ZC_AT_LOAD) {
                            int ret = lower_expr(c, arena, a1);
                            zc_atomic_plain_copy(c, ptr_temp, ret, bytes);
                        } else if (kind == ZC_AT_STORE) {
                            int val = lower_expr(c, arena, a1);
                            zc_atomic_plain_copy(c, val, ptr_temp, bytes);
                        } else if (kind == ZC_AT_EXCHANGE) {
                            int val = lower_expr(c, arena, a1);
                            int ret = lower_expr(c, arena, a2);
                            zc_atomic_plain_copy(c, ptr_temp, ret, bytes);
                            zc_atomic_plain_copy(c, val, ptr_temp, bytes);
                        } else if (kind == ZC_AT_CAS_BOOL) {
                            int exp_addr = lower_expr(c, arena, a1);
                            int des = lower_expr(c, arena, a2);
                            int diff = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, diff, 0);
                            for (size_t off = 0; off < bytes; off += 4) {
                                int pa = ptr_temp, ea = exp_addr;
                                if (off) {
                                    int o = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, o, (int32_t)off);
                                    pa = zc_alloc_temp(c);
                                    ir_emit_add(c, pa, ptr_temp, o);
                                    int o2 = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, o2, (int32_t)off);
                                    ea = zc_alloc_temp(c);
                                    ir_emit_add(c, ea, exp_addr, o2);
                                }
                                int pv = zc_alloc_temp(c);
                                ir_emit_load_32(c, (uint32_t)pv, (uint32_t)pa);
                                int ev = zc_alloc_temp(c);
                                ir_emit_load_32(c, (uint32_t)ev, (uint32_t)ea);
                                int x = zc_alloc_temp(c);
                                ir_emit_xor(c, x, pv, ev);
                                int nd = zc_alloc_temp(c);
                                ir_emit_or(c, nd, diff, x);
                                diff = nd;
                            }
                            int eq = zc_alloc_temp(c);
                            int zero = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, zero, 0);
                            ir_emit_cmp(c, diff, zero);
                            ir_emit_cond_set(c, eq, CC_EQ);
                            uint16_t do_store = c->ir.next_label++;
                            uint16_t done = c->ir.next_label++;
                            ir_emit_jne(c, (uint32_t)eq, do_store);
                            zc_atomic_plain_copy(c, ptr_temp, exp_addr, bytes);
                            ir_emit_jmp(c, done);
                            ir_emit_label(c, do_store);
                            zc_atomic_plain_copy(c, des, ptr_temp, bytes);
                            ir_emit_label(c, done);
                            res = eq;
                        }
                    } else {
                        int gw = base ? (int)type_size(base) : 4;
                        if (gw != 1 && gw != 2 && gw != 4 && gw != 8) gw = 4;
                        if (gw == 8 && zc_target_is_32bit(c) &&
                            (kind == ZC_AT_LOAD || kind == ZC_AT_STORE ||
                             kind == ZC_AT_EXCHANGE || kind == ZC_AT_CAS_BOOL)) {
                            /* Sprint 1402: the operands are already pointers. */
                            if (kind == ZC_AT_CAS_BOOL) {
                                int exp_addr = lower_expr(c, arena, a1);
                                int des_addr = lower_expr(c, arena, a2);
                                res = zc_w32_a64_cas(c, ptr_temp, exp_addr, des_addr);
                            } else if (kind == ZC_AT_LOAD) {
                                int ret = lower_expr(c, arena, a1);
                                int zero = zc_w32_a64_const(c, 0, false);
                                int old = zc_w32_a64_rmw(c, ptr_temp, zero, ZC_A64_LOAD);
                                zc_atomic_plain_copy(c, old, ret, 8);
                            } else {
                                int val_addr = lower_expr(c, arena, a1);
                                int old = zc_w32_a64_rmw(c, ptr_temp, val_addr, ZC_A64_XCHG);
                                if (kind == ZC_AT_EXCHANGE)
                                    zc_atomic_plain_copy(c, old, lower_expr(c, arena, a2), 8);
                            }
                        } else if (kind == ZC_AT_LOAD) {
                            int bits = zc_alloc_temp(c);
                            if (gw == 1) ir_emit_load_byte(c, bits, ptr_temp);
                            else if (gw == 2) ir_emit_load_16(c, bits, ptr_temp);
                            else if (gw == 8) ir_emit_deref(c, bits, ptr_temp);
                            else ir_emit_load_32(c, bits, ptr_temp);
                            int ret = lower_expr(c, arena, a1);
                            if (gw == 1) ir_emit_store_byte(c, bits, ret);
                            else if (gw == 2) ir_emit_store_16(c, bits, ret);
                            else if (gw == 8) ir_emit_store_64(c, bits, ret);
                            else ir_emit_store_32(c, bits, ret);
                        } else if (kind == ZC_AT_STORE || kind == ZC_AT_EXCHANGE) {
                            int val_addr = lower_expr(c, arena, a1);
                            int bits = zc_alloc_temp(c);
                            if (gw == 1) ir_emit_load_byte(c, bits, val_addr);
                            else if (gw == 2) ir_emit_load_16(c, bits, val_addr);
                            else if (gw == 8) ir_emit_deref(c, bits, val_addr);
                            else ir_emit_load_32(c, bits, val_addr);
                            int old_bits = zc_alloc_temp(c);
                            ir_emit_atomic_xchg(c, old_bits, ptr_temp, bits, gw);
                            if (kind == ZC_AT_EXCHANGE) {
                                int ret = lower_expr(c, arena, a2);
                                if (gw == 1) ir_emit_store_byte(c, old_bits, ret);
                                else if (gw == 2) ir_emit_store_16(c, old_bits, ret);
                                else if (gw == 8) ir_emit_store_64(c, old_bits, ret);
                                else ir_emit_store_32(c, old_bits, ret);
                            }
                        } else if (kind == ZC_AT_CAS_BOOL) {
                            int exp_addr = lower_expr(c, arena, a1);
                            int exp_bits = zc_alloc_temp(c);
                            if (gw == 1) ir_emit_load_byte(c, exp_bits, exp_addr);
                            else if (gw == 2) ir_emit_load_16(c, exp_bits, exp_addr);
                            else if (gw == 8) ir_emit_deref(c, exp_bits, exp_addr);
                            else ir_emit_load_32(c, exp_bits, exp_addr);
                            int des_addr = lower_expr(c, arena, a2);
                            int des_bits = zc_alloc_temp(c);
                            if (gw == 1) ir_emit_load_byte(c, des_bits, des_addr);
                            else if (gw == 2) ir_emit_load_16(c, des_bits, des_addr);
                            else if (gw == 8) ir_emit_deref(c, des_bits, des_addr);
                            else ir_emit_load_32(c, des_bits, des_addr);
                            int actual = zc_alloc_temp(c);
                            ir_emit_atomic_cmpxchg(c, actual, ptr_temp,
                                                   exp_bits, des_bits, gw);
                            if (gw == 1) ir_emit_store_byte(c, actual, exp_addr);
                            else if (gw == 2) ir_emit_store_16(c, actual, exp_addr);
                            else if (gw == 8) ir_emit_store_64(c, actual, exp_addr);
                            else ir_emit_store_32(c, actual, exp_addr);
                            res = zc_alloc_temp(c);
                            ir_emit_cmp(c, actual, exp_bits);
                            ir_emit_cond_set(c, res, CC_EQ);
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res;
                    return true;
                }
                int width = zc_atomic_access_width(c, a0_node);
                int res_temp = -1;
                /* Sprint 539: float/double pointee (width 4/8). */
                TypeInfo *zc_pti = ast_node_get_typeinfo(c, a0_node);
                TypeInfo *zc_base = (zc_pti && zc_pti->kind == TYPE_KIND_POINTER)
                                    ? zc_pti->details.pointer.base : NULL;
                bool zc_fp = zc_base && type_is_floating(zc_base) &&
                             !zc_base->is_float128 &&
                             ((width == 4 && type_size(zc_base) == 4) ||
                              (width == 8 && type_size(zc_base) == 8));
                bool zc_fp_result = false;
                /* Sprint 579: wide _Complex pointee (16/32-byte
                 * object; float complex is 8). __atomic_load_n/
                 * store_n/exchange_n and the CAS forms route through
                 * the CAS128/lock-pool whole-object helpers; the
                 * width fallback to 4 stored garbage. Value/result
                 * are address-form complex objects. */
                const TypeInfo *zc_cx_el = (zc_base && zc_base->kind == TYPE_KIND_COMPLEX)
                    ? zc_base->details.array.base : NULL;
                size_t zc_cx_elsz = zc_cx_el ? type_size(zc_cx_el) : 0;
                if (zc_cx_el && zc_atomic_cx_wide(c, zc_cx_elsz) &&
                    (kind == ZC_AT_LOAD || kind == ZC_AT_STORE ||
                     kind == ZC_AT_EXCHANGE || kind == ZC_AT_CAS_OLD ||
                     kind == ZC_AT_CAS_BOOL || kind == ZC_AT_CAS_BOOL_SYNC)) {
                    int ptr_temp = lower_expr(c, arena, a0);
                    if (kind == ZC_AT_LOAD) {
                        res_temp = zc_atomic_cx_snapshot(c, ptr_temp, zc_cx_elsz);
                    } else if (kind == ZC_AT_STORE || kind == ZC_AT_EXCHANGE) {
                        int val_temp = zc_atomic_cx_value_addr(c, arena, a1,
                                                               a1_node, zc_cx_elsz);
                        res_temp = zc_atomic_cx_store(c, ptr_temp, val_temp,
                                                      zc_cx_elsz,
                                                      kind == ZC_AT_EXCHANGE);
                        if (kind == ZC_AT_STORE) {
                            res_temp = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, res_temp, 0);
                        }
                    } else {
                        /* CAS forms: expected value (CAS_OLD/SYNC) or
                         * expected pointer (CAS_BOOL); desired is
                         * address-form complex. Whole-object compare
                         * via snapshot + conditional store is not a
                         * CAS, so use the CAS128 loop directly for
                         * double and the lock pool for LD/float. */
                        int des_temp = zc_atomic_cx_value_addr(c, arena, a2,
                                                               a2_node, zc_cx_elsz);
                        int exp_addr;
                        if (kind == ZC_AT_CAS_BOOL) {
                            exp_addr = lower_expr(c, arena, a1);
                        } else {
                            exp_addr = zc_atomic_cx_value_addr(c, arena, a1,
                                                               a1_node, zc_cx_elsz);
                        }
                        if (zc_cx_elsz == 8 &&
                            (c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64)) {
                            int expected = zc_alloc_temp(c);
                            ir_emit_load128(c, expected, exp_addr);
                            int desired = zc_alloc_temp(c);
                            ir_emit_load128(c, desired, des_temp);
                            int actual = zc_alloc_temp(c);
                            ir_emit_atomic_cmpxchg(c, actual, ptr_temp,
                                                   expected, desired, 16);
                            int slot = zc_atomic_fp_scratch(c);
                            ir_emit_store128(c, actual, slot);
                            if (kind == ZC_AT_CAS_BOOL) {
                                /* Write actual back to *expected. */
                                int lo = zc_alloc_temp(c);
                                ir_emit_deref(c, lo, slot);
                                ir_emit_store_64(c, (uint32_t)lo, (uint32_t)exp_addr);
                                int o8 = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, o8, 8);
                                int ea2 = zc_alloc_temp(c);
                                ir_emit_add(c, ea2, exp_addr, o8);
                                int sa2 = zc_alloc_temp(c);
                                ir_emit_add(c, sa2, slot, o8);
                                int hi = zc_alloc_temp(c);
                                ir_emit_deref(c, hi, sa2);
                                ir_emit_store_64(c, (uint32_t)hi, (uint32_t)ea2);
                                int elo = zc_alloc_temp(c); ir_emit_lo128(c, elo, expected);
                                int ehi = zc_alloc_temp(c); ir_emit_hi128(c, ehi, expected);
                                int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, actual);
                                int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, actual);
                                int eqlo = zc_alloc_temp(c);
                                ir_emit_cmp(c, alo, elo);
                                ir_emit_cond_set(c, eqlo, CC_EQ);
                                int eqhi = zc_alloc_temp(c);
                                ir_emit_cmp(c, ahi, ehi);
                                ir_emit_cond_set(c, eqhi, CC_EQ);
                                res_temp = zc_alloc_temp(c);
                                ir_emit_and(c, res_temp, eqlo, eqhi);
                            } else if (kind == ZC_AT_CAS_BOOL_SYNC) {
                                int elo = zc_alloc_temp(c); ir_emit_lo128(c, elo, expected);
                                int ehi = zc_alloc_temp(c); ir_emit_hi128(c, ehi, expected);
                                int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, actual);
                                int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, actual);
                                int eqlo = zc_alloc_temp(c);
                                ir_emit_cmp(c, alo, elo);
                                ir_emit_cond_set(c, eqlo, CC_EQ);
                                int eqhi = zc_alloc_temp(c);
                                ir_emit_cmp(c, ahi, ehi);
                                ir_emit_cond_set(c, eqhi, CC_EQ);
                                res_temp = zc_alloc_temp(c);
                                ir_emit_and(c, res_temp, eqlo, eqhi);
                            } else {
                                res_temp = slot;
                            }
                        } else {
                            /* Lock-pool CAS (LD/float/RISC-V double):
                             * compare and conditional store under the
                             * hashed lock; helper returns old-value
                             * slot and success temp. */
                            int cas_bool = TEMP_NONE;
                            int old_slot = zc_atomic_cx_cas_lock(c, ptr_temp, exp_addr,
                                                                 des_temp, zc_cx_elsz,
                                                                 &cas_bool);
                            if (kind == ZC_AT_CAS_BOOL) {
                                zc_atomic_cx_copy_pub(c, old_slot, exp_addr, zc_cx_elsz);
                                res_temp = cas_bool;
                            } else if (kind == ZC_AT_CAS_BOOL_SYNC) {
                                res_temp = cas_bool;
                            } else {
                                res_temp = old_slot;
                            }
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_temp;
                    return true;
                }

                /* Sprint 581: 32-bit plain whole-object _n forms. */
                if (zc_cx_el && !zc_atomic_cx_wide(c, zc_cx_elsz) &&
                    (zc_cx_elsz == 8 || zc_cx_elsz == 16) &&
                    (kind == ZC_AT_LOAD || kind == ZC_AT_STORE ||
                     kind == ZC_AT_EXCHANGE || kind == ZC_AT_CAS_OLD ||
                     kind == ZC_AT_CAS_BOOL || kind == ZC_AT_CAS_BOOL_SYNC)) {
                    size_t bytes = zc_cx_elsz * 2;
                    int ptr_temp = lower_expr(c, arena, a0);
                    if (kind == ZC_AT_LOAD) {
                        res_temp = zc_atomic_plain_slot(c);
                        zc_atomic_plain_copy(c, ptr_temp, res_temp, bytes);
                    } else if (kind == ZC_AT_STORE || kind == ZC_AT_EXCHANGE) {
                        int val_temp = zc_atomic_cx_value_addr(c, arena, a1,
                                                               a1_node, zc_cx_elsz);
                        res_temp = zc_atomic_plain_slot(c);
                        zc_atomic_plain_copy(c, ptr_temp, res_temp, bytes);
                        zc_atomic_plain_copy(c, val_temp, ptr_temp, bytes);
                        if (kind == ZC_AT_STORE) {
                            res_temp = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, res_temp, 0);
                        }
                    } else {
                        int des_temp = zc_atomic_cx_value_addr(c, arena, a2,
                                                               a2_node, zc_cx_elsz);
                        int exp_addr = (kind == ZC_AT_CAS_BOOL)
                            ? lower_expr(c, arena, a1)
                            : zc_atomic_cx_value_addr(c, arena, a1,
                                                      a1_node, zc_cx_elsz);
                        int old_slot = zc_atomic_plain_slot(c);
                        zc_atomic_plain_copy(c, ptr_temp, old_slot, bytes);
                        int diff = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, diff, 0);
                        for (size_t off = 0; off < bytes; off += 4) {
                            int oa = old_slot, ea = exp_addr;
                            if (off) {
                                int o = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, o, (int32_t)off);
                                oa = zc_alloc_temp(c);
                                ir_emit_add(c, oa, old_slot, o);
                                int o2 = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, o2, (int32_t)off);
                                ea = zc_alloc_temp(c);
                                ir_emit_add(c, ea, exp_addr, o2);
                            }
                            int ov = zc_alloc_temp(c);
                            ir_emit_load_32(c, (uint32_t)ov, (uint32_t)oa);
                            int ev = zc_alloc_temp(c);
                            ir_emit_load_32(c, (uint32_t)ev, (uint32_t)ea);
                            int x = zc_alloc_temp(c);
                            ir_emit_xor(c, x, ov, ev);
                            int nd = zc_alloc_temp(c);
                            ir_emit_or(c, nd, diff, x);
                            diff = nd;
                        }
                        int eq = zc_alloc_temp(c);
                        int zero = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero, 0);
                        ir_emit_cmp(c, diff, zero);
                        ir_emit_cond_set(c, eq, CC_EQ);
                        uint16_t skip = c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)eq, skip);
                        zc_atomic_plain_copy(c, des_temp, ptr_temp, bytes);
                        ir_emit_label(c, skip);
                        if (kind == ZC_AT_CAS_BOOL) {
                            zc_atomic_plain_copy(c, old_slot, exp_addr, bytes);
                            res_temp = eq;
                        } else if (kind == ZC_AT_CAS_BOOL_SYNC) {
                            res_temp = eq;
                        } else {
                            res_temp = old_slot;
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_temp;
                    return true;
                }

                /* Sprint 1402: 64-bit objects on 32-bit targets. */
                if (width == 8 && zc_target_is_32bit(c) && !zc_cx_el &&
                    kind != ZC_AT_FENCE && kind != ZC_AT_IS_LOCK_FREE) {
                    *out_temp = zc_atomic_ilp32_i64(c, arena, kind, a0, a1, a2, zc_fp);
                    return true;
                }

                if (kind == ZC_AT_FENCE) {
                    /* __sync_synchronize / __atomic_thread_fence: x86-64 TSO
                     * gives full ordering, so MFENCE is a valid (over-strong)
                     * lowering for every memory order, incl. seq_cst. */
                    ir_emit_mfence(c);
                    res_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, res_temp, 0);
                } else if (kind == ZC_AT_IS_LOCK_FREE) {
                    /* Wide aggregate atomics are not lock-free. Evaluate
                     * the byte-count and pointer expressions once; keep
                     * the preexisting answer for other byte counts. */
                    int size = lower_expr(c, arena, a0);
                    if (a1 != AST_NULL) (void)lower_expr(c, arena, a1);
                    int wide = zc_alloc_temp(c);
                    int not32 = zc_alloc_temp(c);
                    int not64 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, wide, 32);
                    ir_emit_cmp(c, size, wide);
                    ir_emit_cond_set(c, not32, CC_NE);
                    ir_emit_mov_imm(c, wide, 64);
                    ir_emit_cmp(c, size, wide);
                    ir_emit_cond_set(c, not64, CC_NE);
                    res_temp = zc_alloc_temp(c);
                    ir_emit_and(c, res_temp, not32, not64);
                } else {
                    int ptr_temp = lower_expr(c, arena, a0);
                    switch (kind) {
                    case ZC_AT_LOAD: {
                        res_temp = zc_alloc_temp(c);
                        if (width == 1) ir_emit_load_byte(c, res_temp, ptr_temp);
                        else if (width == 2) ir_emit_load_16(c, res_temp, ptr_temp);
                        else if (width == 8) ir_emit_deref(c, res_temp, ptr_temp);
                        else ir_emit_load_32(c, res_temp, ptr_temp);
                        if (zc_fp) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        } else {
                            TypeInfo *pti = ast_node_get_typeinfo(c, a0_node);
                            if (pti && pti->kind == TYPE_KIND_POINTER && pti->details.pointer.base) {
                                lower_extend_narrow(c, res_temp, pti->details.pointer.base);
                            }
                        }
                        break;
                    }
                    case ZC_AT_STORE:
                    case ZC_AT_EXCHANGE: {
                        /* (ptr, val, order) for both __atomic_store_n and the
                         * bare __atomic_store (GCC's documented convention).
                         * xchg returns the old value (exchange semantics);
                         * store discards it (returned as a dead temp). */
                        int val_temp = lower_expr(c, arena, a1);
                        if (zc_fp) val_temp = zc_atomic_fp_to_bits(c, val_temp, width);
                        else zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, res_temp, ptr_temp, val_temp, width);
                        if (zc_fp && kind == ZC_AT_EXCHANGE) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        }
                        break;
                    }
                    case ZC_AT_STORE_0: {
                        /* __sync_lock_release: store 0 at the pointee. */
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        if (width == 1) ir_emit_store_byte(c, zero_temp, ptr_temp);
                        else if (width == 2) ir_emit_store_16(c, zero_temp, ptr_temp);
                        else if (width == 8) ir_emit_store_64(c, zero_temp, ptr_temp);
                        else ir_emit_store_32(c, zero_temp, ptr_temp);
                        res_temp = zero_temp;
                        break;
                    }
                    case ZC_AT_FETCH_ADD:
                    case ZC_AT_ADD_FETCH:
                    case ZC_AT_FETCH_SUB:
                    case ZC_AT_SUB_FETCH: {
                        int is_sub = (kind == ZC_AT_FETCH_SUB || kind == ZC_AT_SUB_FETCH);
                        int val_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        if (is_sub) {
                            int neg_temp = zc_alloc_temp(c);
                            ir_emit_neg(c, neg_temp, val_temp);
                            val_temp = neg_temp;
                        }
                        int val_copy = zc_alloc_temp(c);
                        ir_emit_mov_reg(c, val_copy, val_temp);
                        int old_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xadd(c, old_temp, ptr_temp, val_temp, width);
                        if (kind == ZC_AT_FETCH_ADD || kind == ZC_AT_FETCH_SUB) {
                            res_temp = old_temp;
                        } else {
                            res_temp = zc_alloc_temp(c);
                            if (kind == ZC_AT_ADD_FETCH) ir_emit_add(c, res_temp, old_temp, val_copy);
                            else if (kind == ZC_AT_SUB_FETCH) ir_emit_add(c, res_temp, old_temp, val_copy);
                            else ir_emit_sub(c, res_temp, old_temp, val_copy);
                        }
                        break;
                    }
                    case ZC_AT_FETCH_OR:
                    case ZC_AT_OR_FETCH:
                    case ZC_AT_FETCH_AND:
                    case ZC_AT_AND_FETCH:
                    case ZC_AT_FETCH_XOR:
                    case ZC_AT_XOR_FETCH: {
                        int val_temp = lower_expr(c, arena, a1);
                        zc_atomic_extend_value(c, val_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                        int old_temp = zc_alloc_temp(c);
                        if (kind == ZC_AT_FETCH_OR || kind == ZC_AT_OR_FETCH) ir_emit_atomic_or(c, old_temp, ptr_temp, val_temp, width);
                        else if (kind == ZC_AT_FETCH_AND || kind == ZC_AT_AND_FETCH) ir_emit_atomic_and(c, old_temp, ptr_temp, val_temp, width);
                        else ir_emit_atomic_xor(c, old_temp, ptr_temp, val_temp, width);
                        if (kind == ZC_AT_OR_FETCH || kind == ZC_AT_AND_FETCH || kind == ZC_AT_XOR_FETCH) {
                            res_temp = zc_alloc_temp(c);
                            if (kind == ZC_AT_OR_FETCH) ir_emit_or(c, res_temp, old_temp, val_temp);
                            else if (kind == ZC_AT_AND_FETCH) ir_emit_and(c, res_temp, old_temp, val_temp);
                            else ir_emit_xor(c, res_temp, old_temp, val_temp);
                        } else {
                            res_temp = old_temp;
                        }
                        break;
                    }
                    case ZC_AT_CAS_OLD: {
                        /* __sync_val_compare_and_swap(ptr, expected, desired) */
                        int exp_temp = lower_expr(c, arena, a1);
                        int des_temp = lower_expr(c, arena, a2);
                        if (zc_fp) {
                            exp_temp = zc_atomic_fp_to_bits(c, exp_temp, width);
                            des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        } else {
                            zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                            zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        }
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg(c, res_temp, ptr_temp, exp_temp, des_temp, width);
                        if (zc_fp) {
                            res_temp = zc_atomic_bits_to_fp(c, res_temp, width);
                            zc_fp_result = true;
                        }
                        break;
                    }
                    case ZC_AT_CAS_BOOL_SYNC: {
                        /* __sync_bool_compare_and_swap(ptr, expected, desired) */
                        int exp_temp = lower_expr(c, arena, a1);
                        int des_temp = lower_expr(c, arena, a2);
                        if (zc_fp) {
                            exp_temp = zc_atomic_fp_to_bits(c, exp_temp, width);
                            des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        } else {
                            zc_atomic_extend_value(c, exp_temp, a1_node, ast_node_get_typeinfo(c, a1_node));
                            zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        }
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg_bool(c, res_temp, ptr_temp, exp_temp, des_temp, width);
                        break;
                    }
                    case ZC_AT_CAS_BOOL: {
                        /* __atomic_compare_exchange[_n](ptr, &expected, desired, ...) */
                        int exp_ptr_temp = lower_expr(c, arena, a1);
                        int exp_temp = zc_alloc_temp(c);
                        if (width == 1) ir_emit_load_byte(c, exp_temp, exp_ptr_temp);
                        else if (width == 2) ir_emit_load_16(c, exp_temp, exp_ptr_temp);
                        else if (width == 8) ir_emit_deref(c, exp_temp, exp_ptr_temp);
                        else ir_emit_load_32(c, exp_temp, exp_ptr_temp);
                        TypeInfo *epti = ast_node_get_typeinfo(c, a1_node);
                        if (epti && epti->kind == TYPE_KIND_POINTER && epti->details.pointer.base) {
                            lower_extend_narrow(c, exp_temp, epti->details.pointer.base);
                        }
                        int des_temp = lower_expr(c, arena, a2);
                        if (zc_fp) des_temp = zc_atomic_fp_to_bits(c, des_temp, width);
                        else zc_atomic_extend_value(c, des_temp, a2_node, ast_node_get_typeinfo(c, a2_node));
                        int actual_old = zc_alloc_temp(c);
                        ir_emit_atomic_cmpxchg(c, actual_old, ptr_temp, exp_temp, des_temp, width);
                        if (width == 1) ir_emit_store_byte(c, actual_old, exp_ptr_temp);
                        else if (width == 2) ir_emit_store_16(c, actual_old, exp_ptr_temp);
                        else if (width == 8) ir_emit_store_64(c, actual_old, exp_ptr_temp);
                        else ir_emit_store_32(c, actual_old, exp_ptr_temp);
                        res_temp = zc_alloc_temp(c);
                        if (zc_atomic_narrow_width(c, width) && zc_base) lower_extend_narrow(c, actual_old, zc_base);
                        ir_emit_cmp(c, actual_old, exp_temp);
                        ir_emit_cond_set(c, res_temp, CC_EQ);
                        break;
                    }
                    case ZC_AT_TEST_AND_SET: {
                        /* exchange(ptr, 1), return (old != 0). */
                        int one_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, one_temp, 1);
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        int old_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, old_temp, ptr_temp, one_temp, width);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_cmp(c, old_temp, zero_temp);
                        ir_emit_cond_set(c, res_temp, CC_NE);
                        break;
                    }
                    case ZC_AT_CLEAR: {
                        /* xchg(ptr, 0); the old value is dead (void op). */
                        int zero_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_temp, 0);
                        res_temp = zc_alloc_temp(c);
                        ir_emit_atomic_xchg(c, res_temp, ptr_temp, zero_temp, width);
                        break;
                    }
                    default:
                        break;
                    }
                }
                /* Sprint 1392: emitters return the narrow old value zero-extended. */
                if (zc_atomic_narrow_width(c, width) && zc_base && !zc_fp && kind != ZC_AT_STORE_0 &&
                    kind != ZC_AT_CAS_BOOL && kind != ZC_AT_CAS_BOOL_SYNC && kind != ZC_AT_TEST_AND_SET)
                    lower_extend_narrow(c, res_temp, zc_base);
                c->expr.is_float = zc_fp_result ? 1 : 0;
                /* Sprint 1487: result temp is <=64-bit; clear stale
                 * is_128 from argument lowering (type-tag leak). */
                c->expr.is_128 = 0;
                *out_temp = res_temp;
                return true;
            }
        }
    return false;
}
