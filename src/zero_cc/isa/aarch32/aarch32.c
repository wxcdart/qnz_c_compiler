/* =========================================================================
 * ARMv7-A 32-bit backend (AArch32, Sprint 185 Phase 1).
 *
 * AAPCS32 calling convention: r0-r3 args, r0 return, 8-byte stack alignment,
 * no red zone. va_list is plain char* (no x86-64 glibc shadow).
 * ELF32 object writer (EM_ARM=40), own-linker EM_ARM + ELFCLASS32,
 * relocations: R_ARM_{ABS32,PC32,REL32}.
 *
 * Registers (ARMv7-A, 16 GPRs):
 *   r0-r3    argument/result registers (caller-saved)
 *   r4-r11   callee-saved registers
 *   r12      intra-procedure call scratch (IP, caller-saved)
 *   r13 (sp) stack pointer
 *   r14 (lr) link register
 *   r15 (pc) program counter
 *
 * VFPv3/NEON: d0-d31 (64-bit FP registers), q0-q15 (128-bit vector registers)
 *   d0-d7 / q0-q3  FP args/results (AAPCS VFP variant)
 *   d8-d15         callee-saved (VFP)
 *
 * This file mirrors the AArch64 backend structure but with 32-bit ARM encodings.
 * ========================================================================= */
#include <stdlib.h>
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/aarch32/aarch32_frame.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering_state.h"

/* =========================================================================
 * Register info for AArch32
 * ========================================================================= */
static ISARegInfo aarch32_regs = {
    .int_regs = {
        "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
        "r8", "r9", "r10", "r11", "r12", "sp", "lr", "pc",
    },
    .fp_regs = {
        "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7",
        "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15",
        "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23",
        "d24", "d25", "d26", "d27", "d28", "d29", "d30", "d31",
    },
    .int_arg_regs = {"r0", "r1", "r2", "r3"},
    .fp_arg_regs = {"d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7"},
    .int_ret_reg = "r0",
    .fp_ret_reg = "d0",
    .num_int_regs = 16,
    .num_fp_regs = 32,
    .vec_regs = {
        "q0", "q1", "q2", "q3", "q4", "q5", "q6", "q7",
        "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15",
    },
    .num_vec_regs = 16,
};

/* AArch32 AAPCS calling convention */
static const int aarch32_int_arg_regs[] = {0, 1, 2, 3};  /* r0-r3 */
static const int aarch32_fp_arg_regs[] = {0, 1, 2, 3, 4, 5, 6, 7};  /* d0-d7 */
static const int aarch32_callee_saved_gpr[] = {4, 5, 6, 7, 8, 9, 10, 11};  /* r4-r11 */

/* Callee-save slot offsets (4 bytes each, AArch32) */
static const int32_t aarch32_callee_save_slot_offset[] = {
    8, 12, 16, 20, 24, 28, 32, 36,  /* r4-r11 */
};

static const ISACallingConvention aarch32_conv = {
    .int_arg_regs = aarch32_int_arg_regs,
    .int_arg_reg_count = 4,
    .fp_arg_regs = aarch32_fp_arg_regs,
    .fp_arg_reg_count = 8,
    .callee_saved_gpr = aarch32_callee_saved_gpr,
    .callee_saved_gpr_count = 8,
    .callee_save_slot_offsets = aarch32_callee_save_slot_offset,
};

/* =========================================================================
 * ARM32 emit_mov_imm - load 32-bit immediate into register
 * ========================================================================= */
void aarch32_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm) {
    uint32_t v = (uint32_t)imm;
    if (c->tgt.is_thumb) {
        /* Always the 32-bit MOVW: 16-bit MOVS sets flags, and callers place
         * moves between a compare and the instruction that consumes it. */
        uint32_t lo16 = v & 0xFFFFu;
        uint32_t hi16 = (v >> 16) & 0xFFFFu;
        uint16_t hw1 = (uint16_t)(0xF240 | (((lo16 >> 11) & 1) << 10) | ((lo16 >> 12) & 0xF));
        uint16_t hw2 = (uint16_t)((((lo16 >> 8) & 7) << 12) | ((dst_reg & 0xF) << 8) | (lo16 & 0xFF));
        thumb_emit_u32(c, hw1, hw2);
        if (hi16 != 0) {
            hw1 = (uint16_t)(0xF2C0 | (((hi16 >> 11) & 1) << 10) | ((hi16 >> 12) & 0xF));
            hw2 = (uint16_t)((((hi16 >> 8) & 7) << 12) | ((dst_reg & 0xF) << 8) | (hi16 & 0xFF));
            thumb_emit_u32(c, hw1, hw2);
        }
        return;
    }
    uint32_t arm_imm = arm32_encode_imm((int64_t)v);
    if (arm_imm != 0xFFFFFFFFu) {
        /* MOV Rd, #imm */
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                       ARM_RD(dst_reg) | arm_imm);
        return;
    }
    uint32_t not_imm = arm32_encode_imm((int64_t)(~v));
    if (not_imm != 0xFFFFFFFFu) {
        /* MVN Rd, #~imm */
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MVN) |
                       ARM_RD(dst_reg) | not_imm);
        return;
    }
    /* Fall back to MOVW/MOVT (ARMv7) */
    uint32_t lo16 = v & 0xFFFFu;
    uint32_t hi16 = (v >> 16) & 0xFFFFu;
    arm32_emit_u32(c, 0xE3000000u | (((lo16 >> 12) & 0xFu) << 16) |
                      ((uint32_t)(dst_reg & 0xF) << 12) | (lo16 & 0xFFFu));
    if (hi16 != 0) {
        arm32_emit_u32(c, 0xE3400000u | (((hi16 >> 12) & 0xFu) << 16) |
                          ((uint32_t)(dst_reg & 0xF) << 12) | (hi16 & 0xFFFu));
    }
}

/* =========================================================================
 * Prologue / Epilogue / Leave
 * ========================================================================= */
static void aarch32_emit_prologue(ZeroCCCompiler *c, size_t stack_size, uint32_t callee_save_mask) {
    if (c->tgt.is_v6m && (me_get_offset(c) & 3u)) thumb_emit_u16(c, 0x46C0); /* align literals */
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (c->lowering.is_frameless && !is_isr) return;
    (void)callee_save_mask;

    if (is_isr) {
        arm32_emit_u32(c, 0xE92D100Fu); /* push {r0-r3, r12} */
        if (c->lowering.is_frameless) return;
    }

    stack_size = (stack_size + 7) & ~7; /* AAPCS call-site alignment */

    bool save_chain = cur_fn && cur_fn->has_variadic_chain;
    if (cur_fn && cur_fn->is_variadic)
        arm32_emit_u32(c, 0xE24DD000u | ZC_A32_VA_SAVE); /* sub sp, sp, #16 */
    if (c->lowering.frame_align > 16) {
        size_t frame = (size_t)c->lowering.frame_delta;
        uint32_t N = (uint32_t)c->lowering.frame_align;
        /* STMDB sp!, {r11, lr}  (push {r11, lr}) */
        arm32_emit_u32(c, 0xE92D4800u);
        if (save_chain) arm32_emit_u32(c, 0xE1A0E00Cu); /* mov lr, ip */
        /* ADD r11, sp, #0  (set frame pointer) */
        arm32_emit_u32(c, 0xE28DB000u);
        /* Realign SP to N: BIC sp, sp, #(N-1) */
        if (c->tgt.is_thumb) {
            /* T32 cannot BIC into SP: clear the low bits of a copy in ip
             * (N is a power of two). */
            uint32_t bits = 0;
            while ((1u << bits) < N) bits++;
            thumb_emit_u16(c, 0x46EC);                             /* mov ip, sp */
            thumb_emit_u32(c, 0xF36F, (uint16_t)(0x0C00u | (bits - 1))); /* bfc ip, #0, #bits */
            thumb_emit_u16(c, 0x46E5);                             /* mov sp, ip */
        } else {
            uint32_t enc = arm32_encode_imm((int64_t)(N - 1));
            if (enc != 0xFFFFFFFFu) {
                arm32_emit_u32(c, 0xE3CDD000u | enc);
            } else {
                aarch32_emit_mov_imm(c, 12, (int64_t)~((int64_t)N - 1));
                arm32_emit_u32(c, 0xE00DD00Cu); /* AND sp, sp, r12 */
            }
        }
        if (frame > 0) {
            uint32_t f_enc = arm32_encode_imm((int64_t)frame);
            if (f_enc != 0xFFFFFFFFu) {
                arm32_emit_u32(c, 0xE24DD000u | f_enc);
            } else {
                aarch32_emit_mov_imm(c, 12, (int64_t)frame);
                arm32_emit_u32(c, 0xE04DD00Cu);
            }
        }
        if (save_chain) aarch32_emit_store(c, 14, zero_cc_frame_base_reg(c),
                                            zero_cc_frame_disp(c, -cur_fn->variadic_chain_off));
        aarch32_emit_fp_scratch_save(c, false);
        return;
    }

    arm32_emit_u32(c, 0xE92D4800u); /* push {r11, lr} */
    if (save_chain) arm32_emit_u32(c, 0xE1A0E00Cu); /* mov lr, ip */
    arm32_emit_u32(c, 0xE28DB000u); /* mov r11, sp */
    if (stack_size > 0) {
        uint32_t enc = arm32_encode_imm((int64_t)stack_size);
        if (enc != 0xFFFFFFFFu) {
            arm32_emit_u32(c, 0xE24DD000u | enc); /* sub sp, sp, #stack_size */
        } else {
            aarch32_emit_mov_imm(c, 12, (int64_t)stack_size);
            /* SUB sp, sp, r12 */
            arm32_emit_u32(c, 0xE04DD00Cu);
        }
    }
    if (save_chain) aarch32_emit_store(c, 14, zero_cc_frame_base_reg(c),
                                        zero_cc_frame_disp(c, -cur_fn->variadic_chain_off));
    aarch32_emit_fp_scratch_save(c, false);
}

