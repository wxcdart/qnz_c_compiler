/* Emit OP_SVE_PSTORE / OP_SVE_PLOAD: STR or LDR of predicate Pn (cond) at [base].
 * asm_out is NULL for machine code. */
#ifndef ZERO_CC_SVE_PRED_EMIT_H
#define ZERO_CC_SVE_PRED_EMIT_H

#include <stdio.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/isa_backend.h"

static inline void zc_sve_pred_mem_emit(ZeroCCCompiler *c, const Instr *in, int base, FILE *asm_out) {
    const ZeroCCBackendSVE *s = BE(c)->sve;
    int st = in->op == OP_SVE_PSTORE, pn = in->cond & 0xF;
    if (!s) return;
    if (asm_out) {
        if (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm) (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm)(c, pn, base, asm_out);
    } else if (st ? s->emit_sve_pstr : s->emit_sve_pldr) {
        (st ? s->emit_sve_pstr : s->emit_sve_pldr)(c, pn, base);
    }
}

#endif
