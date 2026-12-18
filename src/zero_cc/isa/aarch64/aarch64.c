#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"
#include "zero_cc/isa/aarch64/aarch64_asm.c"

/* ARM64 register info */
static ISARegInfo aarch64_regs = {
    .int_regs = {
        "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
        "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
        "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23",
        "x24", "x25", "x26", "x27", "x28", "x30",  /* x29 reserved as FP */
    },
    .fp_regs = {
        "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
        "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15",
        "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
        "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31",
    },
    .int_arg_regs = {"x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7"},
    .fp_arg_regs = {"v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7"},
    .int_ret_reg = "x0",
    .fp_ret_reg = "v0",
    .num_int_regs = 30,  /* Reduced from 31 (excluded x29) */
    .num_fp_regs = 32,
    .vec_regs = {"v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"},
    .num_vec_regs = 32,
};

/* AArch64 AAPCS64 calling convention */
/* Register numbers: 0-30=x0-x30, 31=sp */
static const int aarch64_int_arg_regs[] = {0, 1, 2, 3, 4, 5, 6, 7};  /* x0-x7 */
static const int aarch64_fp_arg_regs[] = {0, 1, 2, 3, 4, 5, 6, 7};  /* v0-v7 */
static const int aarch64_callee_saved_gpr[] = {19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30};  /* x19-x29, x30 */

/* Callee-save slot offsets (AArch64 specific) */
/* Each callee-saved register gets 8 bytes */
static const int32_t aarch64_callee_save_slot_offset[] = {
    /* x19 */ 8,
    /* x20 */ 16,
    /* x21 */ 24,
    /* x22 */ 32,
    /* x23 */ 40,
    /* x24 */ 48,
    /* x25 */ 56,
    /* x26 */ 64,
    /* x27 */ 72,
    /* x28 */ 80,
    /* x29 */ 88,
    /* x30 */ 96,
};

static const ISACallingConvention aarch64_conv = {
    .int_arg_regs = aarch64_int_arg_regs,
    .int_arg_reg_count = 8,
    .fp_arg_regs = aarch64_fp_arg_regs,
    .fp_arg_reg_count = 8,
    .callee_saved_gpr = aarch64_callee_saved_gpr,
    .callee_saved_gpr_count = 12,
    .callee_save_slot_offsets = aarch64_callee_save_slot_offset,
};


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

/* Assembly emission functions for text output - defined in aarch64_asm.c */
/* static void aarch64_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) { ... } */
/* static void aarch64_emit_epilogue_asm(ZeroCCCompiler *c) { ... } */
/* static const char *aarch64_get_hw_reg_name(int phys_reg) { ... } */

static size_t aarch64_get_code_offset(ZeroCCCompiler *c) {
    return me_get_offset(c);
}

void aarch64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm) {
    uint64_t v = (uint64_t)imm;
    uint32_t w0 = (uint32_t)(v & 0xFFFF);
    uint32_t w1 = (uint32_t)((v >> 16) & 0xFFFF);
    uint32_t w2 = (uint32_t)((v >> 32) & 0xFFFF);
    uint32_t w3 = (uint32_t)((v >> 48) & 0xFFFF);
    int r = dst_reg & 0x1F;
    arm64_emit_u32(c, 0xD2800000 | (w0 << 5) | r);  /* movz */
    if (w1 || w2 || w3) arm64_emit_u32(c, 0xF2A00000 | (w1 << 5) | r);  /* movk lsl 16 */
    if (w2 || w3)       arm64_emit_u32(c, 0xF2C00000 | (w2 << 5) | r);  /* movk lsl 32 */
    if (w3)             arm64_emit_u32(c, 0xF2E00000 | (w3 << 5) | r);  /* movk lsl 48 */
}

void aarch64_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* add dst, src1, src2 */
    arm64_emit_u32(c, 0x8B000000 | (src2 << 16) | (src1 << 5) | dst);
}

static void aarch64_emit_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* sub dst, src1, src2 */
    arm64_emit_u32(c, 0xCB000000 | (src2 << 16) | (src1 << 5) | dst);
}

static void aarch64_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* mul dst, src1, src2 */
    arm64_emit_u32(c, 0x9B007C00 | (src2 << 16) | (src1 << 5) | dst);
}

static void aarch64_emit_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* udiv/sdiv dst, src1, src2. The sign flag is set per-instruction by
     * the emission loop (zc_div_is_unsigned) before the call.
     * udiv=0x9AC00800|...  sdiv=0x9AC00C00|... (verified vs gas). */
    uint32_t base = c->lowering.div_is_unsigned ? 0x9AC00800u : 0x9AC00C00u;
    arm64_emit_u32(c, base | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2) {
    arm64_emit_u32(c, 0x8A000000 | (src2 << 16) | (src1 << 5) | dst);
}

void aarch64_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2) {
    arm64_emit_u32(c, 0xAA000000 | (src2 << 16) | (src1 << 5) | dst);
}

void aarch64_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2) {
    arm64_emit_u32(c, 0xCA000000 | (src2 << 16) | (src1 << 5) | dst);
}

static void aarch64_emit_shl(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* lsl dst, src1, src2: LSLV (variable shift) */
    arm64_emit_u32(c, 0x9AC02000 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

int aarch64_last_cmp_fp;

static void aarch64_emit_cmp(ZeroCCCompiler *c, int src1, int src2) {
    aarch64_last_cmp_fp = 0;
    /* cmp src1, src2 */
    arm64_emit_u32(c, 0xEB00001F | (src2 << 16) | (src1 << 5));
}

/* ---- Sprint 538 (S-D part 2): immediate-form ALU/CMP ---- */

/* Logical (bitmask) immediate: N:immr:imms for a 64-bit pattern, or
 * false when not encodable (all-zeros/all-ones never are). */
static bool aarch64_logical_imm(uint64_t v, uint32_t *enc) {
    if (v == 0 || v == ~0ULL) return false;
    for (int esize = 64; esize >= 2; esize >>= 1) {
        uint64_t mask = esize == 64 ? ~0ULL : ((1ULL << esize) - 1);
        uint64_t pat = v & mask;
        bool repl = true;
        for (int i = esize; i < 64; i += esize)
            if (((v >> i) & mask) != pat) { repl = false; break; }
        if (!repl) continue;
        /* pat must be a rotation of a run of ones. */
        int ones = __builtin_popcountll(pat);
        if (ones == 0 || ones == esize) continue;
        uint64_t run = (ones == 64) ? ~0ULL : ((1ULL << ones) - 1);
        for (int rot = 0; rot < esize; rot++) {
            uint64_t r = rot == 0 ? run
                : ((run >> rot) | (run << (esize - rot))) & mask;
            if (r != pat) continue;
            int n = esize == 64 ? 1 : 0;
            int imms = (esize == 64) ? (ones - 1)
                : ((~(esize - 1) << 1) & 0x3E) | (ones - 1);
            *enc = ((uint32_t)n << 22) | ((uint32_t)rot << 16) |
                   ((uint32_t)(imms & 0x3F) << 10);
            return true;
        }
        return false; /* replicated but not a rotated run: no smaller esize helps */
    }
    return false;
}

/* rd = rn + delta as ADD/SUB imm12, optionally shifted left 12.
 * flag_base selects ADDS/SUBS (CMP) over ADD/SUB. */
static bool aarch64_addsub_imm(int64_t delta, int flag_base, uint32_t *enc) {
    int64_t v = delta >= 0 ? delta : -delta;
    /* Sprint 539: cmp #0 must be SUBS, not ADDS (cmn #0): x + 0
     * clears C while x - 0 sets it, inverting unsigned conditions
     * (broke sve_test cb > 0 at -O1+ in CI after Sprint 538). */
    uint32_t base = delta > 0 ? (flag_base ? 0xB1000000u : 0x91000000u)
                    : delta < 0 ? (flag_base ? 0xF1000000u : 0xD1000000u)
                    : (flag_base ? 0xF1000000u : 0x91000000u);
    if (v <= 4095) {
        *enc = base | ((uint32_t)v << 10);
        return true;
    }
    if ((v & 0xFFF) == 0 && (v >> 12) <= 4095) {
        *enc = base | (1u << 22) | ((uint32_t)(v >> 12) << 10);
        return true;
    }
    return false;
}

static bool aarch64_alu_imm_encodable(ZeroCCCompiler *c, uint16_t op, int64_t imm) {
    uint32_t enc;
    (void)c;
    switch (op) {
    case OP_ADD: return aarch64_addsub_imm(imm, 0, &enc);
    case OP_SUB: case OP_CMP: return aarch64_addsub_imm(-imm, 0, &enc);
    case OP_AND: case OP_OR: case OP_XOR:
        return aarch64_logical_imm((uint64_t)imm, &enc);
    case OP_SHL: case OP_SHR: case OP_SAR:
        return imm >= 0 && imm <= 63;
    default:
        return false;
    }
}

static void aarch64_emit_alu_imm(ZeroCCCompiler *c, uint16_t op, int dst,
                                 int src1, int64_t imm) {
    uint32_t enc = 0;
    uint32_t rd = (uint32_t)(dst & 0x1F), rn = (uint32_t)(src1 & 0x1F);
    switch (op) {
    case OP_ADD: aarch64_addsub_imm(imm, 0, &enc); break;
    case OP_SUB: aarch64_addsub_imm(-imm, 0, &enc); break;
    case OP_AND: aarch64_logical_imm((uint64_t)imm, &enc); enc |= 0x92000000u; break;
    case OP_OR:  aarch64_logical_imm((uint64_t)imm, &enc); enc |= 0xB2000000u; break;
    case OP_XOR: aarch64_logical_imm((uint64_t)imm, &enc); enc |= 0xD2000000u; break;
    case OP_SHL: /* lsl: ubfm rd, rn, (-k)%64, 63-k */
        enc = 0xD3400000u | ((uint32_t)((-imm) & 63) << 16) |
              ((uint32_t)(63 - imm) << 10);
        break;
    case OP_SHR: /* lsr: ubfm rd, rn, k, 63 */
        enc = 0xD3400000u | ((uint32_t)imm << 16) | (63u << 10);
        break;
    case OP_SAR: /* asr: sbfm rd, rn, k, 63 */
        enc = 0x93400000u | ((uint32_t)imm << 16) | (63u << 10);
        break;
    default: return;
    }
    arm64_emit_u32(c, enc | (rn << 5) | rd);
}

static void aarch64_emit_cmp_imm(ZeroCCCompiler *c, int src1, int64_t imm) {
    uint32_t enc = 0;
    aarch64_last_cmp_fp = 0;
    /* cmp rn, #imm == subs xzr, rn, #imm (adds xzr for negative) */
    aarch64_addsub_imm(-imm, 1, &enc);
    arm64_emit_u32(c, enc | ((uint32_t)(src1 & 0x1F) << 5) | 31u);
}

static void aarch64_emit_neg(ZeroCCCompiler *c, int dst, int src) {
    /* neg dst, src */
    arm64_emit_u32(c, 0xCB000000 | (src << 16) | (31 << 5) | dst);  /* sub dst, xzr, src */
}

/* In-place width extension: SXTB/SXTH/SXTW or UXTB/UXTH/UXTW dst, src */
static void aarch64_emit_extend(ZeroCCCompiler *c, int dst, int src, int width, int sign) {
    /* AArch64 sign/zero-extend encodings, verified against `aarch64-linux-gnu-as`
     * for every (dst,src) in 0..30 (Sprint 41). The SXTB/SXTH/SXTW/UXTB/UXTH forms
     * place the source (Rn) at bits[9:5]; UXTW is the MOV(Xd,Wn) form with Rn at
     * bits[20:16] (writing a 32-bit value zero-extends it into the 64-bit dest). */
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark" per the Instr.width
         * encoding; 8+ = zero-extend flag): at most a move is needed
         * (they previously fell through to the byte-extension path and
         * truncated the value). */
        if (dst != src) {
            if ((dst & 0x1F) == 31 || (src & 0x1F) == 31)
                arm64_emit_u32(c, 0x91000000u | (((uint32_t)src & 0x1Fu) << 5) | (uint32_t)(dst & 0x1Fu));
            else
                arm64_emit_u32(c, 0xAA0003E0u | ((uint32_t)(src & 0x1F) << 16) | (uint32_t)(dst & 0x1F));
        }
        return;
    }
    uint32_t insn;
    if (width == 4) {
        if (sign)
            insn = 0x93407C00u | (dst & 0x1F) | ((src & 0x1F) << 5);   /* SXTW Xd, Wn */
        else
            insn = 0x2A0003E0u | (dst & 0x1F) | ((src & 0x1F) << 16);  /* UXTW Xd, Wn (MOV Xd, Wn) */
    } else if (width == 2) {
        /* Signed forms use the 64-bit SBFM (SXTH Xd, Wn): IR values are kept
         * sign-extended to 64 bits, and the W form zeroed bits 63:32. */
        insn = (sign ? 0x93403C00u : 0x53003C00u) | (dst & 0x1F) | ((src & 0x1F) << 5); /* SXTH Xd,Wn / UXTH Wd,Wn */
    } else {
        insn = (sign ? 0x93401C00u : 0x53001C00u) | (dst & 0x1F) | ((src & 0x1F) << 5); /* SXTB Xd,Wn / UXTB Wd,Wn */
    }
    arm64_emit_u32(c, insn);
}