static void aarch32_emit_leave(ZeroCCCompiler *c) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (!c->lowering.is_frameless) aarch32_emit_fp_scratch_save(c, true);

    if (c->tgt.is_thumb) {
        if (!c->lowering.is_frameless) {
            thumb_emit_u16(c, 0x46DD);         /* mov sp, r11 */
            thumb_emit_u32(c, 0xE8BD, 0x4800); /* pop {r11, lr} */
            if (cur_fn && cur_fn->is_variadic)
                thumb_emit_u16(c, 0xB000u | (ZC_A32_VA_SAVE / 4)); /* add sp, #16 */
        }
        if (is_isr) {
            thumb_emit_u32(c, 0xE8BD, 0x100F); /* pop {r0-r3, r12} */
        }
        return;
    }

    if (!c->lowering.is_frameless) {
        arm32_emit_u32(c, 0xE28BD000u); /* mov sp, r11 */
        arm32_emit_u32(c, 0xE8BD4800u); /* pop {r11, lr} */
        if (cur_fn && cur_fn->is_variadic)
            arm32_emit_u32(c, 0xE28DD000u | ZC_A32_VA_SAVE); /* add sp, sp, #16 */
    }
    if (is_isr) {
        arm32_emit_u32(c, 0xE8BD100Fu); /* pop {r0-r3, r12} */
    }
}

static void aarch32_emit_ret(ZeroCCCompiler *c); /* fwd */

static void aarch32_emit_epilogue(ZeroCCCompiler *c) {
    aarch32_emit_leave(c);
    aarch32_emit_ret(c);
}

/* =========================================================================
 * Integer arithmetic
 * ========================================================================= */
void aarch32_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEB00 | (src1 & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ADD) |
                   ARM_RD(dst) | ARM_RN(src1) | ARM_RM(src2));
}

static void aarch32_emit_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEBA0 | (src1 & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SUB) |
                   ARM_RD(dst) | ARM_RN(src1) | ARM_RM(src2));
}

void aarch32_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xFB00 | (src1 & 0xF)), (uint16_t)(0xF000 | ((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xE0000090u | (dst << 16) | (src2 << 8) | src1);
}

static void aarch32_emit_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        uint16_t hw1 = c->lowering.div_is_unsigned ? (uint16_t)(0xFBB0 | (src1 & 0xF)) : (uint16_t)(0xFB90 | (src1 & 0xF));
        uint16_t hw2 = (uint16_t)(0xF0F0 | ((dst & 0xF) << 8) | (src2 & 0xF));
        thumb_emit_u32(c, hw1, hw2);
        return;
    }
    uint32_t base = c->lowering.div_is_unsigned ? 0xE730F010u : 0xE710F010u;
    arm32_emit_u32(c, base | ((uint32_t)(dst & 0xF) << 16) |
                      ((uint32_t)(src2 & 0xF) << 8) | (uint32_t)(src1 & 0xF));
}

static void aarch32_emit_mod(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* No direct MOD instruction; compute: mod = a - (a/b)*b */
    int t = (src1 != 12 && src2 != 12) ? 12 : ((src1 != 9 && src2 != 9) ? 9 : 14);
    aarch32_emit_div(c, t, src1, src2);  /* t = a/b */
    aarch32_emit_mul(c, t, t, src2);      /* t = (a/b)*b */
    aarch32_emit_sub(c, dst, src1, t);    /* dst = a - t */
}

void aarch32_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEA00 | (src1 & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_AND) |
                   ARM_RD(dst) | ARM_RN(src1) | ARM_RM(src2));
}

static void aarch32_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEA40 | (src1 & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ORR) |
                   ARM_RD(dst) | ARM_RN(src1) | ARM_RM(src2));
}

void aarch32_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEA80 | (src1 & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_EOR) |
                   ARM_RD(dst) | ARM_RN(src1) | ARM_RM(src2));
}

static void aarch32_emit_shl(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xFA00 | (src1 & 0xF)), (uint16_t)(0xF000 | ((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, 0xE1A00010u | ARM_RD(dst & 0xF) | ARM_RS(src2 & 0xF) | ARM_RM(src1 & 0xF));
}

static void aarch32_emit_shr(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xFA20 | (src1 & 0xF)), (uint16_t)(0xF000 | ((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, 0xE1A00030u | ARM_RD(dst & 0xF) | ARM_RS(src2 & 0xF) | ARM_RM(src1 & 0xF));
}

static void aarch32_emit_sar(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xFA40 | (src1 & 0xF)), (uint16_t)(0xF000 | ((dst & 0xF) << 8) | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, 0xE1A00050u | ARM_RD(dst & 0xF) | ARM_RS(src2 & 0xF) | ARM_RM(src1 & 0xF));
}

/* ---- Sprint 538 (S-D part 2): immediate-form ALU/CMP (ARM mode;
 * Thumb-2 modified immediates excluded by the predicate). ---- */
/* ARM modified immediate: imm8 rotated right by an even amount. */
static bool aarch32_modified_imm(uint32_t v, uint32_t *enc) {
    for (int rot = 0; rot < 32; rot += 2) {
        uint32_t r = rot == 0 ? v : ((v << rot) | (v >> (32 - rot)));
        if (r <= 0xFF) {
            *enc = ((uint32_t)(rot / 2) << 8) | r;
            return true;
        }
    }
    return false;
}

static bool aarch32_alu_imm_encodable(ZeroCCCompiler *c, uint16_t op, int64_t imm) {
    uint32_t enc;
    if (c->tgt.is_thumb) return false;
    switch (op) {
    case OP_ADD: case OP_SUB: case OP_CMP: {
        int64_t v = imm >= 0 ? imm : -imm;
        return v <= 0xFFFFFFFFLL && aarch32_modified_imm((uint32_t)v, &enc);
    }
    case OP_AND: case OP_OR: case OP_XOR:
        return imm >= 0 && imm <= 0xFFFFFFFFLL &&
               aarch32_modified_imm((uint32_t)imm, &enc);
    case OP_SHL: case OP_SHR: case OP_SAR:
        return imm >= 0 && imm <= 31;
    default:
        return false;
    }
}

static void aarch32_emit_alu_imm(ZeroCCCompiler *c, uint16_t op, int dst,
                                 int src1, int64_t imm) {
    uint32_t enc = 0;
    switch (op) {
    case OP_SHL: case OP_SHR: case OP_SAR: {
        /* mov rd, rn, shift #k */
        uint32_t sh = op == OP_SHL ? ARM_SHIFT_LSL((uint32_t)imm)
                    : op == OP_SHR ? ARM_SHIFT_LSR((uint32_t)imm)
                                   : ARM_SHIFT_ASR((uint32_t)imm);
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_MOV) |
                       ARM_RD(dst) | sh | ARM_RM(src1));
        return;
    }
    default: break;
    }
    int64_t v = (op == OP_ADD || op == OP_SUB) && imm < 0 ? -imm : imm;
    aarch32_modified_imm((uint32_t)v, &enc);
    uint32_t opc = op == OP_ADD ? (imm >= 0 ? ARM_OP_ADD : ARM_OP_SUB)
                 : op == OP_SUB ? (imm >= 0 ? ARM_OP_SUB : ARM_OP_ADD)
                 : op == OP_AND ? ARM_OP_AND : op == OP_OR ? ARM_OP_ORR
                 : ARM_OP_EOR;
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(opc) |
                   ARM_RN(src1) | ARM_RD(dst) | enc);
}

