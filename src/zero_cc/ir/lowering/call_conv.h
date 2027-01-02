#ifndef ZERO_CC_LOWERING_CALL_CONV_H
#define ZERO_CC_LOWERING_CALL_CONV_H

#include "zero_cc/ir/ir.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/x86/x86_64_common.h"

typedef struct {
    int count;
    int temps[IR_CALL_MAX_ARGS];
    int is_fp[IR_CALL_MAX_ARGS];
    int stack_pos[IR_CALL_MAX_ARGS];
} ZcCallArgs;

/* Unpack OP_CALL (args 0/1) and following OP_CALL_ARG pseudo-instructions
 * into flat arrays. Shared by both MC (mc/call.c) and text (asm_emitter.c). */
static inline void zc_call_unpack_args(ZeroCCCompiler *c, size_t idx,
                                       const Instr *instr, ZcCallArgs *out) {
    int total = (instr->temp_dest == TEMP_NONE) ? 0 : (int)instr->temp_dest;
    for (int a = 0; a < IR_CALL_MAX_ARGS; a++) {
        out->temps[a] = 0;
        out->is_fp[a] = 0;
        out->stack_pos[a] = 255;
    }
    int n = 0;
    if (total > 0 && instr->temp_src1 != TEMP_NONE) {
        out->temps[n] = (int)instr->temp_src1;
        out->is_fp[n] = instr->cond;
        out->stack_pos[n] = (uint8_t)(instr->imm & 0xFF);
        n++;
    }
    if (total > 1 && instr->temp_src2 != TEMP_NONE) {
        out->temps[n] = (int)instr->temp_src2;
        out->is_fp[n] = instr->width;
        out->stack_pos[n] = (uint8_t)((instr->imm >> 8) & 0xFF);
        n++;
    }
    for (int a = 2; a < total && n < IR_CALL_MAX_ARGS; a++) {
        size_t ca_idx = idx + 1 + (size_t)(a - 2);
        if (ca_idx >= ir_get_count(c)) break;
        const Instr *ca = ir_get(c, ca_idx);
        if (ca->op != OP_CALL_ARG) break;
        out->temps[n] = (int)ca->temp_src1;
        out->is_fp[n] = ca->cond;
        out->stack_pos[n] = ca->width;
        n++;
    }
    out->count = n;
}

/* The register convention of one call. On x86-64 it belongs to the callee:
 * while an ms_abi function is lowered or emitted, BE(c)->conv is the Microsoft
 * one, but its calls to System V functions still pass six integer and eight FP
 * registers. Other targets have one convention. */
static inline const ISACallingConvention *zc_call_conv(const ZeroCCCompiler *c, bool ms_call) {
    if (c->tgt.isa == ISA_X86_64)
        return ms_call ? x86_64_get_win64_conv() : x86_64_get_sysv_conv();
    return BE(c)->conv;
}

/* Argument register `idx` of the call's convention, -1 when it is on the stack. */
static inline int zc_call_int_reg(const ZeroCCCompiler *c, bool ms_call, int idx) {
    const ISACallingConvention *conv = zc_call_conv(c, ms_call);
    return idx < conv->int_arg_reg_count ? conv->int_arg_regs[idx] : -1;
}

static inline int zc_call_fp_reg(const ZeroCCCompiler *c, bool ms_call, int idx) {
    const ISACallingConvention *conv = zc_call_conv(c, ms_call);
    return idx < conv->fp_arg_reg_count ? conv->fp_arg_regs[idx] : -1;
}

#endif /* ZERO_CC_LOWERING_CALL_CONV_H */
