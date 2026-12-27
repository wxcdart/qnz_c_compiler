#ifndef ZERO_CC_LOWERING_SYSV_CALL_H
#define ZERO_CC_LOWERING_SYSV_CALL_H

/* Caller side of a System V record unit that travels in the SSE bank (Joint 11).
 * The first unit and the tail units of a by-value record argument both come
 * here. Include after zero_cc/ir/lowering/internal.h. */

/* If eightbyte `unit` of the record is SSE class, load it from the record and
 * append it to the FP argument stream. The record is the local `sym`, or sits
 * at the address in `base` (TEMP_NONE when it has none). False leaves the unit
 * to the general register stream. */
static inline bool zc_sysv_call_fp_unit(ZeroCCCompiler *c, const TypeInfo *ti,
                                        ZeroCCSym *sym, int base, int unit,
                                        int *fp_arg_idx, int *fp_stream, int fp_regs_avail,
                                        int *stack_arg_count, int32_t *fp_spill_offsets,
                                        uint8_t *fp_spill_stack_pos) {
    if (!zc_abi_unit_is_fp(c, ti, unit)) return false;
    int addr;
    if (sym) {
        addr = zc_sym_addr(c, sym, unit * 8);
    } else if (base != (int)TEMP_NONE) {
        int off = zc_alloc_temp(c);
        ir_emit_mov_imm(c, off, unit * 8);
        addr = zc_alloc_temp(c);
        ir_emit_add(c, addr, base, off);
    } else {
        return false;
    }
    int val = zc_alloc_temp(c);
    ir_emit_vloadsd(c, (uint32_t)val, (uint32_t)addr);
    fp_spill_stack_pos[*fp_arg_idx] = (*fp_stream < fp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
    (*fp_stream)++;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    fp_spill_offsets[*fp_arg_idx] = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)val, TEMP_NONE, -fp_spill_offsets[*fp_arg_idx]);
    (*fp_arg_idx)++;
    return true;
}

#endif /* ZERO_CC_LOWERING_SYSV_CALL_H */