static void aarch32_emit_cmp_imm(ZeroCCCompiler *c, int src1, int64_t imm) {
    const bool cmn = aarch32_cmp_uses_cmn(imm);
    uint32_t enc = 0;
    aarch32_modified_imm((uint32_t)(cmn ? -imm : imm), &enc);
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM |
                   ARM_OPCODE(cmn ? ARM_OP_CMN : ARM_OP_CMP) |
                   ARM_S_BIT | ARM_RN(src1) | enc);
}

void aarch32_emit_cmp(ZeroCCCompiler *c, int src1, int src2) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xEBB0 | (src1 & 0xF)), (uint16_t)(0x0F00 | (src2 & 0xF)));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_CMP) | ARM_S_BIT |
                   ARM_RN(src1) | ARM_RM(src2));
}

/* Consume word pairs recorded by CMP64. The two compares give the
 * unsigned/equality flags; signed ordering uses a low-word borrow. */
static uint32_t aarch32_emit_64_cmp_flags(ZeroCCCompiler *c, int cond) {
    int alo = c->lowering.cmp64_s1_lo, ahi = c->lowering.cmp64_s1_hi;
    int blo = c->lowering.cmp64_s2_lo, bhi = c->lowering.cmp64_s2_hi;
    static const uint32_t cc[] = {ARM_CC_EQ, ARM_CC_NE, ARM_CC_CC, ARM_CC_LS, ARM_CC_HI, ARM_CC_CS};
    if (cond >= 4 && cond <= 9) {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_CMP) | ARM_S_BIT | ARM_RN(ahi) | ARM_RM(bhi));
        arm32_emit_u32(c, ARM_COND(ARM_CC_EQ) | ARM_OPCODE(ARM_OP_CMP) | ARM_S_BIT | ARM_RN(alo) | ARM_RM(blo));
        return cc[cond - 4];
    }
    if (cond == 1 || cond == 2) {
        int lo = alo, hi = ahi;
        alo = blo; ahi = bhi; blo = lo; bhi = hi;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SUB) | ARM_S_BIT |
                   ARM_RD(12) | ARM_RN(alo) | ARM_RM(blo));
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SBC) | ARM_S_BIT |
                   ARM_RD(12) | ARM_RN(ahi) | ARM_RM(bhi));
    return (cond == 1 || cond == 3) ? ARM_CC_GE : ARM_CC_LT;
}

static void aarch32_emit_64_pred(ZeroCCCompiler *c, int dst, int cond) {
    uint32_t cc = aarch32_emit_64_cmp_flags(c, cond);
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) | ARM_RD(dst) | 0);
    arm32_emit_u32(c, ARM_COND(cc) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) | ARM_RD(dst) | 1);
}

static void aarch32_emit_cond_set(ZeroCCCompiler *c, int dst, int cond) {
    if (c->lowering.cmp_is_64) {
        c->lowering.cmp_is_64 = 0;
        aarch32_emit_64_pred(c, dst, cond);
        return;
    }
    static const int arm_cc[14] = {
        ARM_CC_LT, ARM_CC_LE, ARM_CC_GT, ARM_CC_GE, ARM_CC_EQ, ARM_CC_NE,
        ARM_CC_CC, ARM_CC_LS, ARM_CC_HI, ARM_CC_CS, ARM_CC_EQ, ARM_CC_NE,
        ARM_CC_VS, ARM_CC_VC
    };
    int cc = (cond >= 0 && cond < 14) ? arm_cc[cond] : ARM_CC_EQ;
    /* VFP unordered flags satisfy signed LT/LE, but neither MI nor LS. */
    if (c->lowering.cmp_is_fp && cond == CC_LT) cc = ARM_CC_MI;
    if (c->lowering.cmp_is_fp && cond == CC_LE) cc = ARM_CC_LS;
    if (c->tgt.is_thumb) {
        aarch32_emit_mov_imm(c, dst, 0);
        thumb_emit_u16(c, (uint16_t)(0xBF00 | ((cc & 0xF) << 4) | 0x8)); /* it <cc> */
        if (dst < 8) {
            thumb_emit_u16(c, (uint16_t)(0x2001 | (dst << 8)));
        } else {
            aarch32_emit_mov_imm(c, dst, 1);
        }
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dst) | 0);
    arm32_emit_u32(c, ARM_COND(cc) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dst) | 1);
}

static void aarch32_emit_setl(ZeroCCCompiler *c, int dst)  { aarch32_emit_cond_set(c, dst, 0); }
static void aarch32_emit_setle(ZeroCCCompiler *c, int dst) { aarch32_emit_cond_set(c, dst, 1); }
static void aarch32_emit_setg(ZeroCCCompiler *c, int dst)  { aarch32_emit_cond_set(c, dst, 2); }
static void aarch32_emit_setge(ZeroCCCompiler *c, int dst) { aarch32_emit_cond_set(c, dst, 3); }
static void aarch32_emit_sete(ZeroCCCompiler *c, int dst)  { aarch32_emit_cond_set(c, dst, 4); }
static void aarch32_emit_setne(ZeroCCCompiler *c, int dst) { aarch32_emit_cond_set(c, dst, 5); }

static void aarch32_emit_neg(ZeroCCCompiler *c, int dst, int src) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_RSB) |
                   ARM_RD(dst) | ARM_RN(src) | 0);
}

static void aarch32_emit_extend(ZeroCCCompiler *c, int dst, int src, int width, int sign) {
    if (width == 0 || width >= 8 || width == 4) {
        aarch32_emit_mov_reg(c, dst, src);
        return;
    }
    if (width == 1) {  /* byte: SXTB / UXTB */
        uint32_t base = sign ? 0xE6AF0070u : 0xE6EF0070u;
        arm32_emit_u32(c, base | ((uint32_t)(dst & 0xF) << 12) | (uint32_t)(src & 0xF));
    } else if (width == 2) {  /* halfword: SXTH / UXTH */
        uint32_t base = sign ? 0xE6BF0070u : 0xE6FF0070u;
        arm32_emit_u32(c, base | ((uint32_t)(dst & 0xF) << 12) | (uint32_t)(src & 0xF));
    }
}

void aarch32_emit_mov_reg(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    if (c->tgt.is_thumb) {
        uint16_t insn = (uint16_t)(0x4600 | ((dst & 8) << 4) | ((src & 0xF) << 3) | (dst & 7));
        thumb_emit_u16(c, insn);
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dst) | ARM_RM(src));
}

static void aarch32_emit_not(ZeroCCCompiler *c, int dst, int src) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_MVN) |
                   ARM_RD(dst) | ARM_RM(src));
}

static void aarch32_emit_test(ZeroCCCompiler *c, int src1, int src2) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_TST) | ARM_S_BIT |
                   ARM_RN(src1) | ARM_RM(src2));
}

static void aarch32_emit_cqo(ZeroCCCompiler *c) {
    (void)c;
}

static void aarch32_emit_idiv(ZeroCCCompiler *c, int src) {
    (void)c; (void)src;
}

void aarch32_emit_lea(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    if (offset == 0) {
        aarch32_emit_mov_reg(c, dst, base);
        return;
    }
    if (c->tgt.is_thumb) {
        int scratch = (dst != base) ? dst : ((base != 12) ? 12 : 9); /* the result register holds the offset, so ip stays free */
        aarch32_emit_mov_imm(c, scratch, offset);
        thumb_emit_u32(c, (uint16_t)(0xEB00 | (base & 0xF)), (uint16_t)(((dst & 0xF) << 8) | (scratch & 0xF)));
        return;
    }
    int is_add = (offset >= 0);
    int64_t abs_off = is_add ? (int64_t)offset : -(int64_t)offset;
    uint32_t enc = arm32_encode_imm(abs_off);
    if (enc != 0xFFFFFFFFu) {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM |
                       ARM_OPCODE(is_add ? ARM_OP_ADD : ARM_OP_SUB) |
                       ARM_RN(base) | ARM_RD(dst) | enc);
    } else {
        int scratch = (dst != base) ? dst : ((base != 12) ? 12 : 9); /* the result register holds the offset, so ip stays free */
        aarch32_emit_mov_imm(c, scratch, offset);
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ADD) |
                       ARM_RD(dst) | ARM_RN(base) | ARM_RM(scratch));
    }
}

