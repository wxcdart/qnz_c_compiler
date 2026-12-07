/* Emit OP_SVE_PSTORE / OP_SVE_PLOAD: STR or LDR of predicate Pn (cond) at [base].
 * asm_out is NULL for machine code. */
#ifndef ZERO_CC_SVE_PRED_EMIT_H
#define ZERO_CC_SVE_PRED_EMIT_H

#include <stdio.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_sve.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/sve_hadd_emit.h"

static inline void zc_sve_pred_mem_emit(ZeroCCCompiler *c, const Instr *in, int base, FILE *asm_out) {
    const ZeroCCBackendSVE *s = BE(c)->sve;
    int st = in->op == OP_SVE_PSTORE, pn = in->cond & 0xF;
    if (!s) return;
    if (st && in->imm) { /* predicate logic: P4 = P1 & (P2 op P3), then spill P4 */
        static const uint32_t base[3] = {0x25004000u, 0x25804000u, 0x25004200u};
        static const char *const nm[3] = {"and", "orr", "eor"};
        int k = (int)in->imm - 1;
        if (asm_out) fprintf(asm_out, "\t%s\tp4.b, p1/z, p2.b, p3.b\n", nm[k]);
        else for (int i = 0; i < 4; i++) me_emit_u8(c, (uint8_t)(((base[k] | (3u << 16) | (1u << 10) | (2u << 5) | 4u) >> (8 * i)) & 0xFF));
    }
    if (asm_out) {
        if (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm) (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm)(c, pn, base, asm_out);
    } else if (st ? s->emit_sve_pstr : s->emit_sve_pldr) {
        (st ? s->emit_sve_pstr : s->emit_sve_pldr)(c, pn, base);
    }
}

#endif