void aarch64_emit_mov_reg(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    if ((dst & 0x1F) == 31 || (src & 0x1F) == 31) {
        /* mov involving sp (31) is an alias of add Rd, Rn, #0 (orr uses xzr for 31) */
        arm64_emit_u32(c, 0x91000000u | (((uint32_t)src & 0x1Fu) << 5) | ((uint32_t)dst & 0x1Fu));
        return;
    }
    /* mov dst, src - implemented as orr dst, xzr, src */
    arm64_emit_u32(c, 0xAA0003E0 | (src << 16) | (31 << 5) | dst);  /* orr dst, xzr, src */
}

/* not dst, src - bitwise NOT */
void aarch64_emit_not(ZeroCCCompiler *c, int dst, int src) {
    /* mvn dst, src (move NOT) = orn dst, xzr, src */
    /* orn: 0xAA2003E0 | (src << 16) | dst */
    arm64_emit_u32(c, 0xAA2003E0 | ((src & 0x1F) << 16) | (dst & 0x1F));
}

/* shr dst, src1, src2 - logical right shift */
static void aarch64_emit_shr(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* lsr dst, src1, src2: LSRV */
    arm64_emit_u32(c, 0x9AC02400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

/* deref - load from memory address in register */
static void aarch64_emit_deref(ZeroCCCompiler *c, int dst, int addr) {
    /* ldr dst, [addr] - use LDUR for unscaled offset 0 */
    arm64_emit_u32(c, 0xF8400000 | ((addr & 0x1F) << 5) | (dst & 0x1F));
}

/* load_32 dst, addr - load 32-bit value */
static void aarch64_emit_load_32(ZeroCCCompiler *c, int dst, int addr) {
    /* ldrw dst, [addr] */
    arm64_emit_u32(c, 0xB9400000 | (addr << 5) | dst);
}

/* load_16 dst, addr - load 16-bit value (zero-extended) */
static void aarch64_emit_load_16(ZeroCCCompiler *c, int dst, int addr) {
    /* ldrh dst, [addr] - halfword load */
    arm64_emit_u32(c, 0x79400000 | ((addr & 0x1F) << 5) | (dst & 0x1F));
}

/* load_byte dst, addr - load 8-bit value (zero-extended) */
static void aarch64_emit_load_byte(ZeroCCCompiler *c, int dst, int addr) {
    /* ldrb dst, [addr] - byte load */
    arm64_emit_u32(c, 0x39400000 | ((addr & 0x1F) << 5) | (dst & 0x1F));
}

/* store_64 value, addr - store 64-bit value */
static void aarch64_emit_store_64(ZeroCCCompiler *c, int value, int addr) {
    /* str value, [addr] */
    arm64_emit_u32(c, 0xF9000000 | ((addr & 0x1F) << 5) | (value & 0x1F));
}

/* store_32 value, addr - store 32-bit value */
static void aarch64_emit_store_32(ZeroCCCompiler *c, int value, int addr) {
    /* strw value, [addr] */
    arm64_emit_u32(c, 0xB9000000 | (addr << 5) | value);
}

/* store_16 value, addr - store 16-bit value */
static void aarch64_emit_store_16(ZeroCCCompiler *c, int value, int addr) {
    /* strh value, [addr] */
    arm64_emit_u32(c, 0x79000000 | ((addr & 0x1F) << 5) | (value & 0x1F));
}

/* store_byte value, addr - store 8-bit value */
static void aarch64_emit_store_byte(ZeroCCCompiler *c, int value, int addr) {
    /* strb value, [addr] */
    arm64_emit_u32(c, 0x39000000 | ((addr & 0x1F) << 5) | (value & 0x1F));
}

/* lea_rip dst, offset - load address relative to instruction pointer */
static void aarch64_emit_lea_rip(ZeroCCCompiler *c, int dst, size_t offset) {
    int r = dst & 0x1F;
    arm64_emit_u32(c, 0x90000000u | (uint32_t)r);  /* adrp dst, 0 */
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x91000000u | ((uint32_t)r << 5) | (uint32_t)r);  /* add dst, dst, 0 */
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst;
        c->out.str_reloc_count++;
    }
}

/* cmp_zero src - compare with zero */
static void aarch64_emit_cmp_zero(ZeroCCCompiler *c, int src) {
    aarch64_last_cmp_fp = 0;
    /* cmp src, xzr */
    arm64_emit_u32(c, 0xEB00001F | (31 << 16) | (src << 5));
}

/* setl dst - set byte if less than (signed) */
static void aarch64_emit_setl(ZeroCCCompiler *c, int dst) {
    /* cset dst, lt (CSINC dst, xzr, xzr, ge) */
    arm64_emit_u32(c, 0x9A9FA7E0 | (dst & 0x1F));
}

/* setle dst - set byte if less or equal (signed) */
static void aarch64_emit_setle(ZeroCCCompiler *c, int dst) {
    /* cset dst, le (CSINC dst, xzr, xzr, gt) */
    arm64_emit_u32(c, 0x9A9FC7E0 | (dst & 0x1F));
}

/* setg dst - set byte if greater than (signed) */
static void aarch64_emit_setg(ZeroCCCompiler *c, int dst) {
    /* cset dst, gt (CSINC dst, xzr, xzr, le) */
    arm64_emit_u32(c, 0x9A9FD7E0 | (dst & 0x1F));
}

/* setge dst - set byte if greater or equal (signed) */
static void aarch64_emit_setge(ZeroCCCompiler *c, int dst) {
    /* cset dst, ge (CSINC dst, xzr, xzr, lt) */
    arm64_emit_u32(c, 0x9A9FB7E0 | (dst & 0x1F));
}

/* sete dst - set byte if equal */
static void aarch64_emit_sete(ZeroCCCompiler *c, int dst) {
    /* cset dst, eq (CSINC dst, xzr, xzr, ne) */
    arm64_emit_u32(c, 0x9A9F17E0 | (dst & 0x1F));
}

/* setne dst - set byte if not equal */
static void aarch64_emit_setne(ZeroCCCompiler *c, int dst) {
    /* cset dst, ne (CSINC dst, xzr, xzr, eq) */
    arm64_emit_u32(c, 0x9A9F07E0 | (dst & 0x1F));
}

/* Unified conditional set based on IR condition code
 * IR condition codes:
 *   CC_LT = 0
 *   CC_LE = 1
 *   CC_GT = 2
 *   CC_GE = 3
 *   CC_EQ = 4
 *   CC_NE = 5
 *
 * CSET Xd, cond -> CSINC Xd, XZR, XZR, !cond
 * Bits 15:12 hold the INVERTED condition code.
 */