/* =========================================================================
 * Load/Store
 * ========================================================================= */
void aarch32_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    if (c->tgt.is_thumb) {
        if (offset >= 0 && offset <= 4095) {
            thumb_emit_u32(c, (uint16_t)(0xF8D0 | (base_reg & 0xF)), (uint16_t)(((dst_reg & 0xF) << 12) | (offset & 0xFFF)));
            return;
        }
        if (offset < 0 && offset >= -255) {
            thumb_emit_u32(c, (uint16_t)(0xF850 | (base_reg & 0xF)), (uint16_t)(((dst_reg & 0xF) << 12) | 0x0C00 | ((-offset) & 0xFF)));
            return;
        }
        /* Destination holds the offset so r12 stays free for a live
         * operand already reloaded there (Sprint 569, both twins). */
        int scratch = (dst_reg != base_reg) ? dst_reg : ((base_reg != 12) ? 12 : 9);
        aarch32_emit_mov_imm(c, scratch, offset);
        thumb_emit_u32(c, (uint16_t)(0xF850 | (base_reg & 0xF)), (uint16_t)(((dst_reg & 0xF) << 12) | (scratch & 0xF)));
        return;
    }
    if (offset >= -4095 && offset <= 4095) {
        int u = (offset >= 0) ? 1 : 0;
        int imm = offset >= 0 ? offset : -offset;
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1, u, 0, 0, 1) |
                       ARM_RN(base_reg) | ARM_RD(dst_reg) | (imm & 0xFFF));
    } else {
        int scratch = (dst_reg != base_reg) ? dst_reg : ((base_reg != 12) ? 12 : 9);
        aarch32_emit_mov_imm(c, scratch, offset);
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | (1u << 25) | ARM_LDR_STR(1, 1, 0, 0, 1) |
                       ARM_RN(base_reg) | ARM_RD(dst_reg) | ARM_RM(scratch));
    }
}

void aarch32_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    if (c->tgt.is_thumb) {
        if (offset >= 0 && offset <= 4095) {
            thumb_emit_u32(c, (uint16_t)(0xF8C0 | (base_reg & 0xF)), (uint16_t)(((src_reg & 0xF) << 12) | (offset & 0xFFF)));
            return;
        }
        if (offset < 0 && offset >= -255) {
            thumb_emit_u32(c, (uint16_t)(0xF840 | (base_reg & 0xF)), (uint16_t)(((src_reg & 0xF) << 12) | 0x0C00 | ((-offset) & 0xFF)));
            return;
        }
        /* Sprint 999: the offset scratch (r12/r9) may hold the other
         * half of a 64-bit pair being spilled; materializing a
         * >4095 frame offset into it destroyed the high word.
         * Preserve the scratch around the store. */
        int scratch = (base_reg != 14 && src_reg != 14) ? 14 : ((base_reg != 12 && src_reg != 12) ? 12 : 9);
        aarch32_emit_push_reg(c, scratch);
        aarch32_emit_mov_imm(c, scratch, offset + (base_reg == 13 ? 4 : 0));
        thumb_emit_u32(c, (uint16_t)(0xF840 | (base_reg & 0xF)), (uint16_t)(((src_reg & 0xF) << 12) | (scratch & 0xF)));
        aarch32_emit_pop_reg(c, scratch);
        return;
    }
    if (offset >= -4095 && offset <= 4095) {
        int u = (offset >= 0) ? 1 : 0;
        int imm = offset >= 0 ? offset : -offset;
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1, u, 0, 0, 0) |
                       ARM_RN(base_reg) | ARM_RD(src_reg) | (imm & 0xFFF));
    } else {
        /* Sprint 999: see the Thumb path - preserve the offset
         * scratch, it may hold a live pair half. */
        int scratch = (base_reg != 14 && src_reg != 14) ? 14 : ((base_reg != 12 && src_reg != 12) ? 12 : 9);
        aarch32_emit_push_reg(c, scratch);
        aarch32_emit_mov_imm(c, scratch, offset + (base_reg == 13 ? 4 : 0));
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | (1u << 25) | ARM_LDR_STR(1, 1, 0, 0, 0) |
                       ARM_RN(base_reg) | ARM_RD(src_reg) | ARM_RM(scratch));
        aarch32_emit_pop_reg(c, scratch);
    }
}

/* Byte/half/word load/store */
static void aarch32_emit_load_byte(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xF890 | (src_reg & 0xF)), (uint16_t)((dst_reg & 0xF) << 12));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1, 1, 1, 0, 1) | ARM_RN(src_reg) | ARM_RD(dst_reg) | 0);
}
static void aarch32_emit_load_16(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xF8B0 | (src_reg & 0xF)), (uint16_t)((dst_reg & 0xF) << 12));
        return;
    }
    arm32_emit_u32(c, 0xE1D000B0u | ((uint32_t)(src_reg & 0xF) << 16) | ((uint32_t)(dst_reg & 0xF) << 12));  /* LDRH */
}
static void aarch32_emit_load_32(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    aarch32_emit_load(c, dst_reg, src_reg, 0);
}
static void aarch32_emit_store_byte(ZeroCCCompiler *c, int src_reg, int base_reg) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xF880 | (base_reg & 0xF)), (uint16_t)((src_reg & 0xF) << 12));
        return;
    }
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_LDR_STR(1, 1, 1, 0, 0) | ARM_RN(base_reg) | ARM_RD(src_reg) | 0);
}
static void aarch32_emit_store_16(ZeroCCCompiler *c, int src_reg, int base_reg) {
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, (uint16_t)(0xF8A0 | (base_reg & 0xF)), (uint16_t)((src_reg & 0xF) << 12));
        return;
    }
    arm32_emit_u32(c, 0xE1C000B0u | ((uint32_t)(base_reg & 0xF) << 16) | ((uint32_t)(src_reg & 0xF) << 12));  /* STRH */
}
static void aarch32_emit_store_32(ZeroCCCompiler *c, int src_reg, int base_reg) {
    aarch32_emit_store(c, src_reg, base_reg, 0);
}
static void aarch32_emit_store_64(ZeroCCCompiler *c, int src_reg, int base_reg) {
    aarch32_emit_store(c, src_reg, base_reg, 0);
}

/* =========================================================================
 * Deref (load from address in register)
 * ========================================================================= */
static void aarch32_emit_deref(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    aarch32_emit_load(c, dst_reg, src_reg, 0);
}

/* =========================================================================
 * VLA allocation
 * ========================================================================= */
static void aarch32_emit_vla_alloc(ZeroCCCompiler *c, int dst_reg, int size_reg) {
    int32_t slot = c->lowering.vla.cur_sp_slot_disp;
    if (slot != 0) { /* anchor SP (lr is saved by the prologue) */
        aarch32_emit_load(c, 14, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, slot));
        if (c->tgt.is_thumb) {
            thumb_emit_u32(c, 0xF1BE, 0x0F00); /* cmp.w lr, #0 */
            thumb_emit_u16(c, 0xBF08);         /* it eq */
            thumb_emit_u16(c, 0x46EE);         /* moveq lr, sp */
        } else {
            arm32_emit_u32(c, 0xE35E0000u); /* cmp lr, #0 */
            arm32_emit_u32(c, 0x01A0E00Du); /* moveq lr, sp */
        }
        aarch32_emit_store(c, 14, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, slot));
        aarch32_emit_mov_reg(c, 13, 14);
    }
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, 0xEBAD, (uint16_t)(0x0D00 | (size_reg & 0xF))); /* sub.w sp, sp, Rm */
    } else {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SUB) |
                       ARM_RD(13) | ARM_RN(13) | ARM_RM(size_reg));
    }
    aarch32_emit_mov_reg(c, dst_reg, 13);
}

/* =========================================================================
 * RIP-relative addressing for string literals
 * ========================================================================= */
