/* RISC-V LP64D / ILP32D ABI placement and results for records with FP members. */
#ifndef ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H
#define ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/semantic/diagnostics.h"

static inline int zc_rv64_at(ZeroCCCompiler *c, int addr, unsigned off) {
    if (!off) return addr;
    int k = zc_alloc_temp(c), out = zc_alloc_temp(c);
    ir_emit_mov_imm(c, k, (int)off);
    ir_emit_add(c, out, addr, k);
    return out;
}

static inline void zc_rv64_load_int(ZeroCCCompiler *c, int dst, int addr, unsigned size) {
    if (size == 1) ir_emit_load_byte(c, dst, addr);
    else if (size == 2) ir_emit_load_16(c, dst, addr);
    else if (size == 4) ir_emit_load_32(c, dst, addr);
    else ir_emit_deref(c, dst, addr);
}

static inline void zc_rv64_store_int(ZeroCCCompiler *c, int val, int addr, unsigned size) {
    if (size == 1) ir_emit_store_byte(c, val, addr);
    else if (size == 2) ir_emit_store_16(c, val, addr);
    else if (size == 4) ir_emit_store_32(c, val, addr);
    else ir_emit_store_64(c, val, addr);
}

/* The address of a record value: lowering keeps records over 8 bytes that
 * are not address-form in the VREG_0 / VREG_2 word pair. */
static inline int zc_rv64_record_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                     size_t bytes) {
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (node && node->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, node->s.str);
        if (sym && sym->type.tag == TYPE_STRUCT) return zc_sym_addr(c, sym, 0);
    }
    int v = lower_expr(c, arena, ref);
    ZeroCCSym *backing = node && node->tag == NODE_COMPOUND_LIT
        ? lowering_local_sym(c, node, node->s.str) : NULL;
    if (backing) return zc_sym_addr(c, backing, 0);
    if (ast_expr_is_struct_addr(c, arena, ref)) return v;
    if (bytes <= 8) return zc_spill_word_addr(c, v);
    int32_t off = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
    ir_emit_store(c, v, BE(c)->fp_reg, -off);
    ir_emit_store(c, VREG_2, BE(c)->fp_reg, -off + 8);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    return addr;
}

/* 1: placed in FP (and possibly one GP) registers, 0: ordinary integer
 * record convention, -1: diagnosed. */
static inline int zc_rv64_call_fp_record(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                        ZcHfaLayout l, size_t bytes, int *fp_idx, int *fp_stream,
                                        int fp_limit, int32_t *fp_off, uint8_t *fp_pos,
                                        int gp_limit, int *gp_stream, int *int_idx,
                                        int32_t *int_off, uint8_t *int_pos) {
    if (!zc_rv64_fp_record_fits(&l.rv, *fp_stream, *gp_stream, fp_limit, gp_limit)) return 0;
    if (*fp_idx + *int_idx + (int)l.rv.n >= IR_CALL_MAX_ARGS) {
        diag_report_error_at_token(c, "RV64 FP record exceeds call argument capacity");
        return -1;
    }
    int addr = zc_rv64_record_addr(c, arena, arg, bytes);
    for (unsigned i = 0; i < l.rv.n; ++i) {
        ZcRv64Leaf leaf = l.rv.leaf[i];
        int lane = zc_rv64_at(c, addr, leaf.off);
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        int32_t slot = c->loc.stack_frame;
        if (!leaf.fp) {
            int val = zc_alloc_temp(c);
            zc_rv64_load_int(c, val, lane, leaf.size);
            ir_emit_store(c, val, BE(c)->fp_reg, -slot);
            int_off[*int_idx] = slot;
            int_pos[(*int_idx)++] = 255;
            (*gp_stream)++;
            continue;
        }
        if (leaf.size == 2) {
            int bits = zc_alloc_temp(c);
            ir_emit_load_16(c, bits, lane);
            zc_rv_box_half(c, bits);
            ir_emit_store(c, bits, BE(c)->fp_reg, -slot);
            fp_off[*fp_idx] = slot | (ZC_FPSLOT_F32 << 24);
        } else if (leaf.size == 4) {
            int bits = zc_alloc_temp(c);
            ir_emit_load_32(c, bits, lane);
            ir_emit_store(c, bits, BE(c)->fp_reg, -slot);
            fp_off[*fp_idx] = slot | (ZC_FPSLOT_F32 << 24);
        } else {
            int val = zc_alloc_temp(c);
            ir_emit_vloadsd(c, (uint32_t)val, (uint32_t)lane);
            ir_emit_fstore(c, (uint32_t)val, TEMP_NONE, -slot);
            fp_off[*fp_idx] = slot | (ZC_FPSLOT_F64 << 24);
        }
        fp_pos[(*fp_idx)++] = 255;
        (*fp_stream)++;
    }
    return 1;
}

/* Results: FP leaves in fa0 then fa1, an integer leaf in a0. */
static inline void zc_rv64_return_record(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                                         ZcHfaLayout l) {
    int addr = zc_rv64_record_addr(c, arena, ref, l.lane_bytes);
    int fp = 0, word = TEMP_NONE;
    for (unsigned i = 0; i < l.rv.n; ++i) {
        ZcRv64Leaf leaf = l.rv.leaf[i];
        int lane = zc_rv64_at(c, addr, leaf.off);
        if (!leaf.fp) {
            word = zc_alloc_temp(c);
            zc_rv64_load_int(c, word, lane, leaf.size);
        } else if (leaf.size == 8) {
            ir_emit_vloadsd(c, fp++ ? VREG_F1 : VREG_F0, (uint32_t)lane);
        } else if (leaf.size == 4) {
            ir_emit_vloadss_raw(c, fp++ ? VREG_F1 : VREG_F0, (uint32_t)lane);
        } else {
            zc_half_lane(c, fp++ ? VREG_F1 : VREG_F0, (uint32_t)lane, true);
        }
    }
    if (word != TEMP_NONE) ir_emit_mov_reg(c, VREG_0, word);
}

/* Rebuild the ordinary one- or two-word record form from a call result. */
static inline int zc_rv64_read_record(ZeroCCCompiler *c, ZcHfaLayout l) {
    int word = zc_alloc_temp(c);
    ir_emit_mov_reg(c, word, VREG_0);
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    int32_t off = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    int fp = 0;
    for (unsigned i = 0; i < l.rv.n; ++i) {
        ZcRv64Leaf leaf = l.rv.leaf[i];
        int lane = zc_rv64_at(c, addr, leaf.off);
        if (!leaf.fp) zc_rv64_store_int(c, word, lane, leaf.size);
        else if (leaf.size == 8) ir_emit_vstoresd(c, (uint32_t)lane, fp++ ? VREG_F1 : VREG_F0);
        else if (leaf.size == 4) ir_emit_vstoress_raw(c, (uint32_t)lane, fp++ ? VREG_F1 : VREG_F0);
        else zc_half_lane(c, fp++ ? VREG_F1 : VREG_F0, (uint32_t)lane, false);
    }
    c->expr.is_float = 0;
    /* ILP32 keeps records over one word in address form. */
    if (c->tgt.isa == ISA_RISCV32 && l.lane_bytes > 4) return addr;
    if (l.lane_bytes > 8) {
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -off);
        ir_emit_load(c, VREG_2, BE(c)->fp_reg, -off + 8);
        return VREG_0;
    }
    int result = zc_alloc_temp(c);
    ir_emit_deref(c, result, addr);
    return result;
}

#endif