static void aarch64_emit_cond_set(ZeroCCCompiler *c, int dst, int cond) {
    static const uint32_t cset_encodings[] = {
        0x9A9FA7E0,  /* CC_LT: cset Xd, lt (CSINC Xd, XZR, XZR, ge) */
        0x9A9FC7E0,  /* CC_LE: cset Xd, le (CSINC Xd, XZR, XZR, gt) */
        0x9A9FD7E0,  /* CC_GT: cset Xd, gt (CSINC Xd, XZR, XZR, le) */
        0x9A9FB7E0,  /* CC_GE: cset Xd, ge (CSINC Xd, XZR, XZR, lt) */
        0x9A9F17E0,  /* CC_EQ: cset Xd, eq (CSINC Xd, XZR, XZR, ne) */
        0x9A9F07E0,  /* CC_NE: cset Xd, ne (CSINC Xd, XZR, XZR, eq) */
        0x9A9F57E0,  /* CC_FLT_LT: cset Xd, mi (N=1) */
        0x9A9F87E0,  /* CC_FLT_LE: cset Xd, ls (C=0 OR Z=1) */
        0x9A9FD7E0,  /* CC_FLT_GT: cset Xd, gt (Z=0 AND N=V) */
        0x9A9FB7E0,  /* CC_FLT_GE: cset Xd, ge (N=V) */
        0x9A9F17E0,  /* CC_FP_EQ: cset Xd, eq (CSINC Xd, XZR, XZR, ne) */
        0x9A9F07E0,  /* CC_FP_NE: cset Xd, ne (CSINC Xd, XZR, XZR, eq) */
        0x9A9F77E0,  /* CC_FP_UNORD: cset Xd, vs (CSINC Xd, XZR, XZR, vc) */
        0x9A9F67E0,  /* CC_FP_ORD: cset Xd, vc (CSINC Xd, XZR, XZR, vs) */
        /* [14..17] after an integer cmp, CC_FLT_LT..GE are unsigned: lo, ls, hi, hs */
        0x9A9F27E0,  /* cset Xd, lo (CSINC Xd, XZR, XZR, hs) */
        0x9A9F87E0,  /* cset Xd, ls (CSINC Xd, XZR, XZR, hi) */
        0x9A9F97E0,  /* cset Xd, hi (CSINC Xd, XZR, XZR, ls) */
        0x9A9F37E0,  /* cset Xd, hs (CSINC Xd, XZR, XZR, lo) */
    };

    if (cond < 0 || cond > 13) {
        fprintf(stderr, "Invalid condition code: %d\n", cond);
        abort();
    }

    if (cond >= 6 && cond <= 9 && !aarch64_last_cmp_fp) cond += 8;
    arm64_emit_u32(c, cset_encodings[cond] | (dst & 0x1F));
}

/* Unified conditional jump: IR cond -> B.cond bits [3:0] (lt/le/gt/ge/eq/ne
 * = B/D/C/A/0/1; unsigned 6-9 = lo/ls/hi/hs = 3/9/8/2; fusion never
 * produces FP JCOND, so 6-9 are integer unsigned here). */
static size_t aarch64_emit_jcond(ZeroCCCompiler *c, int cond, const char *label) {
    static const uint32_t b_cond_encodings[] = {
        0x5400000B, 0x5400000D,  /* CC_LT: b.lt, CC_LE: b.le */
        0x5400000C, 0x5400000A,  /* CC_GT: b.gt, CC_GE: b.ge */
        0x54000000,  /* CC_EQ: b.eq */
        0x54000001,  /* CC_NE: b.ne */
        0x54000003, 0x54000009,  /* unsigned <: b.lo, <=: b.ls */
        0x54000008, 0x54000002,  /* unsigned >: b.hi, >=: b.hs */
    };

    if (cond < 0 || cond > 9) {
        fprintf(stderr, "Invalid condition code: %d\n", cond);
        abort();
    }

    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, b_cond_encodings[cond]);
    (void)label;
    return patch_pos;
}

/* lnot dst, src - logical NOT (dst = src == 0 ? 1 : 0) */
static void aarch64_emit_lnot(ZeroCCCompiler *c, int dst, int src) {
    /* cmp src, #0 */
    aarch64_emit_cmp_zero(c, src);
    /* cset dst, eq (inverted: 0x1 at bits [15:12]) */
    aarch64_emit_sete(c, dst);
}

/* Forward decls for stores and variadic spill. */

/* param_save_int - save integer parameter (or x8 sret when param_idx == 8) */
static void aarch64_emit_param_save_int(ZeroCCCompiler *c, int param_idx, int32_t offset) {
    if (param_idx < 0 || param_idx > 8) return; /* Stack params handled by caller */
    int src_reg = (param_idx == 8) ? 8 : aarch64_int_arg_regs[param_idx];
    int base = zero_cc_frame_base_reg(c);
    int32_t imm = zero_cc_frame_disp(c, -offset); /* [base, #imm] */
    aarch64_emit_store(c, src_reg, base, imm);
}

/* param_save_fp - save FP parameter */
static void aarch64_emit_param_save_fp(ZeroCCCompiler *c, int param_idx, int32_t offset, int is_single) {
    if (param_idx < 0 || param_idx >= 8) return;
    int src_reg = aarch64_fp_arg_regs[param_idx];
    int base = zero_cc_frame_base_reg(c);
    int32_t imm = zero_cc_frame_disp(c, -offset); /* [base, #imm] */
    if (is_single == 5) {
        /* _Float16 parameter (FP-register ABI): store only the low 16
         * bits (the binary16 pattern) into the parameter's 2-byte slot. */
        aarch64_emit_store_half_fp(c, src_reg, base, imm);
    } else if (is_single == 2) {
        /* 128-bit vector / binary128 parameter: save all 16 bytes from qN. */
        aarch64_emit_vstore(c, src_reg, base, imm);
    } else if (is_single) {
        /* Sprint 115m: raw low-32 store - an external caller's float param
         * arrives as a float pattern in the low 32 of the register; the old
         * fcvt-narrowing store destroyed it. */
        aarch64_emit_store_single_fp_raw(c, src_reg, base, imm);
    } else {
        aarch64_emit_store_fp(c, src_reg, base, imm);
    }
}

/* variadic_spill - spill ALL argument registers (x0..x7, then f0..f7 as
 * 64-bit doubles) into the 16-slot save area. va_start points the streams
 * just past the slots consumed by named parameters, so the spill is
 * unconditional. (Was a no-op: variadic args were never accessible via
 * va_arg on AArch64.) */
static void aarch64_emit_variadic_spill(ZeroCCCompiler *c, int count, int32_t offset) {
    (void)count;
    int base = zero_cc_frame_base_reg(c);
    int gp_regs = BE(c)->conv->int_arg_reg_count;
    int fp_regs = BE(c)->conv->fp_arg_reg_count;
    for (int i = 0; i < gp_regs; i++) {
        int r = BE(c)->conv->int_arg_regs[i];
        aarch64_emit_store(c, r, base, -(offset + (int32_t)i * 8));
    }
    for (int i = 0; i < fp_regs; i++) {
        int r = BE(c)->conv->fp_arg_regs[i];
        aarch64_emit_store_fp(c, r, base, -(offset + (int32_t)(gp_regs + i) * 8));
    }
}

/* variadic_al_setup - setup for variadic argument access */
static void aarch64_emit_variadic_al_setup(ZeroCCCompiler *c, int num_fp_args) {
    /* No-op for AArch64 */
    (void)c; (void)num_fp_args;
}

/* vla_alloc - variable length array allocation */
static void aarch64_emit_vla_alloc(ZeroCCCompiler *c, int dst_reg, int size_reg) {
    /* x16 = sp */
    arm64_emit_u32(c, 0x910003F0);
    /* x16 = x16 - size_reg */
    arm64_emit_u32(c, 0xCB000210 | (size_reg << 16));
    /* sp = x16 */
    arm64_emit_u32(c, 0x9100021F);
    /* dst_reg = x16 */
    if (dst_reg != 16) {
        arm64_emit_u32(c, 0xAA1003E0 | dst_reg);
    }
}

/* atomic_cmpxchg - atomic compare and exchange */
static uint32_t aarch64_atomic_sz(int width) {
    /* LDXR/STXR size field (bits 31-30): 00 byte, 01 half, 10 word, 11 dword. */
    return (uint32_t)(width == 8 ? 3 : width == 4 ? 2 : width == 2 ? 1 : 0) << 30;
}

static void aarch64_emit_atomic_cmpxchg(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u; /* bases carry size=10 */
    /* Sprint 539: ldxr into dst clobbers any operand sharing dst's
     * register (regalloc may reuse it for desired/expected/addr);
     * each operand gets a distinct reserved guard (x15/x18/x17:
     * status is w16, a spilled expected reloads into x17). */
    if (dst == desired || dst == expected || dst == addr) {
        if (dst == addr) { aarch64_emit_mov_reg(c, 15, addr); addr = 15; }
        if (dst == desired) { aarch64_emit_mov_reg(c, 18, desired); desired = 18; }
        if (dst == expected) { aarch64_emit_mov_reg(c, 17, expected); expected = 17; }
    }
    /* 1: ldaxr dst, [addr] (Sprint 574: was ldxr -- relaxed, but the
     * compound-assignment contract is seq_cst) */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr << 5) | dst);
    /* cmp dst, expected */
    if (width == 8) {
        arm64_emit_u32(c, 0xEB00001F | (expected << 16) | (dst << 5));
    } else {
        arm64_emit_u32(c, 0x6B00001F | (expected << 16) | (dst << 5));
    }
    /* b.ne 2f (+12 bytes = +3 insns) */
    arm64_emit_u32(c, 0x54000061);
    /* stlxr w16, desired, [addr] */
    arm64_emit_u32(c, 0x8810FC00 | sz | (addr << 5) | desired);
    /* cbnz w16, 1b (-16 bytes = -4 insns) */
    arm64_emit_u32(c, 0x35FFFF90);
    /* 2: */
}

/* atomic_xadd - atomic add and return old value */
static void aarch64_emit_atomic_xadd(ZeroCCCompiler *c, int dst, int addr, int value, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u;
    if (dst == addr) { aarch64_emit_mov_reg(c, 15, addr); addr = 15; }
    if (dst == value) { aarch64_emit_mov_reg(c, 18, value); value = 18; }
    /* 1: ldaxr dst, [addr] */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr << 5) | dst);
    /* add x16/w16, dst, value */
    if (width == 8) {
        arm64_emit_u32(c, 0x8B000000 | (value << 16) | (dst << 5) | 16);
    } else {
        arm64_emit_u32(c, 0x0B000000 | (value << 16) | (dst << 5) | 16);
    }
    /* stlxr w17, w16/x16, [addr] */
    arm64_emit_u32(c, 0x8811FC00 | sz | (addr << 5) | 16);
    /* cbnz w17, 1b (-12 bytes = -3 insns) */
    arm64_emit_u32(c, 0x35FFFFB1);
}