static void aarch32_emit_lea_rip(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset) {
    if (c->opts.pic_mode) { zc_arm_pic_lea_rodata(c, dst_reg, rodata_offset); return; }
    if (c->tgt.is_v6m) { aarch32_v6m_lea_rodata(c, dst_reg, rodata_offset); return; }
    uint32_t r = (uint32_t)(dst_reg & 0xF);
    uint16_t lo16 = (uint16_t)(rodata_offset & 0xFFFF);
    uint16_t hi16 = (uint16_t)((rodata_offset >> 16) & 0xFFFF);
    uint32_t imm4_lo = ((uint32_t)lo16 >> 12) & 0xF;
    uint32_t imm12_lo = (uint32_t)lo16 & 0xFFF;
    uint32_t imm4_hi = ((uint32_t)hi16 >> 12) & 0xF;
    uint32_t imm12_hi = (uint32_t)hi16 & 0xFFF;
    arm32_emit_u32(c, 0xE3000000u | (imm4_lo << 16) | (r << 12) | imm12_lo);  /* movw dst, #lo16 */
    size_t patch_pos = me_get_offset(c);
    arm32_emit_u32(c, 0xE3400000u | (imm4_hi << 16) | (r << 12) | imm12_hi);  /* movt dst, #hi16 */
    if (zc_str_reloc_room(c)) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst_reg;
        c->out.str_reloc_count++;
    }
}

/* =========================================================================
 * Branch / Jump / Call
 * ========================================================================= */

static size_t aarch32_emit_branch(ZeroCCCompiler *c, uint32_t cond, const char *label) {
    size_t patch_pos = me_get_offset(c);
    if (c->tgt.is_v6m) aarch32_v6m_slot(c, cond, 0); else if (c->tgt.is_thumb) {
        if (cond == ARM_CC_AL) {
            thumb_emit_u32(c, 0xF000, 0x9000); /* b.w placeholder */
        } else {
            thumb_emit_u32(c, (uint16_t)(0xF000 | ((cond & 0xF) << 6)), 0x8000); /* b<cc>.w placeholder */
        }
    } else {
        arm32_emit_u32(c, ARM_COND(cond) | 0x0A000000u);
    }
    if (label && label[0]) {
        for (int i = 0; i < c->label_count; i++) {
            if (c->labels[i].name && strcmp(c->labels[i].name, label) == 0) {
                if (c->labels[i].patch_count < 16) {
                    c->labels[i].patches[c->labels[i].patch_count++] = patch_pos;
                }
                break;
            }
        }
    }
    return patch_pos;
}

size_t aarch32_emit_pair_jcond(ZeroCCCompiler *c, int cond) {
    c->lowering.cmp_is_64 = 0;
    return aarch32_emit_branch(c, aarch32_emit_64_cmp_flags(c, cond), "");
}

static size_t aarch32_emit_jmp(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_AL, label);
}

static size_t aarch32_emit_jeq(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_EQ, label);
}

static size_t aarch32_emit_jne(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_NE, label);
}

static size_t aarch32_emit_jlt(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_LT, label);
}

static size_t aarch32_emit_jle(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_LE, label);
}

static size_t aarch32_emit_jgt(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_GT, label);
}

static size_t aarch32_emit_jge(ZeroCCCompiler *c, const char *label) {
    return aarch32_emit_branch(c, ARM_CC_GE, label);
}

static size_t aarch32_emit_jcond(ZeroCCCompiler *c, int cond, const char *label) {
    static const int arm_cc[14] = {
        ARM_CC_LT, ARM_CC_LE, ARM_CC_GT, ARM_CC_GE, ARM_CC_EQ, ARM_CC_NE,
        ARM_CC_CC, ARM_CC_LS, ARM_CC_HI, ARM_CC_CS, ARM_CC_EQ, ARM_CC_NE,
        ARM_CC_VS, ARM_CC_VC
    };
    int cc = (cond >= 0 && cond < 14) ? arm_cc[cond] : ARM_CC_EQ;
    return aarch32_emit_branch(c, (uint32_t)cc, label);
}

void aarch32_emit_call(ZeroCCCompiler *c, const char *func_name) {
    size_t patch_pos = me_get_offset(c);
    if (c->tgt.is_thumb || c->tgt.is_v6m) {
        thumb_emit_u32(c, 0xF7FF, 0xFFFE); /* BL placeholder, addend -4 */
    } else {
        arm32_emit_u32(c, 0xEBFFFFFEu);  /* BL with placeholder */
    }

    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = patch_pos;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", c->tgt.is_v6m ? aarch32_v6m_helper(func_name) : func_name);
        r->is_call = 1;
    }
}

static void aarch32_emit_call_reg(ZeroCCCompiler *c, int reg) {
    if (c->tgt.is_thumb) {
        thumb_emit_u16(c, (uint16_t)(0x4780 | ((reg & 0xF) << 3))); /* BLX reg */
        return;
    }
    arm32_emit_u32(c, 0xE12FFF30u | (uint32_t)(reg & 0xF));  /* BLX reg */
}

static void aarch32_emit_jmp_reg(ZeroCCCompiler *c, int reg) {
    if (c->tgt.is_thumb || c->tgt.is_v6m) {
        /* MOV pc, reg: stays in Thumb state whatever bit 0 is. The targets
         * (&&label, longjmp resume) are local labels without the Thumb bit,
         * so BX would switch to ARM state. */
        thumb_emit_u16(c, (uint16_t)(0x4687 | ((reg & 0xF) << 3)));
        return;
    }
    arm32_emit_u32(c, 0xE12FFF10u | (uint32_t)(reg & 0xF));  /* BX reg */
}

/* &&label: MOVW/MOVT a full PC-relative offset plus PC; ADR cannot reach far. */
static size_t aarch32_emit_lea_label(ZeroCCCompiler *c, int dst_reg) {
    size_t patch_pos = me_get_offset(c);
    uint32_t rd = (uint32_t)(dst_reg & 0xF);
    if (c->tgt.is_thumb) {
        thumb_emit_u32(c, 0xF240, (uint16_t)(rd << 8)); /* movw rd, #0 */
        thumb_emit_u32(c, 0xF2C0, (uint16_t)(rd << 8)); /* movt rd, #0 */
        thumb_emit_u16(c, (uint16_t)(0x4478u | ((rd & 8u) << 4) | (rd & 7u))); /* add rd, pc */
    } else {
        arm32_emit_u32(c, 0xE3000000u | (rd << 12));               /* movw rd, #0 */
        arm32_emit_u32(c, 0xE3400000u | (rd << 12));               /* movt rd, #0 */
        arm32_emit_u32(c, 0xE08F0000u | (rd << 12) | rd);          /* add rd, pc, rd */
    }
    return patch_pos;
}

static void aarch32_emit_ret(ZeroCCCompiler *c) {
    if (c->tgt.is_thumb) {
        thumb_emit_u16(c, 0x4770); /* bx lr (for normal and Cortex-M ISR return) */
        return;
    }
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    if (cur_fn && cur_fn->is_interrupt) {
        if (cur_fn->interrupt_mode <= 1) {
            arm32_emit_u32(c, 0xE25EF004u); /* subs pc, lr, #4 */
        } else {
            arm32_emit_u32(c, 0xE1B0F00Eu); /* movs pc, lr */
        }
        return;
    }
    arm32_emit_u32(c, 0xE12FFF1Eu);  /* BX lr */
}

static void aarch32_emit_label(ZeroCCCompiler *c, const char *name) {
    (void)c; (void)name;
}

