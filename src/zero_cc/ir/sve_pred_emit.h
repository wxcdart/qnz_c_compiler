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
    if (st && in->imm) { /* predicate logic into P4, then spill P4.
                          * imm = 1 + op + (merge ? 16 : 0); op: 0 and, 1 orr, 2 eor,
                          * 3 bic, 4 nand, 5 nor, 6 orn, 7 not (eor with P1), 8 sel.
                          * P1 = governing pg, P2 = a, P3 = b. Merge form selects
                          * a on inactive lanes after the zeroing logic op. */
        static const uint32_t base_op[9] = {0x25004000u, 0x25804000u, 0x25004200u,
                                            0x25004010u, 0x25804210u, 0x25804200u,
                                            0x25804010u, 0x25004200u, 0x25004210u};
        static const char *const nm[9] = {"and", "orr", "eor", "bic", "nand",
                                          "nor", "orn", "eor", "sel"};
        int k = ((int)in->imm - 1) & 0xF;
        int merge = ((int)in->imm - 1) & 16;
        int pm = (k == 7) ? 1 : 3;
        if (asm_out) {
            if (k == 8) fprintf(asm_out, "\tsel\tp4.b, p1, p2.b, p3.b\n");
            else fprintf(asm_out, "\t%s\tp4.b, p1/z, p2.b, p%d.b\n", nm[k], pm);
            if (merge) fprintf(asm_out, "\tsel\tp4.b, p1, p4.b, p2.b\n");
        } else {
            uint32_t w = base_op[k] | ((uint32_t)pm << 16) | (1u << 10) | (2u << 5) | 4u;
            for (int i = 0; i < 4; i++) me_emit_u8(c, (uint8_t)((w >> (8 * i)) & 0xFF));
            if (merge) {
                w = 0x25004210u | (2u << 16) | (1u << 10) | (4u << 5) | 4u;
                for (int i = 0; i < 4; i++) me_emit_u8(c, (uint8_t)((w >> (8 * i)) & 0xFF));
            }
        }
    }
    if (asm_out) {
        if (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm) (st ? s->emit_sve_pstr_asm : s->emit_sve_pldr_asm)(c, pn, base, asm_out);
    } else if (st ? s->emit_sve_pstr : s->emit_sve_pldr) {
        (st ? s->emit_sve_pstr : s->emit_sve_pldr)(c, pn, base);
    }
}

#endif
