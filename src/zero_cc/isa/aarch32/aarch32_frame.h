#ifndef ZERO_CC_ISA_AARCH32_FRAME_H
#define ZERO_CC_ISA_AARCH32_FRAME_H

#include "zero_cc/isa/aarch32/aarch32_internal.h"

/* d14/d15 are callee-saved but serve as conversion and spill scratches, so
 * every framed function preserves them in two doubleword slots. */
static void aarch32_emit_fp_scratch_save(ZeroCCCompiler *c, bool load) {
    if (!zc_target_traits(c)->hard_float) return;
    int base = zero_cc_frame_base_reg(c);
    for (int i = 0; i < 2; i++) {
        int32_t off = zero_cc_frame_disp(c, -(ZC_A32_FP_SAVE_SLOT - 8 * i));
        int reg = base;
        if (off > 1020 || off < -1020) {
            aarch32_emit_lea(c, 12, base, off);
            reg = 12;
            off = 0;
        }
        uint32_t insn = 0xED000B00u | (off >= 0 ? 1u << 23 : 0) | (load ? 1u << 20 : 0) |
                        ((uint32_t)reg << 16) | ((14u + i) << 12) |
                        ((uint32_t)(off >= 0 ? off : -off) / 4);
        if (c->tgt.is_thumb) thumb_emit_u32(c, (uint16_t)(insn >> 16), (uint16_t)insn);
        else arm32_emit_u32(c, insn);
    }
}

/* =========================================================================
 * Stack guard (canary)
 * ========================================================================= */
static void aarch32_emit_stack_guard_init(ZeroCCCompiler *c, int32_t slot_off) {
    /* LDR r12, =__stack_chk_guard  (load guard address) */
    /* STR r12, [r11, #-slot_off]  (store canary in frame) */
    aarch32_emit_mov_imm(c, 12, 0);  /* placeholder - actual address from GOT */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1,1,0,0,1) | ARM_RN(11) | ARM_RD(12) | (slot_off & 0xFFF));
}

static void aarch32_emit_stack_guard_check(ZeroCCCompiler *c, int32_t slot_off) {
    /* LDR r12, [r11, #-slot_off]  (load canary) */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1,1,0,0,1) | ARM_RN(11) | ARM_RD(12) | (slot_off & 0xFFF));
    /* LDR r12, [r12]  (dereference guard) */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1,1,0,0,1) | ARM_RN(12) | ARM_RD(12) | 0);
    /* CMP r12, r12  (placeholder - compare with saved canary) */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_CMP) |
                   ARM_RN(12) | 0);
    /* BNE __stack_chk_fail - use label patching mechanism */
    size_t patch_pos = me_get_offset(c);
    arm32_emit_u32(c, ARM_COND(ARM_CC_NE) | 0xEA000000u);  /* placeholder offset */
    for (int i = 0; i < c->label_count; i++) {
        if (c->labels[i].name && strcmp(c->labels[i].name, "__stack_chk_fail") == 0) {
            if (c->labels[i].patch_count < 16) {
                c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
            }
            break;
        }
    }
}

#endif