size_t aarch32_patch_jmp(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset) {
    if (c->tgt.is_v6m) return aarch32_v6m_patch(c, patch_offset, target_offset);
    if (patch_offset + 4 <= c->out.text_section.length) {
        if (c->tgt.is_thumb) {
            const unsigned char *insn = (const unsigned char *)c->out.text_section.data + patch_offset;
            uint16_t orig_hw1 = (uint16_t)(insn[0] | (insn[1] << 8));
            uint16_t orig_hw2 = (uint16_t)(insn[2] | (insn[3] << 8));
            int32_t diff = (int32_t)target_offset - (int32_t)(patch_offset + 4);
            if ((orig_hw1 & 0xFBF0) == 0xF240 && !(orig_hw2 & 0x8000)) { /* MOVW, not B<cc>.W */
                /* The ADD at +8 reads PC as +12; bit 0 stays clear (MOV pc). */
                uint32_t off = (uint32_t)(target_offset - (patch_offset + 12));
                for (int half = 0; half < 2; half++) {
                    size_t at = patch_offset + (size_t)half * 4;
                    uint32_t v = (off >> (16 * half)) & 0xFFFFu;
                    uint32_t hw1 = (half ? 0xF2C0u : 0xF240u) | (((v >> 11) & 1u) << 10) | (v >> 12);
                    uint32_t hw2 = (orig_hw2 & 0x0F00u) | (((v >> 8) & 7u) << 12) | (v & 255u);
                    me_patch_u32(c, at, hw1 | (hw2 << 16));
                }
            } else if ((orig_hw2 & 0xD000) == 0x9000) {
                /* Unconditional b.w */
                uint32_t S = ((uint32_t)diff >> 24) & 1;
                uint32_t I1 = ((uint32_t)diff >> 23) & 1;
                uint32_t I2 = ((uint32_t)diff >> 22) & 1;
                uint32_t J1 = (~I1 ^ S) & 1;
                uint32_t J2 = (~I2 ^ S) & 1;
                uint32_t imm10 = ((uint32_t)diff >> 12) & 0x3FF;
                uint32_t imm11 = ((uint32_t)diff >> 1) & 0x7FF;
                uint16_t hw1 = (uint16_t)(0xF000 | (S << 10) | imm10);
                uint16_t hw2 = (uint16_t)(0x9000 | (J1 << 13) | (J2 << 11) | imm11);
                c->out.text_section.data[patch_offset] = (uint8_t)(hw1 & 0xFF);
                c->out.text_section.data[patch_offset + 1] = (uint8_t)((hw1 >> 8) & 0xFF);
                c->out.text_section.data[patch_offset + 2] = (uint8_t)(hw2 & 0xFF);
                c->out.text_section.data[patch_offset + 3] = (uint8_t)((hw2 >> 8) & 0xFF);
            } else if ((orig_hw2 & 0xD000) == 0x8000) {
                /* Conditional b<cc>.w */
                uint32_t S = ((uint32_t)diff >> 20) & 1;
                uint32_t J2 = ((uint32_t)diff >> 19) & 1;
                uint32_t J1 = ((uint32_t)diff >> 18) & 1;
                uint32_t imm6 = ((uint32_t)diff >> 12) & 0x3F;
                uint32_t imm11 = ((uint32_t)diff >> 1) & 0x7FF;
                uint16_t hw1 = (uint16_t)((orig_hw1 & 0xFFC0) | (S << 10) | imm6);
                uint16_t hw2 = (uint16_t)(0x8000 | (J1 << 13) | (J2 << 11) | imm11);
                c->out.text_section.data[patch_offset] = (uint8_t)(hw1 & 0xFF);
                c->out.text_section.data[patch_offset + 1] = (uint8_t)((hw1 >> 8) & 0xFF);
                c->out.text_section.data[patch_offset + 2] = (uint8_t)(hw2 & 0xFF);
                c->out.text_section.data[patch_offset + 3] = (uint8_t)((hw2 >> 8) & 0xFF);
            }
            return patch_offset;
        }
        uint32_t orig = 0;
        memcpy(&orig, c->out.text_section.data + patch_offset, 4);
        int64_t byte_diff = (int64_t)target_offset - (int64_t)(patch_offset + 8);
        if ((orig & 0x0FF00000u) == 0x03000000u) { /* &&label: ADD at +8 */
            uint32_t off = (uint32_t)(target_offset - (patch_offset + 16));
            uint32_t rd = orig & 0x0000F000u;
            uint32_t lo = off & 0xFFFFu, hi = off >> 16;
            me_patch_u32(c, patch_offset, 0xE3000000u | ((lo >> 12) << 16) | rd | (lo & 0xFFFu));
            me_patch_u32(c, patch_offset + 4, 0xE3400000u | ((hi >> 12) << 16) | rd | (hi & 0xFFFu));
        } else {
            int32_t rel = (int32_t)(byte_diff >> 2);
            uint32_t patched = (orig & 0xFF000000u) | ((uint32_t)rel & 0x00FFFFFFu);
            me_patch_u32(c, patch_offset, patched);
        }
    }
    return patch_offset;
}

/* Resolve all recorded label patches */
static void aarch32_resolve_labels(ZeroCCCompiler *c) {
    for (int i = 0; i < c->label_count; i++) {
        size_t target = c->labels[i].offset;
        for (int j = 0; j < c->labels[i].patch_count; j++) {
            aarch32_patch_jmp(c, c->labels[i].patches[j], target);
        }
    }
}

/* =========================================================================
 * Parameter spilling / function setup
 * ========================================================================= */
static void aarch32_emit_param_save_int(ZeroCCCompiler *c, int reg_idx, int32_t offset) {
    if (reg_idx < 0 || reg_idx >= 4) return;
    int reg = aarch32_int_arg_regs[reg_idx];
    aarch32_emit_store(c, reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -offset));
}
static void aarch32_emit_param_save_fp(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single) {
    if (reg_idx < 0 || reg_idx >= (is_single == 6 ? 16 : 8)) return;
    int reg = aarch32_fp_arg_regs[is_single == 6 ? 0 : reg_idx];
    int base = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -offset);
    if (is_single == 5) {
        /* _Float16 parameter (FP-register ABI): the binary16 bits are
         * the low 16 of d<reg>, i.e. of s<2*reg>. vmov them to scratch
         * r12 and strh just 2 bytes. Encodings verified against GNU as:
         * vmov ip, s3 = 0xEE11CA90 (0xEE100A10 | Rt<<12 | (S>>1)<<16 |
         * (S&1)<<7); strh ip, [fp, #-4] = 0xE14BC0B4 (0xE1C000B0 with
         * U bit at 23, imm8 split hi/lo). */
        int s = 2 * reg;
        int ip = BE(c)->scratch_reg1;   /* r12 */
        arm32_emit_u32(c, 0xEE100A10u | ((uint32_t)(ip & 0xF) << 12) |
                          ((uint32_t)(s >> 1) << 16) | ((uint32_t)(s & 1) << 7));
        if (disp >= -255 && disp <= 255) {
            uint32_t u = disp < 0 ? 0 : (1u << 23);
            uint32_t mag = (uint32_t)(disp < 0 ? -disp : disp);
            arm32_emit_u32(c, 0xE1C000B0u | u | ((uint32_t)(base & 0xF) << 16) |
                              ((uint32_t)(ip & 0xF) << 12) | ((mag >> 4) << 8) | (mag & 0xF));
        } else {
            int addr = BE(c)->scratch_reg2;   /* r9 */
            aarch32_emit_lea(c, addr, base, disp);
            arm32_emit_u32(c, 0xE1C000B0u | (1u << 23) | ((uint32_t)(addr & 0xF) << 16) |
                              ((uint32_t)(ip & 0xF) << 12));
        }
        return;
    }
    if (is_single == 6) {
        /* AAPCS-VFP single float in s<reg_idx> (back-filled): VSTR s<n>, the
         * low 4 bytes of the parameter slot, where the float is read from. */
        int s_reg = reg_idx;
        int Ds = s_reg & 1, Vs = (s_reg >> 1) & 0xF;
        int b = base, o = disp;
        if (!((o >= 0 && o <= 1020 && (o & 3) == 0) || (o < 0 && o >= -1020 && ((-o) & 3) == 0))) {
            aarch32_emit_lea(c, 14, base, disp);
            b = 14; o = 0;
        }
        uint32_t up = o >= 0 ? 0xED800A00u : 0xED000A00u;
        arm32_emit_u32(c, up | ((uint32_t)Ds << 22) | ((uint32_t)(b & 0xF) << 16) | ((uint32_t)Vs << 12) | (uint32_t)((o >= 0 ? o : -o) / 4));
        return;
    }
    aarch32_emit_store_fp(c, reg, base, disp);
    /* AAPCS VFP variant uses d0-d7 for both float/double */
}
static void aarch32_emit_variadic_spill(ZeroCCCompiler *c, int first, int32_t base_offset) {
    int fp = BE(c)->fp_reg;
    int entry = zc_target_caller_arg_offset(c);
    int gp_base = entry - ZC_A32_VA_SAVE;
    for (int off = first; off < entry; off += ZC_VA32_WORD) {
        int arg = (off - gp_base) / ZC_VA32_WORD;
        aarch32_emit_store(c, BE(c)->conv->int_arg_regs[arg], fp, off);
    }
    aarch32_emit_lea(c, 12, fp, first);
    aarch32_emit_store(c, 12, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -base_offset));
}
static void aarch32_emit_variadic_al_setup(ZeroCCCompiler *c, int num_fp_args) {
    (void)c; (void)num_fp_args;
}

