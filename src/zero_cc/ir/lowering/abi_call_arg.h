#ifndef ZERO_CC_LOWERING_ABI_CALL_ARG_H
#define ZERO_CC_LOWERING_ABI_CALL_ARG_H

/* Caller side of argument placement (Joint 11). Include after
 * zero_cc/ir/lowering/internal.h. */

/* Must this record argument go wholly to the stack (zc_sysv_record_spills)?
 * `arg_node` is NULL for an argument that is not such a candidate. */
static inline bool zc_call_record_spills(ZeroCCCompiler *c, ZeroCCASTNode *arg_node,
                                         size_t size, bool ms_abi, int gp_used, int gp_regs,
                                         int fp_used, int fp_regs) {
    if (!arg_node || !zc_sysv_record_needs_fit(c, size, ms_abi)) return false;
    const TypeInfo *ti = ast_node_get_typeinfo(c, arg_node);
    ZcSysvClass k = zc_sysv_record_class_ti(c, ti, ms_abi);
    return zc_sysv_record_spills(k.fp[0], k.fp[1], k.used == 1, gp_used, gp_regs, fp_used, fp_regs);
}

/* Units the caller places after the first one: `chunks`, less a padding-only
 * eightbyte that takes no register. `arg_node` is NULL when the value is not a
 * record in registers. Eight FP registers means System V. */
static inline int zc_call_record_chunks(ZeroCCCompiler *c, ZeroCCASTNode *arg_node,
                                        int fp_regs, int chunks) {
    if (arg_node && fp_regs == 8 &&
        zc_sysv_tail_empty_ti(c, ast_node_get_typeinfo(c, arg_node), false)) return 1;
    return chunks;
}

/* A _Complex double that goes wholly to the stack (zc_sysv_cx_spills) must
 * leave the last XMM register free: fill the FP stream for its two halves and
 * return the count to restore afterwards, else -1. Eight FP registers means
 * System V, not the Microsoft convention. */
static inline int zc_call_cx_park(const ZeroCCCompiler *c, size_t part, int fp_regs,
                                  int *fp_stream) {
    if (fp_regs != 8 || !zc_sysv_cx_spills(c, part, false, *fp_stream, fp_regs)) return -1;
    int kept = *fp_stream;
    *fp_stream = fp_regs;
    return kept;
}

/* A record held in the result register pair (`low`, VREG_2), such as a call
 * result, has no object for a stack copy to read: give it one. Returns the
 * address. */
static inline int zc_call_pair_object(ZeroCCCompiler *c, int low) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
    int first = zc_alloc_temp(c);
    ir_emit_mov_reg(c, first, low);
    int high = zc_alloc_temp(c);
    ir_emit_mov_reg(c, high, VREG_2);
    ir_emit_store(c, first, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_store(c, high, BE(c)->fp_reg, -c->loc.stack_frame + 8);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    return addr;
}

/* An __int128 call result: XMM0 for Win64, else the (rax, rdx) pair. */
static inline int zc_call_i128_result(ZeroCCCompiler *c, bool ms_abi) {
    int res;
    if (ms_abi) {
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
        ir_emit_vstore(c, (uint32_t)addr, (uint32_t)VREG_F0);
        res = zc_alloc_temp(c);
        ir_emit_load128(c, res, addr);
    } else {
        int lo = zc_alloc_temp(c);
        ir_emit_mov_reg(c, lo, VREG_0);
        int hi = zc_alloc_temp(c);
        ir_emit_mov_reg(c, hi, VREG_2);
        res = zc_alloc_temp(c);
        ir_emit_mk128(c, res, lo, hi);
    }
    c->expr.is_float = 0;
    c->expr.is_128 = 1;
    return res;
}

/* A 16-byte object for an __int128 argument passed by reference; a narrower
 * source is widened by its own signedness first. */
static inline int zc_call_i128_object(ZeroCCCompiler *c, int value, bool is_unsigned) {
    if (!c->expr.is_128) {
        int wide = zc_alloc_temp(c);
        if (is_unsigned) ir_emit_zext64_128(c, wide, value);
        else ir_emit_sext64_128(c, wide, value);
        value = wide;
    }
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit_store128(c, (uint32_t)value, (uint32_t)addr);
    return addr;
}

/* Position of one GP word of an __int128: 255 for a register, else the stack
 * slot. A value that goes wholly to the stack (`whole`) takes no register. */
static inline uint8_t zc_call_gp_word(bool whole, int *gp_stream, int gp_regs, int *stack) {
    if (whole) return (uint8_t)((*stack)++);
    uint8_t pos = (*gp_stream) < gp_regs ? 255 : (uint8_t)((*stack)++);
    (*gp_stream)++;
    return pos;
}

/* Whether this argument is placed as a vector (see zc_abi_vector_class). */
static inline bool zc_call_arg_vector_class(ZeroCCCompiler *c, const ZeroCCSym *sym,
                                            const ZeroCCASTNode *node) {
    if (sym) return zc_abi_vector_class(c, &sym->type);
    TypeInfo *ti = node ? ast_node_get_typeinfo(c, node) : NULL;
    if (!ti) return false;
    if (type_is_vector(ti)) return true;
    return c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && zc_abi_vector_record_ti(c, ti);
}

#endif /* ZERO_CC_LOWERING_ABI_CALL_ARG_H */
