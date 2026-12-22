/* RV64 LP64D ABI placement for fixed two-float records. */
#ifndef ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H
#define ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/semantic/diagnostics.h"

static inline int zc_rv64_call_f32_pair(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                       ZcHfaLayout pair, int *fp_idx, int *fp_stream,
                                       int fp_limit, int32_t *fp_off, uint8_t *fp_pos, int int_idx) {
    /* If the group does not fit, leave fa7 available and let the ordinary
     * one-word composite path choose the next GP slot or caller stack. */
    int lanes = (int)pair.lanes;
    if (!lanes || *fp_stream + lanes > fp_limit) return 0;
    if (*fp_idx + int_idx + lanes >= IR_CALL_MAX_ARGS) {
        diag_report_error_at_token(c, "RV64 float pair exceeds call argument capacity");
        return -1;
    }
    int addr = lower_expr(c, arena, arg);
    if (!ast_expr_is_struct_addr(c, arena, arg)) addr = zc_spill_word_addr(c, addr);
    for (int i = 0; i < lanes; ++i) {
        int lane = i ? zc_a32_hfa_lane_addr(c, addr, i, pair.lane_bytes) : addr;
        int bits = zc_alloc_temp(c);
        ir_emit_load_32(c, bits, lane);
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        ir_emit_store(c, bits, BE(c)->fp_reg, -c->loc.stack_frame);
        fp_off[*fp_idx] = c->loc.stack_frame | (ZC_FPSLOT_F32 << 24);
        fp_pos[(*fp_idx)++] = 255;
    }
    *fp_stream += lanes;
    return 1;
}

#endif