/* =========================================================================
 * Const / Stack adjust / Stack align wrappers for function pointer compatibility
 * ========================================================================= */
static void aarch32_emit_const(ZeroCCCompiler *c, int64_t value) {
    (void)c; (void)value;
}

static void aarch32_emit_stack_adjust(ZeroCCCompiler *c, int32_t delta) {
    aarch32_emit_lea(c, 13, 13, delta);  /* add sp, sp, delta */
}

static void aarch32_emit_stack_align(ZeroCCCompiler *c, uint8_t alignment) {
    (void)c; (void)alignment;
}

#include "zero_cc/isa/aarch32/aarch32_asm.c"
#include "zero_cc/isa/isa_backend_int128.h"

/* =========================================================================
 * Code offset getter
 * ========================================================================= */
static size_t aarch32_get_code_offset(ZeroCCCompiler *c) {
    return c->out.text_section.length;
}

/* =========================================================================
 * AArch32 backend instance - zero-initialized, populated by aarch32_init_backend()
 * ========================================================================= */
ZeroCCISABackend aarch32_backend;

/* AArch32's own optional groups: the table is runtime-populated, so the
 * groups are separate statics the backend points at. */
static ZeroCCBackendSIMD128 aarch32_simd128;
static ZeroCCBackendInt128 aarch32_int128;

