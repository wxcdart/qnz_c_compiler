#ifndef ZERO_CC_AARCH64_FRAME_MC_H
#define ZERO_CC_AARCH64_FRAME_MC_H

#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* ARM64 backend implementation */
static void aarch64_emit_prologue(ZeroCCCompiler *c, size_t stack_size, uint32_t callee_save_mask) {
    if (c->lowering.is_frameless) return;
    (void)callee_save_mask;
    /* Ensure 16-byte alignment as required by AArch64 ABI */
    stack_size = (stack_size + 15) & ~15;

    if (c->lowering.frame_align > 16) {
        /* C11 _Alignas(N) realign mode: lower SP to the N-aligned base
         * SP' = align_down(E-16, N). SP cannot be the destination of a
         * logical op, so the mask is applied in x16 (IP0, free at entry)
         * and the gap subtracted. All encodings verified against GAS.
         * Slots are [SP' - k] via frame_delta = frame; the epilogue is
         * the plain FP-mode leave (x29 holds the pre-realign base). */
        uint32_t N = (uint32_t)c->lowering.frame_align;
        uint32_t mask_insn;
        /* Encodings of `and x16, x16, #-(N)`. CRITICAL: the immediate must be
         * the 64-bit mask form (GAS `#-N`, e.g. 0xFFFFFFFFFFFFFFE0). A 32-bit
         * literal (`#0xffffffe0`) encodes a pattern that fits in 32 bits and
         * is executed with zero-extension into x16, destroying SP's upper
         * half (qemu-aarch64 matches real hardware here). */
        switch (N) {
            case 32:   mask_insn = 0x927BEA10u; break;  /* and x16, x16, #-32   */
            case 64:   mask_insn = 0x927AE610u; break;  /* and x16, x16, #-64   */
            case 128:  mask_insn = 0x9279E210u; break;  /* and x16, x16, #-128  */
            case 256:  mask_insn = 0x9278DE10u; break;  /* and x16, x16, #-256  */
            case 512:  mask_insn = 0x9277DA10u; break;  /* and x16, x16, #-512  */
            case 1024: mask_insn = 0x9276D610u; break;  /* and x16, x16, #-1024 */
            case 2048: mask_insn = 0x9275D210u; break;  /* and x16, x16, #-2048 */
            default:   mask_insn = 0x9274CE10u; break;  /* and x16, x16, #-4096 */
        }
        arm64_emit_u32(c, 0xA9BF7BFDu);  /* stp x29, x30, [sp, #-16]! */
        arm64_emit_u32(c, 0x910003FDu);  /* mov x29, sp */
        arm64_emit_u32(c, 0x910003F0u);  /* mov x16, sp (add x16, sp, #0) */
        arm64_emit_u32(c, mask_insn);     /* and x16, x16, #~(N-1) */
        arm64_emit_u32(c, 0xCB1003B0u);  /* sub x16, x29, x16 */
        arm64_emit_u32(c, 0xCB3063FFu);  /* sub sp, sp, x16 */
        size_t frame = (size_t)c->lowering.frame_delta;
        if (frame > 4095) {
            aarch64_emit_mov_imm(c, 17, frame);  /* x17: x16 is consumed above */
            arm64_emit_u32(c, 0xCB3163FFu);      /* sub sp, sp, x17 */
        } else {
            arm64_emit_u32(c, 0xD10003FF | (((uint32_t)frame & 0xFFF) << 10));  /* sub sp, sp, #frame */
        }
        return;
    }

    if (c->lowering.omit_frame_pointer) {
        /* Option 4: no frame pointer. Only the return address is saved
         * (16 bytes to keep SP 16-byte aligned); slots are addressed from
         * SP with a delta of `aligned` (see lowering/core.c). */
        if (c->lowering.aarch64_leaf_adjust) {
            uint32_t adj = c->lowering.aarch64_leaf_adjust;
            arm64_emit_u32(c, 0xD10003FFu | (adj << 10));  /* sub sp, sp, #adj */
            return;
        }
        arm64_emit_u32(c, 0xF81F0FFEu);  /* str x30, [sp, #-16]! */
        if (stack_size > 0) {
            if (stack_size <= 4095) {
                uint32_t imm12 = (uint32_t)stack_size & 0xFFF;
                arm64_emit_u32(c, 0xD10003FF | (imm12 << 10));  /* sub sp, sp, #stack_size */
            } else {
                aarch64_emit_mov_imm(c, 16, stack_size);
                arm64_emit_u32(c, 0xCB3063FF);  /* sub sp, sp, x16 */
            }
        }
        return;
    }

    /* Frame setup with x29 at top of local frame so negative offsets [x29, #-off] lie above sp:
     * 1. stp x29, x30, [sp, #-16]!
     * 2. mov x29, sp
     * 3. sub sp, sp, #stack_size
     */
    arm64_emit_u32(c, 0xA9BF7BFD);  /* stp x29, x30, [sp, #-16]! */
    arm64_emit_u32(c, 0x910003FD);  /* mov x29, sp */

    if (stack_size > 0) {
        if (stack_size <= 4095) {
            uint32_t imm12 = (uint32_t)stack_size & 0xFFF;
            arm64_emit_u32(c, 0xD10003FF | (imm12 << 10));  /* sub sp, sp, #stack_size */
        } else {
            aarch64_emit_mov_imm(c, 16, stack_size);
            arm64_emit_u32(c, 0xCB3063FF);  /* sub sp, sp, x16 */
        }
    }
}