/* atomic_xchg - atomic exchange */
static void aarch64_emit_atomic_xchg(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u;
    if (dst_reg == addr_reg) { aarch64_emit_mov_reg(c, 15, addr_reg); addr_reg = 15; }
    if (dst_reg == val_reg) { aarch64_emit_mov_reg(c, 18, val_reg); val_reg = 18; }
    /* 1: ldaxr dst, [addr] */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr_reg << 5) | dst_reg);
    /* stlxr w16, val, [addr] */
    arm64_emit_u32(c, 0x8810FC00 | sz | (addr_reg << 5) | val_reg);
    /* cbnz w16, 1b (-8 bytes = -2 insns) */
    arm64_emit_u32(c, 0x35FFFFD0);
}

static void aarch64_emit_atomic_or(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u;
    if (dst == addr) { aarch64_emit_mov_reg(c, 15, addr); addr = 15; }
    if (dst == val) { aarch64_emit_mov_reg(c, 18, val); val = 18; }
    /* 1: ldaxr dst, [addr] */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr << 5) | dst);
    /* op x16/w16, dst, val */
    arm64_emit_u32(c, (width == 8 ? 0xAA000000 : 0xAA000000 & 0x7FFFFFFFu) | (val << 16) | (dst << 5) | 16);
    /* stlxr w17, w16/x16, [addr] */
    arm64_emit_u32(c, 0x8811FC00 | sz | (addr << 5) | 16);
    /* cbnz w17, 1b */
    arm64_emit_u32(c, 0x35FFFFB1);
}

static void aarch64_emit_atomic_and(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u;
    if (dst == addr) { aarch64_emit_mov_reg(c, 15, addr); addr = 15; }
    if (dst == val) { aarch64_emit_mov_reg(c, 18, val); val = 18; }
    /* 1: ldaxr dst, [addr] */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr << 5) | dst);
    /* op x16/w16, dst, val */
    arm64_emit_u32(c, (width == 8 ? 0x8A000000 : 0x8A000000 & 0x7FFFFFFFu) | (val << 16) | (dst << 5) | 16);
    /* stlxr w17, w16/x16, [addr] */
    arm64_emit_u32(c, 0x8811FC00 | sz | (addr << 5) | 16);
    /* cbnz w17, 1b */
    arm64_emit_u32(c, 0x35FFFFB1);
}

static void aarch64_emit_atomic_xor(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t sz = aarch64_atomic_sz(width) ^ 0x80000000u;
    if (dst == addr) { aarch64_emit_mov_reg(c, 15, addr); addr = 15; }
    if (dst == val) { aarch64_emit_mov_reg(c, 18, val); val = 18; }
    /* 1: ldaxr dst, [addr] */
    arm64_emit_u32(c, 0x885FFC00 | sz | (addr << 5) | dst);
    /* op x16/w16, dst, val */
    arm64_emit_u32(c, (width == 8 ? 0xCA000000 : 0xCA000000 & 0x7FFFFFFFu) | (val << 16) | (dst << 5) | 16);
    /* stlxr w17, w16/x16, [addr] */
    arm64_emit_u32(c, 0x8811FC00 | sz | (addr << 5) | 16);
    /* cbnz w17, 1b */
    arm64_emit_u32(c, 0x35FFFFB1);
}


/* Sprint 574: 128-bit CAS via ldaxp/stlxp (baseline ARMv8.0 pair
 * exclusives, seq_cst; casp would need LSE). Operands normalize into
 * reserved registers (addr x15, expected x9/x10, desired x17/x18,
 * status w16) so a pool-register dst pair never aliases a source.
 * A spilled dst arrives as the scratch pair (x8,x17), aliasing
 * desired-lo: the desired pair is pushed around the ldaxp/cmp and
 * popped before stlxp, each retry. Slot operands load straight into
 * their reserved homes. */
static void aarch64_emit_atomic_cmpxchg128(ZeroCCCompiler *c, int dst_lo, int dst_hi,
                                           int addr_reg, int exp_lo, int exp_hi,
                                           int des_lo, int des_hi,
                                           int32_t dst_disp, int32_t addr_disp,
                                           int32_t exp_disp, int32_t des_disp) {
    int base = zero_cc_frame_base_reg(c);
    if (des_disp == INT32_MAX) {
        /* Preserve desired before addr/expected normalization can
         * clobber its registers; popped into x17/x18 below. */
        arm64_emit_u32(c, 0xA9BF0000u | ((uint32_t)des_hi << 10) | (31u << 5) | (uint32_t)des_lo); /* stp des,[sp,-16]! */
    }
    int32_t adj = (base == 31 && des_disp == INT32_MAX) ? 16 : 0;
    if (addr_disp != INT32_MAX) BE(c)->core.emit_load(c, 15, base, addr_disp + adj);
    else if (addr_reg != 15) aarch64_emit_mov_reg(c, 15, addr_reg);
    if (exp_disp != INT32_MAX) {
        BE(c)->core.emit_load(c, 9, base, exp_disp + adj);
        BE(c)->core.emit_load(c, 10, base, exp_disp - 8 + adj);
    } else {
        if (exp_lo != 9) aarch64_emit_mov_reg(c, 9, exp_lo);
        if (exp_hi != 10) aarch64_emit_mov_reg(c, 10, exp_hi);
    }
    if (des_disp != INT32_MAX) {
        BE(c)->core.emit_load(c, 17, base, des_disp + adj);
        BE(c)->core.emit_load(c, 18, base, des_disp - 8 + adj);
    } else {
        arm64_emit_u32(c, 0xA8C10000u | (18u << 10) | (31u << 5) | 17u); /* ldp x17,x18,[sp],16 */
    }
    /* Actual lands in x8/x11: no stack traffic between ldaxp and
     * stlxp (an intervening ldp clears the exclusive monitor under
     * QEMU and the store-exclusive fails forever). */
    arm64_emit_u32(c, 0xC87F8000u | (11u << 10) | (15u << 5) | 8u); /* 1: ldaxp x8,x11,[x15] */
    arm64_emit_u32(c, 0xEB00001Fu | (9u << 16) | (8u << 5));        /* cmp x8,x9 */
    arm64_emit_u32(c, 0x54000000u | (5u << 5) | 1u);                /* b.ne 2f */
    arm64_emit_u32(c, 0xEB00001Fu | (10u << 16) | (11u << 5));      /* cmp x11,x10 */
    arm64_emit_u32(c, 0x54000000u | (3u << 5) | 1u);                /* b.ne 2f */
    arm64_emit_u32(c, 0xC8208000u | (16u << 16) | (18u << 10) | (15u << 5) | 17u); /* stlxp w16,x17,x18,[x15] */
    arm64_emit_u32(c, 0x35000010u | ((uint32_t)(-6 & 0x7FFFF) << 5)); /* cbnz w16,1b */
    /* 2: actual in x8/x11 */
    if (dst_disp != INT32_MAX) {
        BE(c)->core.emit_store(c, 8, base, dst_disp);
        BE(c)->core.emit_store(c, 11, base, dst_disp - 8);
    } else {
        if (dst_lo != 8) aarch64_emit_mov_reg(c, dst_lo, 8);
        if (dst_hi != 11) aarch64_emit_mov_reg(c, dst_hi, 11);
    }
}

static void aarch64_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    aarch64_emit_atomic_cmpxchg(c, dst, addr, expected, desired, width);
    /* cset dst, eq */
    arm64_emit_u32(c, 0x1A9F17E0 | (dst & 0x1F));
}

/* zero_san (Sprint 163): compare-based signed-overflow check + trap.
 * `res` holds the raw result of the preceding add/sub/mul; `a`, `b` are the
 * two clean operands (dead after this check, so clobbered in place).
 * Encodings verified against aarch64-linux-gnu-as (Sprint 163):
 *   sxtw Xd,Wn=0x93407C00|Wn<<5|Xd  eor/and Rd,Rn,Rm=0xCx000000|Rm<<16|Rn<<5|Rd
 *   cmp Rn,Rm=0xEB00001F|Rm<<16|Rn<<5  smulh Rd,Rn,Rm=0x9B407C00|Rm<<16|Rn<<5|Rd
 *   asr Rd,Rn,#63=0x937FFC00|Rn<<5|Rd  b.eq/b.pl skip-1=0x54000040/0x54000045
 *   brk #0=0xD4200000
 * Follow-on (Sprint 166) div-zero / shift-count encodings, also verified
 * against aarch64-linux-gnu-as (Rn is in bits 9:5, Rd=31/XZR):
 *   cbnz Xn,+4=0xB5000040|Xn
 *   cmp Xn,#imm=0xF100001F|imm<<10|Xn<<5   (x5,#0=0xF10000BF, x5,#32=0xF10080BF)
 *   b.ge +4=0x5400004A  b.lt +4=0x5400004B
 *   brk #0=0xD4200000 */