void aarch32_init_backend(void) {
    memset(&aarch32_backend, 0, sizeof(aarch32_backend));
    memset(&aarch32_simd128, 0, sizeof(aarch32_simd128));
    memset(&aarch32_int128, 0, sizeof(aarch32_int128));
    aarch32_backend.simd128 = &aarch32_simd128;
    aarch32_backend.int128 = &aarch32_int128;
    aarch32_backend.isa = ISA_AARCH32;
    aarch32_backend.regs = &aarch32_regs;
    aarch32_backend.conv = &aarch32_conv;
    aarch32_backend.fp_reg = 11;  /* r11 */
    aarch32_backend.sp_reg = 13;  /* sp */
    aarch32_backend.scratch_reg1 = 12;  /* r12 (ip) */
    aarch32_backend.scratch_reg2 = 9;   /* r9 (caller-saved, non-arg) */
    aarch32_backend.fp_scratch_reg1 = 15;
    aarch32_backend.fp_scratch_reg2 = 14;
    aarch32_backend.g128_scratch_lo[0] = 12;  /* r12 */
    aarch32_backend.g128_scratch_hi[0] = 9;   /* r9 */
    aarch32_backend.g128_scratch_lo[1] = 8;   /* r8 */
    aarch32_backend.g128_scratch_hi[1] = 10;  /* r10 */
    aarch32_backend.g128_scratch_pair_count = 2;
    aarch32_backend.callee_save_frame_reserve = ZC_A32_CALLEE_SAVE_RESERVE;

    /* MC emitters */
    aarch32_backend.core.emit_prologue = aarch32_emit_prologue;
    aarch32_backend.core.emit_leave = aarch32_emit_leave;
    aarch32_backend.core.emit_epilogue = aarch32_emit_epilogue;
    aarch32_backend.core.get_code_offset = aarch32_get_code_offset;
    aarch32_backend.core.emit_stack_guard_init = aarch32_emit_stack_guard_init;
    aarch32_backend.core.emit_stack_guard_check = aarch32_emit_stack_guard_check;

    aarch32_backend.core.emit_prologue_asm = aarch32_emit_prologue_asm;
    aarch32_backend.core.emit_epilogue_asm = aarch32_emit_epilogue_asm;
    aarch32_backend.core.emit_stack_guard_init_asm = aarch32_emit_stack_guard_init_asm;
    aarch32_backend.core.emit_stack_guard_check_asm = aarch32_emit_stack_guard_check_asm;
    aarch32_backend.core.get_hw_reg_name = aarch32_get_hw_reg_name;
    aarch32_backend.core.get_vec_reg_name = aarch32_get_vec_reg_name;
    aarch32_backend.core.emit_load_sized_asm = aarch32_emit_load_sized_asm;
    aarch32_backend.core.emit_store_sized_asm = aarch32_emit_store_sized_asm;
    aarch32_backend.core.emit_test_zero_asm = aarch32_emit_test_zero_asm;
    aarch32_backend.core.emit_cmp_regs_asm = aarch32_emit_cmp_regs_asm;

    aarch32_backend.core.emit_mov_imm = aarch32_emit_mov_imm;
    aarch32_backend.core.emit_add = aarch32_emit_add;
    aarch32_backend.core.emit_sub = aarch32_emit_sub;
    aarch32_backend.core.emit_mul = aarch32_emit_mul;
    aarch32_backend.core.emit_div = aarch32_emit_div;
    aarch32_backend.core.emit_mod = aarch32_emit_mod;
    aarch32_backend.core.emit_and = aarch32_emit_and;
    aarch32_backend.core.emit_or = aarch32_emit_or;
    aarch32_backend.core.emit_xor = aarch32_emit_xor;
    aarch32_backend.core.emit_shl = aarch32_emit_shl;
    aarch32_backend.core.emit_shr = aarch32_emit_shr;
    aarch32_backend.core.emit_sar = aarch32_emit_sar;
    aarch32_backend.core.emit_cmp = aarch32_emit_cmp;
    aarch32_backend.core.emit_alu_imm = aarch32_emit_alu_imm;
    aarch32_backend.core.emit_cmp_imm = aarch32_emit_cmp_imm;
    aarch32_backend.core.alu_imm_encodable = aarch32_alu_imm_encodable;
    aarch32_backend.core.emit_cond_set = aarch32_emit_cond_set;
    aarch32_backend.core.emit_setl = aarch32_emit_setl;
    aarch32_backend.core.emit_setle = aarch32_emit_setle;
    aarch32_backend.core.emit_setg = aarch32_emit_setg;
    aarch32_backend.core.emit_setge = aarch32_emit_setge;
    aarch32_backend.core.emit_sete = aarch32_emit_sete;
    aarch32_backend.core.emit_setne = aarch32_emit_setne;
    aarch32_backend.core.emit_neg = aarch32_emit_neg;
    aarch32_backend.core.emit_extend = aarch32_emit_extend;
    aarch32_backend.core.emit_mov_reg = aarch32_emit_mov_reg;
    aarch32_backend.core.emit_not = aarch32_emit_not;
    aarch32_backend.core.emit_test = aarch32_emit_test;
    aarch32_backend.core.emit_cqo = aarch32_emit_cqo;
    aarch32_backend.core.emit_idiv = aarch32_emit_idiv;
    aarch32_backend.core.emit_lea = aarch32_emit_lea;
    aarch32_backend.core.emit_push_reg = aarch32_emit_push_reg;
    aarch32_backend.core.emit_pop_reg = aarch32_emit_pop_reg;
    aarch32_backend.core.emit_add_imm = aarch32_emit_add_imm;
    aarch32_backend.core.emit_sub_imm = aarch32_emit_sub_imm;
    aarch32_backend.core.emit_inc = aarch32_emit_inc;
    aarch32_backend.core.emit_dec = aarch32_emit_dec;

    aarch32_backend.simd128->patch_jmp = aarch32_patch_jmp;
    aarch32_backend.simd128->resolve_labels = aarch32_resolve_labels;

    aarch32_backend.core.get_int_reg = aarch32_get_int_reg;
    aarch32_backend.core.get_fp_reg = aarch32_get_fp_reg;

    aarch32_backend.core.emit_load = aarch32_emit_load;
    aarch32_backend.core.emit_store = aarch32_emit_store;

    aarch32_backend.core.emit_deref = aarch32_emit_deref;
    aarch32_backend.core.emit_load_byte = aarch32_emit_load_byte;
    aarch32_backend.core.emit_load_16 = aarch32_emit_load_16;
    aarch32_backend.core.emit_load_32 = aarch32_emit_load_32;
    aarch32_backend.core.emit_store_byte = aarch32_emit_store_byte;
    aarch32_backend.core.emit_store_16 = aarch32_emit_store_16;
    aarch32_backend.core.emit_store_32 = aarch32_emit_store_32;
    aarch32_backend.core.emit_store_64 = aarch32_emit_store_64;
    aarch32_backend.core.emit_lea_rip = aarch32_emit_lea_rip;

    aarch32_backend.core.emit_jmp = aarch32_emit_jmp;
    aarch32_backend.core.emit_jeq = aarch32_emit_jeq;
    aarch32_backend.core.emit_jne = aarch32_emit_jne;
    aarch32_backend.core.emit_jlt = aarch32_emit_jlt;
    aarch32_backend.core.emit_jle = aarch32_emit_jle;
    aarch32_backend.core.emit_jgt = aarch32_emit_jgt;
    aarch32_backend.core.emit_jge = aarch32_emit_jge;
    aarch32_backend.core.emit_jcond = aarch32_emit_jcond;

    aarch32_backend.core.emit_call = aarch32_emit_call;
    aarch32_backend.core.emit_call_reg = aarch32_emit_call_reg;
    aarch32_backend.core.emit_jmp_reg = aarch32_emit_jmp_reg;
    aarch32_backend.core.emit_lea_label = aarch32_emit_lea_label;
    aarch32_backend.core.emit_ret = aarch32_emit_ret;
    aarch32_backend.core.emit_label = aarch32_emit_label;

    aarch32_backend.core.emit_load_fp = aarch32_emit_load_fp;
    aarch32_backend.core.emit_store_fp = aarch32_emit_store_fp;
    aarch32_backend.core.emit_load_fp_rodata = aarch32_emit_load_fp_rodata;
    aarch32_backend.core.emit_vloadsd = aarch32_emit_vloadsd_unaligned;
    aarch32_backend.core.emit_vstoredsd = aarch32_emit_vstoresd_unaligned;
    aarch32_backend.core.emit_vloadss = aarch32_emit_vloadss_unaligned;
    aarch32_backend.core.emit_vstoress = aarch32_emit_vstoress_unaligned;
    aarch32_backend.core.emit_vloadss_raw = aarch32_emit_load_single_fp_raw;
    aarch32_backend.core.emit_vstoress_raw = aarch32_emit_store_single_fp_raw;
    aarch32_backend.simd128->emit_cvttsd2ss = aarch32_emit_fp_cvttsd2ss;
    aarch32_backend.simd128->emit_cvtsd2ss = aarch32_emit_fp_cvttsd2ss;
    aarch32_backend.simd128->emit_cvtss2sd = aarch32_emit_fp_cvtss2sd;
    aarch32_backend.simd128->emit_cvtsi2ss = aarch32_emit_fp_cvtsi2ss;

    aarch32_backend.core.emit_fp_add = aarch32_emit_fp_add;
    aarch32_backend.core.emit_fp_sub = aarch32_emit_fp_sub;
    aarch32_backend.core.emit_fp_mul = aarch32_emit_fp_mul;
    aarch32_backend.core.emit_fp_div = aarch32_emit_fp_div;
    aarch32_backend.core.emit_fp_neg = aarch32_emit_fp_neg;
    aarch32_backend.core.emit_fp_cmp = aarch32_emit_fp_cmp;
    aarch32_backend.core.emit_fp_cvtsi = aarch32_emit_fp_cvtsi;
    aarch32_backend.core.emit_fp_cvtsf = aarch32_emit_fp_cvtsf;
    aarch32_backend.core.emit_fp_mov = aarch32_emit_fp_mov;

    aarch32_backend.core.emit_param_save_int = aarch32_emit_param_save_int;
    aarch32_backend.core.emit_param_save_fp = aarch32_emit_param_save_fp;
    aarch32_backend.core.emit_variadic_spill = aarch32_emit_variadic_spill;
    aarch32_backend.core.emit_variadic_al_setup = aarch32_emit_variadic_al_setup;

    aarch32_backend.core.emit_vla_alloc = aarch32_emit_vla_alloc;

    /* Phase 2: NEON 128-bit vector load/store */
    aarch32_backend.simd128->emit_vload = aarch32_emit_vload;
    aarch32_backend.simd128->emit_vstore = aarch32_emit_vstore;

    /* Phase 2: 64-bit multiply/divide/modulo */
    aarch32_backend.int128->emit_mul64 = aarch32_emit_mul64;
    aarch32_backend.int128->emit_div64 = aarch32_emit_div64;
    aarch32_backend.int128->emit_mod64 = aarch32_emit_mod64;
    aarch32_backend.int128->emit_udiv64 = aarch32_emit_udiv64;
    aarch32_backend.int128->emit_umod64 = aarch32_emit_umod64;

    /* Phase 2: GPR64 pair operations */
    aarch32_backend.int128->emit_add64 = aarch32_emit_add64;
    aarch32_backend.int128->emit_sub64 = aarch32_emit_sub64;
    aarch32_backend.int128->emit_and64 = aarch32_emit_and64;
    aarch32_backend.int128->emit_or64 = aarch32_emit_or64;
    aarch32_backend.int128->emit_xor64 = aarch32_emit_xor64;
    aarch32_backend.int128->emit_not64 = aarch32_emit_not64;
    aarch32_backend.int128->emit_neg64 = aarch32_emit_neg64;
    aarch32_backend.int128->emit_shl64 = aarch32_emit_shl64;
    aarch32_backend.int128->emit_shr64 = aarch32_emit_shr64;
    aarch32_backend.int128->emit_sar64 = aarch32_emit_sar64;
    aarch32_backend.int128->emit_cmp64 = aarch32_emit_cmp64;
    aarch32_backend.int128->emit_mov64 = aarch32_emit_mov64;
    aarch32_backend.int128->emit_load64 = aarch32_emit_load64;
    aarch32_backend.int128->emit_store64 = aarch32_emit_store64;
    aarch32_backend.int128->emit_zext32_64 = aarch32_emit_zext32_64;
    aarch32_backend.int128->emit_sext32_64 = aarch32_emit_sext32_64;
    aarch32_backend.int128->emit_trunc64_32 = aarch32_emit_trunc64_32;
    aarch32_backend.int128->emit_mov64_imm = aarch32_emit_mov64_imm;

    aarch32_backend.core.emit_atomic_xadd = aarch32_emit_atomic_xadd;
    aarch32_backend.core.emit_atomic_or = aarch32_emit_atomic_or;
    aarch32_backend.core.emit_atomic_and = aarch32_emit_atomic_and;
    aarch32_backend.core.emit_atomic_xor = aarch32_emit_atomic_xor;
    aarch32_backend.core.emit_atomic_cmpxchg = aarch32_emit_atomic_cmpxchg;
    aarch32_backend.core.emit_atomic_cmpxchg_bool = aarch32_emit_atomic_cmpxchg_bool;
    aarch32_backend.core.emit_atomic_xchg = aarch32_emit_atomic_xchg;
    aarch32_backend.core.emit_mfence = aarch32_emit_mfence;

    aarch32_backend.core.emit_trap = aarch32_emit_trap;
    aarch32_backend.core.emit_trap_asm = aarch32_emit_trap_asm;
    aarch32_backend.core.emit_atomic_asm = aarch32_emit_atomic_asm;
    aarch32_backend.core.emit_semihosting = aarch32_emit_semihosting;
    aarch32_backend.core.emit_semihosting_asm = aarch32_emit_semihosting_asm;
    aarch32_backend.core.emit_ovf_trap = aarch32_emit_ovf_trap;
    aarch32_backend.core.emit_ovf_trap_asm = aarch32_emit_ovf_trap_asm;
    aarch32_backend.core.emit_asan_check = aarch32_emit_asan_check;
    aarch32_backend.core.emit_asan_check_asm = aarch32_emit_asan_check_asm;
    aarch32_backend.core.emit_syscall = aarch32_emit_syscall;
    aarch32_backend.core.emit_clone = aarch32_emit_clone;
    aarch32_backend.core.emit_cmp_zero = aarch32_emit_cmp_zero;
    aarch32_backend.core.emit_lnot = aarch32_emit_lnot;

    aarch32_backend.core.emit_const = aarch32_emit_const;
    aarch32_backend.core.emit_stack_adjust = aarch32_emit_stack_adjust;
    aarch32_backend.core.emit_stack_align = aarch32_emit_stack_align;

    aarch32_backend.core.emit_inline_asm_mc = aarch32_emit_inline_asm_mc;
    aarch32_backend.core.emit_filescope_asm_mc = aarch32_emit_filescope_asm_mc;

    /* ASM emitters (Phase 1 & 2) */
    aarch32_init_asm_emission(&aarch32_backend);
}
