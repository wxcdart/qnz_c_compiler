#ifndef ZERO_CC_LOWERING_SYSV_VAARG_H
#define ZERO_CC_LOWERING_SYSV_VAARG_H

/* va_arg's view of the five-pointer va_list (Joint 11): each register bank has
 * a cursor into its save area and an end sentinel. Include after
 * zero_cc/ir/lowering/internal.h. */

/* Temps holding the addresses of one bank's cursor and end sentinel. */
typedef struct { int ptr; int end; } ZcVaBank;

static inline ZcVaBank zc_va_bank(ZeroCCCompiler *c, int ap_addr, bool fp) {
    ZcVaBank bank;
    int off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off, fp ? 16 : 0);
    bank.ptr = zc_alloc_temp(c);
    ir_emit_add(c, bank.ptr, ap_addr, off);
    int end_off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, end_off, fp ? 24 : 8);
    bank.end = zc_alloc_temp(c);
    ir_emit_add(c, bank.end, ap_addr, end_off);
    return bank;
}

#endif /* ZERO_CC_LOWERING_SYSV_VAARG_H */