void aarch64_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* Load from [base_reg + offset]
     * For positive 8-byte aligned offsets (0 to 4095): use LDR (scaled)
     * For negative offsets (-256 to 255): use LDUR (unscaled)
     */
    if (offset >= 0 && offset <= 4095 && (offset % 8) == 0) {
        /* LDR (64-bit, scaled): 0xF9400000 | ((offset/8) << 10) | (base << 5) | dst */
        arm64_emit_u32(c, 0xF9400000 | (((offset / 8) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* LDUR (64-bit, unscaled): 0xF8400000 | (imm9<<12) | (base<<5) | dst */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xF8400000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        /* Large offset: LDR (register) [base, x16]. In this addressing mode
         * X31=SP is legal, whereas in register ADD/SUB Rn=31 encodes XZR
         * (an `add x16, sp, x16` is therefore invalid). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xF8606800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
}

void aarch64_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    /* Store to [base_reg + offset]
     * For positive 8-byte aligned offsets (0 to 4095): use STR (scaled)
     * For negative offsets (-256 to 255): use STUR (unscaled)
     */
    if (offset >= 0 && offset <= 4095 && (offset % 8) == 0) {
        /* STR (64-bit, scaled): 0xF9000000 | ((offset/8) << 10) | (base << 5) | src */
        arm64_emit_u32(c, 0xF9000000 | (((offset / 8) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* STUR (64-bit, unscaled): 0xF8000000 | (imm9<<12) | (base<<5) | src */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xF8000000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else {
        /* Large offset: STR (register) [base, x16] (X31=SP is legal here;
         * see aarch64_emit_load). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xF8206800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    }
}

static size_t aarch64_emit_jmp(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    /* b label - placeholder for patching */
    arm64_emit_u32(c, 0x14000000);  /* b . (placeholder) */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jeq(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0x0);  /* b.eq */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jne(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0x1);  /* b.ne */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jlt(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0xB);  /* b.lt (signed) */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jle(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0xD);  /* b.le (signed) */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jgt(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0xC);  /* b.gt (signed) */
    (void)label;
    return patch_pos;
}

static size_t aarch64_emit_jge(ZeroCCCompiler *c, const char *label) {
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x54000000 | 0xA);  /* b.ge (signed) */
    (void)label;
    return patch_pos;
}

void aarch64_emit_call(ZeroCCCompiler *c, const char *func_name) {
    /* bl label */
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x94000000);  /* bl . (placeholder) */

    /* Add relocation entry for linker to patch */
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = patch_pos;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
        r->is_call = true;
    } else {
        zero_cc_reloc_overflow_note(c);
    }
}

static void aarch64_emit_ret(ZeroCCCompiler *c) {
    /* ret */
    arm64_emit_u32(c, 0xD65F03C0);
}

/* sar dst_reg, src1, src2 (arithmetic shift right: dst = src1 >> src2) */
static void aarch64_emit_sar(ZeroCCCompiler *c, int dst_reg, int src1, int src2) {
    /* asr dst, src1, src2: ASRV */
    arm64_emit_u32(c, 0x9AC02800 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst_reg & 0x1F));
}

/* call [reg] - call through register */
static void aarch64_emit_call_reg(ZeroCCCompiler *c, int reg) {
    /* blr reg */
    arm64_emit_u32(c, 0xD63F0000 | (reg << 5));
}

/* jmp [reg] - indirect jump through register */
static void aarch64_emit_jmp_reg(ZeroCCCompiler *c, int reg) {
    /* br reg */
    arm64_emit_u32(c, 0xD61F0000 | ((reg & 0x1F) << 5));
}

/* adr dst_reg, label - load label address PC-relative */
static size_t aarch64_emit_lea_label(ZeroCCCompiler *c, int dst_reg) {
    size_t patch_pos = me_get_offset(c);
    uint32_t insn = 0x10000000 | (dst_reg & 0x1F); /* ADR dst_reg, 0 */
    arm64_emit_u32(c, insn);
    return patch_pos;
}

static void aarch64_emit_stack_guard_init(ZeroCCCompiler *c, int32_t slot_off) {
    uint32_t adrp = 0x90000000u | 16u;
    uint32_t add  = 0x91000000u | (16u << 5) | 16u;
    arm64_emit_u32(c, adrp);
    arm64_emit_u32(c, add);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__stack_chk_guard");
        r->is_call = false;
    }
    arm64_emit_u32(c, 0xF9400210u); /* ldr x16, [x16] */
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    aarch64_emit_store(c, 16, base_reg, disp);
    arm64_emit_u32(c, 0xD2800010u); /* mov x16, #0 */
}

static void aarch64_emit_stack_guard_check(ZeroCCCompiler *c, int32_t slot_off) {
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    aarch64_emit_load(c, 16, base_reg, disp);
    uint32_t adrp = 0x90000000u | 17u;
    uint32_t add  = 0x91000000u | (17u << 5) | 17u;
    arm64_emit_u32(c, adrp);
    arm64_emit_u32(c, add);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__stack_chk_guard");
        r->is_call = false;
    }
    arm64_emit_u32(c, 0xF9400231u); /* ldr x17, [x17] */
    arm64_emit_u32(c, 0xEB110210u); /* subs x16, x16, x17 */
    arm64_emit_u32(c, 0x54000040u); /* b.eq +8 (skip bl) */
    aarch64_emit_call(c, "__stack_chk_fail");
}

/* stack_align - ensure 16-byte stack alignment (AArch64 already handles this) */
static void aarch64_emit_stack_align(ZeroCCCompiler *c, uint8_t alignment) {
    /* AArch64 ABI requires 16-byte alignment.
     * This is typically handled by prologue/epilogue. */
    (void)c;
    (void)alignment;
}

/* add_imm dst_reg, imm (add immediate) */
static void aarch64_emit_add_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    if (imm >= 0) {
        /* add dst, dst, #imm - Rn=Rd=dst_reg */
        arm64_emit_u32(c, 0x91000000 | (((uint32_t)imm & 0xFFF) << 10) | ((dst_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        /* sub dst, dst, #-imm - Rn=Rd=dst_reg */
        arm64_emit_u32(c, 0xD1000000 | (((uint32_t)(-imm) & 0xFFF) << 10) | ((dst_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
}

/* sub_imm dst_reg, imm (subtract immediate) */
static void aarch64_emit_sub_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    if (imm >= 0) {
        /* sub dst, dst, #imm - Rn=Rd=dst_reg */
        arm64_emit_u32(c, 0xD1000000 | (((uint32_t)imm & 0xFFF) << 10) | ((dst_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        /* add dst, dst, #-imm - Rn=Rd=dst_reg */
        arm64_emit_u32(c, 0x91000000 | (((uint32_t)(-imm) & 0xFFF) << 10) | ((dst_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
}

/* inc dst_reg (increment) */
static void aarch64_emit_inc(ZeroCCCompiler *c, int dst_reg) {
    /* add dst, dst, #1 */
    arm64_emit_u32(c, 0x91000400 | (dst_reg << 5) | dst_reg);
}

/* dec dst_reg (decrement) */
static void aarch64_emit_dec(ZeroCCCompiler *c, int dst_reg) {
    /* sub dst, dst, #1 */
    arm64_emit_u32(c, 0xD1000400 | (dst_reg << 5) | dst_reg);
}

/* Sprint 115m: raw 4-byte ABI-float access - the register's low 32 bits ARE
 * the float pattern; no fcvt through the double-width scalar model. */



static void aarch64_emit_const(ZeroCCCompiler *c, int64_t value) {
    aarch64_emit_mov_imm(c, 0, value);
}

static void aarch64_emit_stack_adjust(ZeroCCCompiler *c, int32_t delta) {
    if (delta == 0) return;

    /* ADD/SUB (immediate): unscaled 12-bit byte offset
     * Base for add sp, sp, #0: 0x910003FF
     * Base for sub sp, sp, #0: 0xD10003FF
     * Rn = Rd = sp = 31, imm12 in bits 21:10
     */
    if (delta > 0) {
        arm64_emit_u32(c, 0x910003FF | (((uint32_t)delta & 0xFFF) << 10));
    } else {
        arm64_emit_u32(c, 0xD10003FF | (((uint32_t)(-delta) & 0xFFF) << 10));
    }
}

static void aarch64_emit_push_reg(ZeroCCCompiler *c, int reg) {
    /* str reg, [sp, #-8]!  (exactly 8 bytes - the OP_CALL lowering's
     * stack-arg cleanup and extra_sp tracking both assume 8-byte
     * pushes; the old 16-byte `stp reg, x16` pair left garbage words
     * interleaved in the caller-arg area of every >8-arg call). */
    arm64_emit_u32(c, 0xF81F8FE0u | (uint32_t)(reg & 0x1F));
}

static void aarch64_emit_pop_reg(ZeroCCCompiler *c, int reg) {
    /* ldr reg, [sp], #8 */
    arm64_emit_u32(c, 0xF84087E0u | (uint32_t)(reg & 0x1F));
}

static void aarch64_emit_stack_arg(ZeroCCCompiler *c, int reg, int pos, int slot_sz, int32_t fp_reg, int32_t extra_sp) {
    (void)slot_sz; (void)extra_sp;
    /* AArch64 AAPCS: stack args at fp + 8 + pos*8 (fp is x29) */
    int32_t off = 8 + pos * 8;
    if (BE(c)->core.emit_store) {
        BE(c)->core.emit_store(c, reg, fp_reg, off);
    }
}

static void aarch64_emit_label(ZeroCCCompiler *c, const char *name) {
    (void)c; (void)name;
}

static inline void aarch64_emit_fp_sqrt(ZeroCCCompiler *c, int dst, int src) {
    /* fsqrt dD, dN - scalar double-precision */
    arm64_emit_u32(c, 0x1E61C000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}



static size_t aarch64_patch_jmp(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset) {
    if (patch_offset + 4 <= c->out.text_section.length) {
        uint8_t *buf = (uint8_t *)c->out.text_section.data;
        uint32_t *insn = (uint32_t*)(buf + patch_offset);

        if ((*insn & 0x9F000000) == 0x10000000) {
            /* ADR Rd, label: 21-bit signed byte offset */
            int32_t byte_delta = (int32_t)(target_offset - patch_offset);
            *insn = (*insn & 0x9F00001F) | ((byte_delta & 3) << 29) | (((byte_delta >> 2) & 0x7FFFF) << 5);
        } else if ((*insn & 0xFF000010) == 0x54000000) {
            /* B.COND: 19-bit offset in bits [23:5], preserve condition in bits [3:0] */
            int32_t rel = (int32_t)((target_offset - patch_offset) >> 2);
            *insn = (*insn & 0xFF00001F) | ((rel & 0x7FFFF) << 5);
        } else {
            /* Unconditional B/BL: 26-bit offset */
            int32_t rel = (int32_t)((target_offset - patch_offset) >> 2);
            *insn = (*insn & 0xFC000000) | (rel & 0x03FFFFFF);
        }
    }
    return patch_offset;
}

/* Resolve all label patches for AArch64 */
static void aarch64_resolve_labels(ZeroCCCompiler *c) {
    for (int i = 0; i < c->label_count; i++) {
        size_t target = c->labels[i].offset;
        for (int j = 0; j < c->labels[i].patch_count; j++) {
            size_t patch_offset = c->labels[i].patches[j];

            if (patch_offset + 4 <= c->out.text_section.length) {
                uint8_t *buf = (uint8_t *)c->out.text_section.data;
                uint32_t *insn = (uint32_t*)(buf + patch_offset);
                int32_t rel = (int32_t)((target - patch_offset) >> 2);

                /* Check if this is a conditional branch (0x54xxxxxx) or unconditional */
                if ((*insn & 0xFF000010) == 0x54000000) {
                    /* B.COND: 19-bit offset in bits [23:5], preserve condition in bits [3:0] */
                    *insn = (*insn & 0xFF00001F) | ((rel & 0x7FFFF) << 5);
                } else {
                    /* Unconditional B/BL: 26-bit offset */
                    *insn = (*insn & 0xFC000000) | (rel & 0x03FFFFFF);
                }
            }
        }
    }
}



static void aarch64_emit_test(ZeroCCCompiler *c, int src1, int src2) {
    /* tst Xn, Xm -> ands xzr, Xn, Xm (64-bit) */
    arm64_emit_u32(c, 0xEA00001F | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5));
}

static void aarch64_emit_cqo(ZeroCCCompiler *c) {
    (void)c;
}

static void aarch64_emit_idiv(ZeroCCCompiler *c, int src) {
    /* sdiv X0, X0, Xn (signed; sdiv base = 0x9AC00C00) */
    arm64_emit_u32(c, 0x9AC00C00 | ((src & 0x1F) << 16) | 0x0);
}

static void aarch64_emit_lea(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    /* lea dst, [base + offset]
     * ADD/SUB (immediate): 12-bit unscaled offset, 0 to 4095, or
     * 12-bit x 4096 (sh bit, covers up to 4095*4096 = 16 MiB).
     * CRITICAL: SP cannot be the Rm of an ADD (register) - encoding
     * register 31 there is xzr, so `add dst, dst, sp` silently becomes
     * `add dst, dst, xzr`. Large offsets must therefore stay in the
     * immediate form, never mov+add-reg. */
    if (offset >= 0 && offset <= 4095) {
        /* add dst, base, #offset */
        arm64_emit_u32(c, 0x91000000 | (((uint32_t)offset & 0xFFF) << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else if (offset >= -4096 && offset < 0) {
        /* sub dst, base, #-offset */
        arm64_emit_u32(c, 0xD1000000 | (((uint32_t)(-offset) & 0xFFF) << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else if (offset > 4095 && offset % 4096 == 0 && offset <= 4095 * 4096) {
        /* add dst, base, #offset/4096, LSL #12 */
        uint32_t imm12 = (uint32_t)(offset / 4096) & 0xFFF;
        arm64_emit_u32(c, 0x91000000 | (1u << 22) | (imm12 << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else if (offset < -4096 && offset % 4096 == 0 && -offset <= 4095 * 4096) {
        /* sub dst, base, #-offset/4096, LSL #12 */
        uint32_t imm12 = (uint32_t)(-offset / 4096) & 0xFFF;
        arm64_emit_u32(c, 0xD1000000 | (1u << 22) | (imm12 << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else if (base == c->tgt.isa_backend->sp_reg) {
        /* SP base with an arbitrary large offset: add the low 12 bits,
         * then the remainder (multiple of 4096, via LSL #12) in a
         * second immediate add (dst is a GPR here, so this is legal). */
        int32_t lo = offset % 4096;          /* -4095..4095 */
        int32_t hi = offset - lo;            /* multiple of 4096 */
        if (lo >= 0) {
            arm64_emit_u32(c, 0x91000000 | ((uint32_t)lo << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
        } else {
            arm64_emit_u32(c, 0xD1000000 | ((uint32_t)(-lo) << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
        }
        uint32_t imm12 = (uint32_t)(abs(hi) / 4096) & 0xFFF;
        if (hi >= 0) {
            arm64_emit_u32(c, 0x91000000 | (1u << 22) | (imm12 << 10) | ((dst & 0x1F) << 5) | (dst & 0x1F));
        } else {
            arm64_emit_u32(c, 0xD1000000 | (1u << 22) | (imm12 << 10) | ((dst & 0x1F) << 5) | (dst & 0x1F));
        }
    } else {
        /* Non-SP base (e.g. x29) with a large offset: load immediate then
         * register-add (SP is the only register illegal as Rm here). */
        aarch64_emit_mov_imm(c, dst, offset);
        arm64_emit_u32(c, 0x8B000000 | ((base & 0x1F) << 16) | ((dst & 0x1F) << 5) | (dst & 0x1F));
    }
}



static void aarch64_emit_mod(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* Modulo: dst = src1 % src2
     * ARM64: tmp = src1 / src2; dst = src1 - tmp * src2
     * Use x16 (IP0 - caller-saved scratch) as temporary */
    int tmp = 16; /* x16 */

    /* tmp = src1 / src2 (sdiv/udiv tmp, src1, src2; sign flag set by the
     * emission loop - sdiv=0x9AC00C00, udiv=0x9AC00800) */
    arm64_emit_u32(c, (c->lowering.div_is_unsigned ? 0x9AC00800u : 0x9AC00C00u)
                    | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (tmp & 0x1F));

    /* dst = src1 - (tmp * src2) (msub dst, tmp, src2, src1)
     * msub: 0x9B008000 | (Rm << 16) | (Ra << 10) | (Rn << 5) | Rd */
    arm64_emit_u32(c, 0x9B008000 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 10) | ((tmp & 0x1F) << 5) | (dst & 0x1F));
}

/* =====================================================================
 * Phase 3b (cross-ISA): trampoline stub for a capturing nested function.
 *
 * `fp = f2; fp(x)` cannot call the mangled nested function directly: its
 * ABI has the hidden capture parameters. The stub (emitted right after
 * the nested fn in the same text image) takes the USER arguments, loads
 * the captures from the static ctx object, re-places everything in the
 * nested fn's argument slots and `bl`s the real function. The real fn's
 * `ret` lands on the epilogue below, returning to the ORIGINAL caller.
 *
 * AAPCS64 streams: GPR units take consecutive x0..x7 slots, FP units
 * d0..d7 (complex = 2). >16B struct/union = one GPR unit (hidden
 * pointer - zerocc's convention, matches the prologue). A >16B by-value
 * STRUCT capture is copied from ctx into the stub's frame and its
 * address is passed. A >16B struct RETURN adds nothing: the sret
 * pointer travels in x8 (Indirect Result Location Register) and is
 * never touched by the stub.
 *
 * Frame layout (x29 = entry_sp - 16, stp x29,x30,[sp,#-16]!):
 *   [x29+16]            LR (saved by the prologue, NOT pushed - bl links
 *                       into x30 and leaves SP untouched, like jal)
 *   [x29+16+8m]         entry stack unit m (the caller's call stack;
 *                       stack arg 0 sits at [entry_sp])
 *   [x29-8-8g]          entry GPR arg saves (x0..x7)
 *   [x29-80-16f]        entry FP arg saves (d0..d7)
 *   [x29-208-8s]        entry stack unit saves
 *   [x29-208-8m-32c-8w] >16B by-value capture copies (word w of c)
 * Scratch: x9 = ctx base, x10/x11 = GPR temps, d9/d10 = FP temps.
 * ===================================================================== */

/* ARM64 backend instance */

/* AArch64 VREG mapping: strip VREG_TAG_BIT if passed a VREG_* token */
static int aarch64_get_int_reg(int vreg) {
    return zc_temp_is_vreg((uint32_t)vreg) ? zc_vreg_hw_num((uint32_t)vreg) : vreg;
}
static int aarch64_get_fp_reg(int vreg) {
    return zc_temp_is_vreg((uint32_t)vreg) ? zc_vreg_hw_num((uint32_t)vreg) : vreg;
}

/* simd128 capability group for aarch64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
static ZeroCCBackendSIMD128 aarch64_simd128 = {
    .emit_mov128 = aarch64_emit_mov128,
    .emit_mov128_imm = aarch64_emit_mov128_imm,
    .patch_jmp = aarch64_patch_jmp,
    .resolve_labels = aarch64_resolve_labels,
    .emit_vload = aarch64_emit_vload,
    .emit_vstore = aarch64_emit_vstore,
    .emit_cvttsd2ss = aarch64_emit_fp_cvttsd2ss,
    .emit_v128_hadd = aarch64_emit_v128_hadd,
    .emit_v128_hmin = aarch64_emit_v128_hmin,
    .emit_v128_hmax = aarch64_emit_v128_hmax,
    .emit_v128_load_strided = aarch64_emit_v128_load_strided,
    .emit_v128_store_strided = aarch64_emit_v128_store_strided, .emit_v128_load_widen = aarch64_emit_v128_load_widen, .emit_v128_store_narrow = aarch64_emit_v128_store_narrow,
    .emit_v128_gather = aarch64_emit_v128_gather,
    .emit_v128_scatter = aarch64_emit_v128_scatter,
    .emit_v128_cmp = aarch64_emit_v128_cmp, .emit_v128_mulhi = aarch64_emit_v128_mulhi,
    .emit_v128_shr_imm = aarch64_emit_v128_shr_imm, .emit_v128_select = aarch64_emit_v128_select,
    .emit_v128_hadd_asm = aarch64_emit_v128_hadd_asm,
    .emit_v128_hmin_asm = aarch64_emit_v128_hmin_asm,
    .emit_v128_hmax_asm = aarch64_emit_v128_hmax_asm,
    .emit_cvtss2sd = aarch64_emit_fp_cvtss2sd,
    .emit_cvtsi2ss = aarch64_emit_fp_cvtsi2ss,
    .emit_cvtsd2ss = aarch64_emit_fp_cvtsd2ss,
};

/* sve capability group for aarch64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
static ZeroCCBackendSVE aarch64_sve = {
    .emit_sve_ptrue = aarch64_emit_sve_ptrue,
    .emit_sve_pfalse = aarch64_emit_sve_pfalse,
    .emit_sve_pstr = aarch64_emit_sve_pstr,
    .emit_sve_pldr = aarch64_emit_sve_pldr,
    .emit_sve_whilelt = aarch64_emit_sve_whilelt,
    .emit_sve_cnt = aarch64_emit_sve_cnt,
    .emit_sve_ld1 = aarch64_emit_sve_ld1, .emit_sve_st1 = aarch64_emit_sve_st1,
    .emit_sve_ld1_widen = aarch64_emit_sve_ld1_widen, .emit_sve_st1_narrow = aarch64_emit_sve_st1_narrow,
    .emit_sve_add = aarch64_emit_sve_add,
    .emit_sve_sub = aarch64_emit_sve_sub,
    .emit_sve_mul = aarch64_emit_sve_mul,
    .emit_sve_div = aarch64_emit_sve_div,
    .emit_sve_and = aarch64_emit_sve_and,
    .emit_sve_orr = aarch64_emit_sve_orr,
    .emit_sve_eor = aarch64_emit_sve_eor,
    .emit_sve_cmp = aarch64_emit_sve_cmp,
    .emit_sve_addv = aarch64_emit_sve_addv,
    .emit_sve_qadd = aarch64_emit_sve_qadd,
    .emit_sve_qsub = aarch64_emit_sve_qsub,
    .emit_sve_bic = aarch64_emit_sve_bic,
    .emit_sve_sel = aarch64_emit_sve_sel,
    .emit_sve_red = aarch64_emit_sve_red,
    .emit_sve_shift = aarch64_emit_sve_shift,
    .emit_sve_minmax = aarch64_emit_sve_minmax,
    .emit_sve_mla = aarch64_emit_sve_mla,
    .emit_sve_unary = aarch64_emit_sve_unary,
    .emit_sve_mulh = aarch64_emit_sve_mulh,
    .emit_sve_rev = aarch64_emit_sve_rev, .emit_sve_dup = aarch64_emit_sve_dup,
};

/* int128 capability group for aarch64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
/* The RVV group holds a few generic shuffle/convert emitters that AArch64
 * also provides; the rest of the group stays NULL. */
static ZeroCCBackendRVV aarch64_rvv;

static ZeroCCBackendInt128 aarch64_int128 = {
    .emit_add128 = aarch64_emit_add128,
    .emit_sub128 = aarch64_emit_sub128,
    .emit_mul128 = aarch64_emit_mul128,
    .emit_mul128_spilled = aarch64_emit_mul128_spilled,
    .emit_mul128_mixed = aarch64_emit_mul128_mixed,
    .emit_and128 = aarch64_emit_and128,
    .emit_or128 = aarch64_emit_or128,
    .emit_xor128 = aarch64_emit_xor128,
    .emit_not128 = aarch64_emit_not128,
    .emit_neg128 = aarch64_emit_neg128,
    .emit_load128 = aarch64_emit_load128,
    .emit_store128 = aarch64_emit_store128,
    .emit_zext64_128 = aarch64_emit_zext64_128,
    .emit_sext64_128 = aarch64_emit_sext64_128,
    .emit_trunc128_64 = aarch64_emit_trunc128_64,
};

ZeroCCISABackend aarch64_backend = {  /* writable: ASM emit pointers are filled in lazily */
    .isa = ISA_AARCH64,
    .regs = &aarch64_regs,
    .conv = &aarch64_conv,
    .fp_reg = 29,  /* x29 */
    .sp_reg = 31,  /* sp */
    .scratch_reg1 = 9,                         /* x9 (non-argument/return) */
    .scratch_reg2 = 10,                        /* x10 (non-argument/return) */
    .fp_scratch_reg1 = 15,                     /* d15 - outside XMM pool 0-7 */
    .fp_scratch_reg2 = 14,                     /* d14 - outside XMM pool 0-7 */
    /* 128-bit spill scratch (reserved; not in the 64-bit or GPR128 pools, and
     * NOT x9/x10 which the AArch64 mul128 uses as internal scratch, and NOT
     * x16 which is the dedicated large-offset address scratch):
     * pair0 = (x8, x17), pair1 = (x15, x18). */
    .g128_scratch_lo = {8, 15},
    .g128_scratch_hi = {17, 18},
    .g128_scratch_pair_count = 2,
    .callee_save_frame_reserve = 96,           /* 12 callee-saved regs: x19-x30 */

    .core.emit_prologue = aarch64_emit_prologue,
    .core.emit_leave = aarch64_emit_leave,
    .core.emit_epilogue = aarch64_emit_epilogue,
    .core.get_code_offset = aarch64_get_code_offset,
    .core.emit_stack_guard_init = aarch64_emit_stack_guard_init,
    .core.emit_stack_guard_check = aarch64_emit_stack_guard_check,

    .core.emit_prologue_asm = aarch64_emit_prologue_asm,
    .core.emit_epilogue_asm = aarch64_emit_epilogue_asm,
    .core.get_hw_reg_name = aarch64_get_hw_reg_name,
    .core.get_vec_reg_name = aarch64_get_vec_reg_name,

    .core.emit_mov_imm = aarch64_emit_mov_imm,
    .core.emit_add = aarch64_emit_add,
    .core.emit_sub = aarch64_emit_sub,
    .core.emit_mul = aarch64_emit_mul,
    .core.emit_div = aarch64_emit_div,
    .core.emit_mod = aarch64_emit_mod,
    .core.emit_and = aarch64_emit_and,
    .core.emit_or = aarch64_emit_or,
    .core.emit_xor = aarch64_emit_xor,
    .core.emit_shl = aarch64_emit_shl,
    .core.emit_cmp = aarch64_emit_cmp,
    .core.emit_alu_imm = aarch64_emit_alu_imm,
    .core.emit_cmp_imm = aarch64_emit_cmp_imm,
    .core.alu_imm_encodable = aarch64_alu_imm_encodable,
    .core.emit_cond_set = aarch64_emit_cond_set,
    .core.emit_neg = aarch64_emit_neg,
    .core.emit_extend = aarch64_emit_extend,
    .core.emit_mov_reg = aarch64_emit_mov_reg,
    .core.emit_not = aarch64_emit_not,
    .core.emit_shr = aarch64_emit_shr,
    .core.emit_test = aarch64_emit_test,
    .core.emit_cqo = aarch64_emit_cqo,
    .core.emit_idiv = aarch64_emit_idiv,
    .core.emit_lea = aarch64_emit_lea,

    /* GNU __int128 (Sprint 109) */


    /* VREG mapping */
    .core.get_int_reg = aarch64_get_int_reg,
    .core.get_fp_reg = aarch64_get_fp_reg,

    .core.emit_load = aarch64_emit_load,
    .core.emit_store = aarch64_emit_store,

    .core.emit_deref = aarch64_emit_deref,
    .core.emit_load_32 = aarch64_emit_load_32,
    .core.emit_load_16 = aarch64_emit_load_16,
    .core.emit_load_byte = aarch64_emit_load_byte,
    .core.emit_store_64 = aarch64_emit_store_64,
    .core.emit_store_32 = aarch64_emit_store_32,
    .core.emit_store_16 = aarch64_emit_store_16,
    .core.emit_store_byte = aarch64_emit_store_byte,
    .core.emit_lea_rip = aarch64_emit_lea_rip,

    .core.emit_jmp = aarch64_emit_jmp,
    .core.emit_jeq = aarch64_emit_jeq,
    .core.emit_jne = aarch64_emit_jne,
    .core.emit_jlt = aarch64_emit_jlt,
    .core.emit_jle = aarch64_emit_jle,
    .core.emit_jgt = aarch64_emit_jgt,
    .core.emit_jge = aarch64_emit_jge,
    .core.emit_jcond = aarch64_emit_jcond,
    .core.emit_setl = aarch64_emit_setl,
    .core.emit_setle = aarch64_emit_setle,
    .core.emit_setg = aarch64_emit_setg,
    .core.emit_setge = aarch64_emit_setge,
    .core.emit_sete = aarch64_emit_sete,
    .core.emit_setne = aarch64_emit_setne,
    .core.emit_cmp_zero = aarch64_emit_cmp_zero,
    .core.emit_lnot = aarch64_emit_lnot,
    .core.emit_call = aarch64_emit_call,
    .core.emit_call_reg = aarch64_emit_call_reg,
    .core.emit_jmp_reg = aarch64_emit_jmp_reg,
    .core.emit_lea_label = aarch64_emit_lea_label,
    .core.emit_syscall = aarch64_emit_syscall,
    .core.emit_clone = aarch64_emit_clone,
    .core.emit_ret = aarch64_emit_ret,

    .core.emit_load_fp = aarch64_emit_load_fp,
    .core.emit_store_fp = aarch64_emit_store_fp,
    .core.emit_vloadsd = aarch64_emit_load_fp,
    .core.emit_vstoredsd = aarch64_emit_store_fp,
    .core.emit_vloadss = aarch64_emit_load_single_fp,
    .core.emit_vstoress = aarch64_emit_store_single_fp,
    .core.emit_vloadss_raw = aarch64_emit_load_single_fp_raw,
    .core.emit_vstoress_raw = aarch64_emit_store_single_fp_raw,
    .core.emit_vaddps = aarch64_emit_vaddps,
    .core.emit_vsubps = aarch64_emit_vsubps,
    .core.emit_vmulps = aarch64_emit_vmulps,
    .core.emit_vdivps = aarch64_emit_vdivps,
    .core.emit_vaddpd = aarch64_emit_vaddpd,
    .core.emit_vsubpd = aarch64_emit_vsubpd,
    .core.emit_vmulpd = aarch64_emit_vmulpd,
    .core.emit_vdivpd = aarch64_emit_vdivpd,
    .core.emit_vpaddb = aarch64_emit_vpaddb,
    .core.emit_vpsubb = aarch64_emit_vpsubb,
    .core.emit_vpaddw = aarch64_emit_vpaddw,
    .core.emit_vpsubw = aarch64_emit_vpsubw,
    .core.emit_vpmullw = aarch64_emit_vpmullw,
    .core.emit_vpaddd = aarch64_emit_vpaddd,
    .core.emit_vpsubd = aarch64_emit_vpsubd,
    .core.emit_vpmulld = aarch64_emit_vpmulld,
    .core.emit_vmovaps = aarch64_emit_vmovaps,
    .core.emit_vandps = aarch64_emit_vandps,
    .core.emit_vorps = aarch64_emit_vorps,
    .core.emit_vxorps = aarch64_emit_vxorps,

    /* ARM SVE Scalable Vector Extension (Sprint 203) */
    .core.emit_load_fp_rodata = aarch64_emit_load_fp_rodata,
    .core.emit_fp_add = aarch64_emit_fp_add,
    .core.emit_fp_sub = aarch64_emit_fp_sub,
    .core.emit_fp_mul = aarch64_emit_fp_mul,
    .core.emit_fp_div = aarch64_emit_fp_div,
    .core.emit_fp_neg = aarch64_emit_fp_neg,
    .core.emit_fp_cmp = aarch64_emit_fp_cmp,
    .core.emit_fp_cvtsi = aarch64_emit_fp_cvtsi,
    .core.emit_fp_cvtsf = aarch64_emit_fp_cvtsf,
    .core.emit_fp_cvth2d = aarch64_emit_fp_cvth2d,
    .core.emit_fp_cvtd2h = aarch64_emit_fp_cvtd2h,
    .core.emit_fp_mov = aarch64_emit_fp_mov,

    .core.emit_const = aarch64_emit_const,
    .core.emit_stack_adjust = aarch64_emit_stack_adjust,
    .core.emit_stack_align = aarch64_emit_stack_align,
    .core.emit_push_reg = aarch64_emit_push_reg,
    .core.emit_pop_reg = aarch64_emit_pop_reg,
    .core.emit_stack_arg = aarch64_emit_stack_arg,
    .core.emit_add_imm = aarch64_emit_add_imm,
    .core.emit_sub_imm = aarch64_emit_sub_imm,
    .core.emit_inc = aarch64_emit_inc,
    .core.emit_dec = aarch64_emit_dec,
    .core.emit_sar = aarch64_emit_sar,
    .core.emit_label = aarch64_emit_label,

    /* ABI and special operations */
    .core.emit_param_save_int = aarch64_emit_param_save_int,
    .core.emit_param_save_fp = aarch64_emit_param_save_fp,
    .core.emit_variadic_spill = aarch64_emit_variadic_spill,
    .core.emit_variadic_al_setup = aarch64_emit_variadic_al_setup,
    .core.emit_vla_alloc = aarch64_emit_vla_alloc,
    .core.emit_atomic_cmpxchg = aarch64_emit_atomic_cmpxchg,
    .core.emit_atomic_cmpxchg_bool = aarch64_emit_atomic_cmpxchg_bool,
    .core.emit_atomic_xadd = aarch64_emit_atomic_xadd,
    .core.emit_atomic_or = aarch64_emit_atomic_or,
    .core.emit_atomic_and = aarch64_emit_atomic_and,
    .core.emit_atomic_xor = aarch64_emit_atomic_xor,
    .core.emit_atomic_xchg = aarch64_emit_atomic_xchg,
    .core.emit_mfence = aarch64_emit_mfence,
    .core.emit_trap = aarch64_emit_trap,
    .core.emit_trap_asm = aarch64_emit_trap_asm,
    .core.emit_atomic_asm = aarch64_emit_atomic_asm,
    .core.emit_atomic_cmpxchg128 = aarch64_emit_atomic_cmpxchg128,
    .core.emit_atomic_cmpxchg128_asm = aarch64_emit_atomic_cmpxchg128_asm,
    .core.emit_semihosting = aarch64_emit_semihosting,
    .core.emit_semihosting_asm = aarch64_emit_semihosting_asm,
    .core.emit_ovf_trap = aarch64_emit_ovf_trap,
    .core.emit_asan_check = aarch64_emit_asan_check,

    /* Assembly emission for IR instructions (Option A) */
    .core.emit_mov_imm_asm = aarch64_emit_mov_imm_asm,
    .core.emit_mov_reg_asm = aarch64_emit_mov_reg_asm,
    .core.emit_load_asm = aarch64_emit_load_asm,
    .core.emit_store_asm = aarch64_emit_store_asm,
    .core.emit_add_asm = aarch64_emit_add_asm,
    .core.emit_sub_asm = aarch64_emit_sub_asm,
    .core.emit_mul_asm = aarch64_emit_mul_asm,
    .core.emit_div_asm = aarch64_emit_div_asm,
    .core.emit_and_asm = aarch64_emit_and_asm,
    .core.emit_or_asm = aarch64_emit_or_asm,
    .core.emit_xor_asm = aarch64_emit_xor_asm,
    .core.emit_shl_asm = aarch64_emit_shl_asm,
    .core.emit_shr_asm = aarch64_emit_shr_asm,
    .core.emit_sar_asm = aarch64_emit_sar_asm,
    .core.emit_extend_asm = aarch64_emit_extend_asm,
    .core.emit_cmp_asm = aarch64_emit_cmp_asm,
    .core.emit_alu_imm_asm = aarch64_emit_alu_imm_asm,
    .core.emit_cmp_imm_asm = aarch64_emit_cmp_imm_asm,
    .core.emit_cond_set_asm = aarch64_emit_cond_set_asm,
    .core.emit_neg_asm = aarch64_emit_neg_asm,
    .core.emit_lea_asm = aarch64_emit_lea_asm,
    .core.emit_deref_asm = aarch64_emit_deref_asm,
    .core.emit_call_asm = aarch64_emit_call_asm,
    .core.emit_ret_asm = aarch64_emit_ret_asm,
    .core.emit_label_asm = aarch64_emit_label_asm,
    .core.emit_jmp_asm = aarch64_emit_jmp_asm,
    .core.emit_jeq_asm = aarch64_emit_jeq_asm,
    .core.emit_jne_asm = aarch64_emit_jne_asm,
    .core.emit_jlt_asm = aarch64_emit_jlt_asm,
    .core.emit_jle_asm = aarch64_emit_jle_asm,
    .core.emit_jgt_asm = aarch64_emit_jgt_asm,
    .core.emit_jge_asm = aarch64_emit_jge_asm,
    .core.emit_load_fp_asm = aarch64_emit_load_fp_asm,
    .core.emit_store_fp_asm = aarch64_emit_store_fp_asm,
    .core.emit_fp_add_asm = aarch64_emit_fp_add_asm,
    .core.emit_fp_sub_asm = aarch64_emit_fp_sub_asm,
    .core.emit_fp_mul_asm = aarch64_emit_fp_mul_asm,
    .core.emit_fp_div_asm = aarch64_emit_fp_div_asm,
    .core.emit_fp_mov_asm = aarch64_emit_fp_mov_asm,
    .core.emit_vla_alloc_asm = aarch64_emit_vla_alloc_asm,
    .core.emit_param_save_int_asm = aarch64_emit_param_save_int_asm,
    .core.emit_param_save_fp_asm = aarch64_emit_param_save_fp_asm,
    .simd128 = &aarch64_simd128,
    .sve = &aarch64_sve,
    .rvv = &aarch64_rvv,
    .int128 = &aarch64_int128,
};
/* =========================================================================
 * Virtual Register (VREG) Mapping for AArch64
 * =========================================================================
 *
 * The lowering code uses virtual registers defined in ../types/vregs.h.
 * Each VREG number is interpreted as the AArch64 hardware encoding:
 *
 *   VREG_0  = 0 = x0    (result / return value / 1st arg)
 *   VREG_1  = 1 = x1    (temp / 2nd arg)
 *   VREG_2  = 2 = x2    (temp / 3rd arg)
 *   VREG_3  = 3 = x3    (temp / 4th arg)
 *   VREG_4  = 4 = x4    (temp / 5th arg)
 *   VREG_5  = 5 = x5    (temp / 6th arg)
 *   VREG_6  = 6 = x6    (temp / 7th arg)
 *   VREG_7  = 7 = x7    (temp / 8th arg)
 *   VREG_8  = 8 = x8    (temp / return address register)
 *   VREG_9  = 9 = x9    (temp / caller-saved)
 *   VREG_10 = 10 = x10  (temp / caller-saved)
 *   VREG_11 = 11 = x11  (temp / caller-saved)
 *   VREG_12 = 12 = x12  (temp / caller-saved)
 *   VREG_13 = 13 = x13  (temp / caller-saved)
 *   VREG_14 = 14 = x14  (temp / caller-saved)
 *   VREG_15 = 15 = x15  (temp / caller-saved)
 *
 * Float registers (VREG_F0, VREG_F1, ...):
 *   VREG_F0 = 0 = d0    (float result / return value / 1st float arg)
 *   VREG_F1 = 1 = d1    (float temp / 2nd float arg)
 *   VREG_F2 = 2 = d2    (float temp / 3rd float arg)
 *   ...
 *
 * Special registers:
 *   BE(c)->sp_reg = 31 (sp) - use this instead of VREG_31
 *   BE(c)->fp_reg = 29 (fp/x29) - use this instead of VREG_29
 *
 * Note: The lowering code should use VREG_0-VREG_15 for general purposes,
 * and BE(c)->sp_reg / BE(c)->fp_reg for stack/frame pointers.
 */

/* Sprint 99: OP_NONLOCAL_GOTO absolute jump (AOT).
 * adrp x16, <label>  (R_AARCH64_ADR_PREL_PG_HI21 against a local label
 * symbol at text_offset, added by the .o writer)
 * add  x16, x16, #off (R_AARCH64_ADD_ABS_LO12_NC, same symbol)
 * br   x16
 * x16 is the AArch64 PCS indirect-branch scratch; caller-saved and
 * never live here (FP/SP were just restored, and the target is an
 * ancestor mid-function with no AArch64 callee-save contract across a
 * nonlocal jump - the target frame's callee-saved regs are the ones the
 * ancestor saved on its own frame, untouched by the jump). */
void zero_cc_aarch64_emit_nonlocal_goto_jump(ZeroCCCompiler *c, size_t text_offset) {
    arm64_emit_u32(c, 0x90000000u | 16u);           /* adrp x16, 0 */
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x91000000u | (16u << 5) | 16u); /* add x16, x16, #0 */
    if (c->nl_goto_reloc_count < 64) {
        c->nl_goto_relocs[c->nl_goto_reloc_count].text_patch_offset = patch_pos;
        c->nl_goto_relocs[c->nl_goto_reloc_count].text_target_offset = text_offset;
        c->nl_goto_reloc_count++;
    }
    arm64_emit_u32(c, 0xD61F0000u | (16u << 5));    /* br x16 */
}
