#ifndef ZERO_CC_LOWERING_CALL_CONV_H
#define ZERO_CC_LOWERING_CALL_CONV_H

#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/x86/x86_64_common.h"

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
