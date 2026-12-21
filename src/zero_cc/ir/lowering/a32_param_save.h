/* AArch32 aligned core-pair parameter saves. */
#ifndef ZERO_CC_IR_LOWERING_A32_PARAM_SAVE_H
#define ZERO_CC_IR_LOWERING_A32_PARAM_SAVE_H

#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/ir/lowering/internal.h"

static inline void zc_a32_save_core_pair_param(ZeroCCCompiler *c, int32_t slot,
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

/* Preserve the existing complex-float path; complex double uses two pairs. */
static inline bool zc_a32_save_var_cx_param(ZeroCCCompiler *c, const ZeroCCSym *sym,
                                             int *gpr, int *stack) {
    const ZeroCCType *t = &sym->type;
    if (!zero_cc_type_is_complex(t) || !t->base) return false;
    if (t->base->size == 4) {
        for (int w = 0; w < 2; w++) zc_cx32_save_word(c, sym->stack_offset - 4 * w, gpr, stack);
    } else if (zc_a32_base_complex_double(t)) {
        for (int half = 0; half < 2; half++)
            zc_a32_save_core_pair_param(c, sym->stack_offset - 8 * half, gpr, stack);
    } else return false;
    return true;
}

#endif
