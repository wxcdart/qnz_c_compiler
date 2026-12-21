/* AArch32 fixed 64-bit integer parameter saves. */
#ifndef ZERO_CC_IR_LOWERING_A32_PARAM_SAVE_H
#define ZERO_CC_IR_LOWERING_A32_PARAM_SAVE_H

#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/internal.h"

static inline void zc_a32_save_fixed_i64_param(ZeroCCCompiler *c, int32_t slot,
                                              int *gpr, int *stack) {
    Abi32A32Pair pair = abi32_a32_take_i64_pair(gpr, stack);
    for (int w = 0; w < 2; w++) {
        int32_t dst = slot - 4 * w;
        if (pair.gpr >= 0) {
            ir_emit_param_save_int(c, pair.gpr + w, dst);
        } else {
            int32_t off = zc_target_caller_arg_offset(c) + 4 * (pair.stack + w);
            ir_emit_load(c, VREG_0, BE(c)->fp_reg, off);
            ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
        }
    }
}

#endif
