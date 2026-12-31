#ifndef ZERO_CC_LOWERING_SYSV_PARAM_H
#define ZERO_CC_LOWERING_SYSV_PARAM_H

/* Callee entry for a x86-64 SysV record or 16-byte vector parameter over 8
 * bytes, or a packed record of any size (Joint 11): where it arrives comes from zc_sysv_place_value; this only
 * copies it into the frame. Include after zero_cc/ir/lowering/internal.h. */

#include "zero_cc/ir/lowering/sysv_place.h"

typedef enum { ZC_SYSV_PARAM_NONE, ZC_SYSV_PARAM_REGS, ZC_SYSV_PARAM_STACK } ZcSysvParam;

/* `sym_off` is the parameter's frame offset and `arg_base` the frame offset of
 * the first caller stack word. NONE means this rule does not take the value. */
static inline ZcSysvParam zc_sysv_save_param(ZeroCCCompiler *c, const ZeroCCType *t,
                                             int32_t sym_off, bool ms_abi, int arg_base,
                                             int *gp, int *fp, int *stk) {
    int words = zc_sysv_value_words(c, ms_abi, t);
    /* One word only when MEMORY class (a packed record). */
    if (!words || (words < 2 && !zc_abi_sysv_unaligned_record(c, t))) return ZC_SYSV_PARAM_NONE;
    ZcSysvSlot slot[2];
    int n = zc_sysv_place_value(c, ms_abi, t, gp, fp, stk, words <= 2 ? slot : NULL, 2);
    if (words <= 2 && slot[0].reg >= 0) {
        if (zc_sysv_is_vec128(t)) {
            ir_emit_param_save_fp(c, slot[0].reg, sym_off, 2); /* whole XMM */
        } else {
            for (int w = 0; w < n; w++) {
                if (slot[w].fp) ir_emit_param_save_fp(c, slot[w].reg, sym_off - w * 8, 0);
                else ir_emit_param_save_int(c, slot[w].reg, sym_off - w * 8);
            }
        }
        return ZC_SYSV_PARAM_REGS;
    }
    for (int w = 0, first = *stk - words; w < words; w++) {
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, arg_base + 8 * (first + w));
        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -(sym_off - w * 8));
    }
    return ZC_SYSV_PARAM_STACK;
}

#endif /* ZERO_CC_LOWERING_SYSV_PARAM_H */
