/* OP_V128_HADD with cond == 1: horizontal add of a scalable SVE accumulator over every
 * lane (all-true P0, then UADDV or FADDV), not just the low 128 bits. Returns false for
 * the Advanced SIMD form so the caller falls through to the 128-bit reduction. */
#ifndef ZERO_CC_SVE_HADD_EMIT_H
#define ZERO_CC_SVE_HADD_EMIT_H

#include <stdio.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_sve.h"

static inline bool zc_sve_hadd_emit(ZeroCCCompiler *c, const Instr *in, int dst, int src, FILE *asm_out) {
    const ZeroCCBackendSVE *s = BE(c)->sve;
    int esz = (int)in->imm, is_fp = (int)in->imm64;
    if (in->cond != 1 || !s) return false;
    if (asm_out) {
        if (s->emit_sve_ptrue_asm) s->emit_sve_ptrue_asm(c, 0, esz, 31, asm_out);
        if (s->emit_sve_addv_asm) s->emit_sve_addv_asm(c, is_fp ? dst : 16, 0, src, esz, is_fp, 1, asm_out);
        if (!is_fp) fprintf(asm_out, "\tfmov\t%s, d16\n", BE(c)->core.get_hw_reg_name(dst));
        return true;
    }
    if (s->emit_sve_ptrue) s->emit_sve_ptrue(c, 0, esz, 31);
    if (s->emit_sve_addv) s->emit_sve_addv(c, is_fp ? dst : 16, 0, src, esz, is_fp, 1);
    if (!is_fp) {
        uint32_t w = 0x9E660000u | (16u << 5) | ((uint32_t)dst & 0x1F);
        for (int i = 0; i < 4; i++) me_emit_u8(c, (uint8_t)((w >> (8 * i)) & 0xFF));
    }
    return true;
}

#endif