static void aarch64_emit_fp_teardown(ZeroCCCompiler *c); /* fwd (Option 4 teardown) */

static void aarch64_emit_epilogue(ZeroCCCompiler *c) {
    if (!c->lowering.is_frameless) {
        if (c->lowering.omit_frame_pointer && c->lowering.frame_align <= 16) {
            /* Option 4: raise SP by the frame, restore x30, ret.
             * (_Alignas realign mode keeps the FP-mode leave below: x29
             * holds the pre-realign base, so `mov sp, x29; ldp` restores
             * entry state exactly regardless of the realign amount.) */
            aarch64_emit_fp_teardown(c);
        } else {
            /* 1. mov sp, x29
             * 2. ldp x29, x30, [sp], #16
             */
            arm64_emit_u32(c, 0x910003BF);  /* mov sp, x29 */
            arm64_emit_u32(c, 0xA8C17BFD);  /* ldp x29, x30, [sp], #16 */
        }
    }
    /* 3. ret */
    arm64_emit_u32(c, 0xD65F03C0);  /* ret */
}

/* Option 4: SP-based teardown (no x29). frame_delta == aligned frame size. */
static void aarch64_emit_fp_teardown(ZeroCCCompiler *c) {
    if (c->lowering.aarch64_leaf_adjust) {
        uint32_t adj = c->lowering.aarch64_leaf_adjust;
        arm64_emit_u32(c, 0x910003FFu | (adj << 10));  /* add sp, sp, #adj */
        return;
    }
    size_t aligned = (size_t)c->lowering.frame_delta;
    if (aligned > 0) {
        if (aligned <= 4095) {
            arm64_emit_u32(c, 0x910003FF | (((uint32_t)aligned & 0xFFF) << 10));  /* add sp, sp, #aligned */
        } else {
            aarch64_emit_mov_imm(c, 16, aligned);
            /* add x16, sp, x16 ; mov sp, x16  (SP is not a valid ADD-extended Rd) */
            arm64_emit_u32(c, 0x8B3063F0u);
            arm64_emit_u32(c, 0x9100021Fu);
        }
    }
    arm64_emit_u32(c, 0xF84107FEu);  /* ldr x30, [sp], #16 */
}

static void aarch64_emit_leave(ZeroCCCompiler *c) {
    if (c->lowering.is_frameless) return;
    if (c->lowering.omit_frame_pointer && c->lowering.frame_align <= 16) {
        aarch64_emit_fp_teardown(c);
        return;
    }
    /* 1. mov sp, x29
     * 2. ldp x29, x30, [sp], #16 */
    arm64_emit_u32(c, 0x910003BF);  /* mov sp, x29 */
    arm64_emit_u32(c, 0xA8C17BFD);  /* ldp x29, x30, [sp], #16 */
}

#endif
