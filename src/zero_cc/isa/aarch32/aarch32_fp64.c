/* AArch32 raw (machine-code) VFP scalar and 64-bit (lo,hi) pair emitters,
 * split out of aarch32.c */
#include "zero_cc/isa/aarch32/aarch32_internal.h"

/* =========================================================================
 * Floating point (VFPv3) - Phase 2
 * ========================================================================= */

/* VFP Load Double: VLDR dD, [Rn, #offset] */
void aarch32_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    if (dst_reg >= 64) {
        /* 64 + n: VLDR s<n>, the low 4 bytes of the slot (AAPCS-VFP single
         * argument register, see ir/lowering/mc/call.c). */
        int s_reg = dst_reg - 64;
        int Ds = s_reg & 1;
        int Vs = (s_reg >> 1) & 0xF;
        int base = base_reg, off = offset;
        if (!((off >= 0 && off <= 1020 && (off & 3) == 0) || (off < 0 && off >= -1020 && ((-off) & 3) == 0))) {
            int scratch = 14; /* lr: r12 and r9 may hold the other operand of the op */
            aarch32_emit_lea(c, scratch, base_reg, offset);
            base = scratch; off = 0;
        }
        uint32_t up = off >= 0 ? 0xED900A00u : 0xED100A00u;
        int imm8 = (off >= 0 ? off : -off) / 4;
        arm32_emit_u32(c, up | (Ds << 22) | ((base & 0xF) << 16) | (Vs << 12) | imm8);
        return;
    }
    int D = (dst_reg >> 4) & 1;
    int Vd = dst_reg & 0xF;
    if (offset >= 0 && offset <= 1020 && (offset & 3) == 0) {
        int imm8 = offset / 4;
        arm32_emit_u32(c, 0xED900B00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else if (offset < 0 && offset >= -1020 && ((-offset) & 3) == 0) {
        int imm8 = (-offset) / 4;
        arm32_emit_u32(c, 0xED100B00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else {
        int scratch = 14; /* lr: r12 and r9 may hold the other operand of the op */
        aarch32_emit_lea(c, scratch, base_reg, offset);
        arm32_emit_u32(c, 0xED900B00u | (D << 22) | ((scratch & 0xF) << 16) | (Vd << 12) | 0);
    }
}

/* VFP Store Double: VSTR dD, [Rn, #offset] */
void aarch32_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    int D = (src_reg >> 4) & 1;
    int Vd = src_reg & 0xF;
    if (offset >= 0 && offset <= 1020 && (offset & 3) == 0) {
        int imm8 = offset / 4;
        arm32_emit_u32(c, 0xED800B00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else if (offset < 0 && offset >= -1020 && ((-offset) & 3) == 0) {
        int imm8 = (-offset) / 4;
        arm32_emit_u32(c, 0xED000B00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else {
        int scratch = 14; /* lr: r12 and r9 may hold the other operand of the op */
        aarch32_emit_lea(c, scratch, base_reg, offset);
        arm32_emit_u32(c, 0xED800B00u | (D << 22) | ((scratch & 0xF) << 16) | (Vd << 12) | 0);
    }
}

/* VFP Load Single: VLDR.32 s(2*dst_reg), [Rn, #offset] */
void aarch32_emit_load_single_fp_raw(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* Sprint 830: dst_reg >= 16 encodes the odd lane s(2*(dst-16)+1). */
    int s_reg = dst_reg >= 16 ? (dst_reg - 16) * 2 + 1 : dst_reg * 2;
    int D = s_reg & 1;
    int Vd = (s_reg >> 1) & 0xF;
    if (offset >= 0 && offset <= 1020 && (offset & 3) == 0) {
        int imm8 = offset / 4;
        arm32_emit_u32(c, 0xED900A00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else if (offset < 0 && offset >= -1020 && ((-offset) & 3) == 0) {
        int imm8 = (-offset) / 4;
        arm32_emit_u32(c, 0xED100A00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else {
        int scratch = 14; /* lr: r12 and r9 may hold the other operand of the op */
        aarch32_emit_lea(c, scratch, base_reg, offset);
        arm32_emit_u32(c, 0xED900A00u | (D << 22) | ((scratch & 0xF) << 16) | (Vd << 12) | 0);
    }
}

/* VFP Load Single and Widen to Double: VLDR.32 + VCVT.F64.F32 */
void aarch32_emit_load_single_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    aarch32_emit_load_single_fp_raw(c, dst_reg, base_reg, offset);
    int s_reg = dst_reg * 2;
    int D = (dst_reg >> 4) & 1, Vd = dst_reg & 0xF;
    int M = s_reg & 1, Vm = (s_reg >> 1) & 0xF;
    arm32_emit_u32(c, 0xEEB70AC0u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
}

/* VFP Store Single: VSTR.32 s(2*src_reg), [Rn, #offset] */
void aarch32_emit_store_single_fp_raw(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    int s_reg = src_reg >= 16 ? (src_reg - 16) * 2 + 1 : src_reg * 2; /* 830 odd lane */
    int D = s_reg & 1;
    int Vd = (s_reg >> 1) & 0xF;
    if (offset >= 0 && offset <= 1020 && (offset & 3) == 0) {
        int imm8 = offset / 4;
        arm32_emit_u32(c, 0xED800A00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else if (offset < 0 && offset >= -1020 && ((-offset) & 3) == 0) {
        int imm8 = (-offset) / 4;
        arm32_emit_u32(c, 0xED000A00u | (D << 22) | ((base_reg & 0xF) << 16) | (Vd << 12) | imm8);
    } else {
        int scratch = 14; /* lr: r12 and r9 may hold the other operand of the op */
        aarch32_emit_lea(c, scratch, base_reg, offset);
        arm32_emit_u32(c, 0xED800A00u | (D << 22) | ((scratch & 0xF) << 16) | (Vd << 12) | 0);
    }
}

/* VFP Narrow Double to Single and Store: VCVT.F32.F64 s30, d<src_reg> + VSTR.32 s30 */
void aarch32_emit_store_single_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    int tmp_d = 15; /* 15 -> s30 */
    int s_dst = tmp_d * 2;
    int D = s_dst & 1, Vd = (s_dst >> 1) & 0xF;
    int M = (src_reg >> 4) & 1, Vm = src_reg & 0xF;
    arm32_emit_u32(c, 0xEEB70BC0u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
    aarch32_emit_store_single_fp_raw(c, tmp_d, base_reg, offset);
}

/* VFP In-register Narrow Double to Single: VCVT.F32.F64 */
void aarch32_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src) {
    int s_dst = dst * 2;
    int D = s_dst & 1, Vd = (s_dst >> 1) & 0xF;
    int M = (src >> 4) & 1, Vm = src & 0xF;
    arm32_emit_u32(c, 0xEEB70BC0u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
}

/* VFP In-register Widen Single to Double: VCVT.F64.F32 */
void aarch32_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src) {
    int s_src = src * 2;
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int M = s_src & 1, Vm = (s_src >> 1) & 0xF;
    arm32_emit_u32(c, 0xEEB70AC0u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
}

/* VFP Signed Int to Single: VMOV + VCVT.F32.S32 */
void aarch32_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int dst, int src) {
    /* vmov s28, Rm (s28 = low half of d14, a reserved FP scratch: never s0,
     * which aliases allocatable d0) */
    arm32_emit_u32(c, 0xEE000A10u | (14u << 16) | ((src & 0xF) << 12));
    /* vcvt.f32.s32 s<2*dst>, s28 */
    int s_dst = dst * 2;
    int D = s_dst & 1, Vd = (s_dst >> 1) & 0xF;
    arm32_emit_u32(c, 0xEEB80AC0u | (D << 22) | (Vd << 12) | 14u);
}

/* VFP Load Double from rodata: LDR dD, =address (via literal pool) */
void aarch32_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset) {
    int scratch = 12; /* r12 (IP) */
    uint32_t r = (uint32_t)(scratch & 0xF);
    uint16_t lo16 = (uint16_t)(rodata_offset & 0xFFFF);
    uint16_t hi16 = (uint16_t)((rodata_offset >> 16) & 0xFFFF);
    uint32_t imm4_lo = ((uint32_t)lo16 >> 12) & 0xF;
    uint32_t imm12_lo = (uint32_t)lo16 & 0xFFF;
    uint32_t imm4_hi = ((uint32_t)hi16 >> 12) & 0xF;
    uint32_t imm12_hi = (uint32_t)hi16 & 0xFFF;
    arm32_emit_u32(c, 0xE3000000u | (imm4_lo << 16) | (r << 12) | imm12_lo);  /* movw r12, #lo16 */
    size_t patch_pos = me_get_offset(c);
    arm32_emit_u32(c, 0xE3400000u | (imm4_hi << 16) | (r << 12) | imm12_hi);  /* movt r12, #hi16 */
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = scratch;
        c->out.str_reloc_count++;
    }
    aarch32_emit_load_fp(c, dst_reg, scratch, 0);
}

/* VFP FADDD: faddd dD, dN, dM */
void aarch32_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int N = (src1 >> 4) & 1, Vn = src1 & 0xF;
    int M = (src2 >> 4) & 1, Vm = src2 & 0xF;
    arm32_emit_u32(c, 0xEE300B00u | (D << 22) | (Vn << 16) | (Vd << 12) | (N << 7) | (M << 5) | Vm);
}

/* VFP FSUBD: fsubd dD, dN, dM */
void aarch32_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int N = (src1 >> 4) & 1, Vn = src1 & 0xF;
    int M = (src2 >> 4) & 1, Vm = src2 & 0xF;
    arm32_emit_u32(c, 0xEE300B40u | (D << 22) | (Vn << 16) | (Vd << 12) | (N << 7) | (M << 5) | Vm);
}

/* VFP FMULD: fmuld dD, dN, dM */
void aarch32_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int N = (src1 >> 4) & 1, Vn = src1 & 0xF;
    int M = (src2 >> 4) & 1, Vm = src2 & 0xF;
    arm32_emit_u32(c, 0xEE200B00u | (D << 22) | (Vn << 16) | (Vd << 12) | (N << 7) | (M << 5) | Vm);
}

/* VFP FDIVD: fdivd dD, dN, dM */
void aarch32_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int N = (src1 >> 4) & 1, Vn = src1 & 0xF;
    int M = (src2 >> 4) & 1, Vm = src2 & 0xF;
    arm32_emit_u32(c, 0xEE800B00u | (D << 22) | (Vn << 16) | (Vd << 12) | (N << 7) | (M << 5) | Vm);
}

/* VFP FNEGD: fnegd dD, dN */
void aarch32_emit_fp_neg(ZeroCCCompiler *c, int dst, int src) {
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int M = (src >> 4) & 1, Vm = src & 0xF;
    arm32_emit_u32(c, 0xEEB10B40u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
}

/* VFP FCMPD: fcmpd dN, dM (sets FPSCR flags, transfers to APSR) */
void aarch32_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2) {
    int D = (src1 >> 4) & 1, Vd = src1 & 0xF;
    int M = (src2 >> 4) & 1, Vm = src2 & 0xF;
    arm32_emit_u32(c, 0xEEB40B40u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
    arm32_emit_u32(c, 0xEEF1FA10u);  /* vmrs apsr_nzcv, fpscr */
}

/* VFP FTOSIZS: ftosizs Rd, dN (double -> signed int, truncate) */
void aarch32_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src) {
    int M = (fp_src >> 4) & 1, Vm = fp_src & 0xF;
    /* vcvt.s32.f64 s28, dM ; vmov Rd, s28 (s28 = reserved scratch d14 low) */
    arm32_emit_u32(c, 0xEEBD0BC0u | (14u << 12) | (M << 5) | Vm);
    arm32_emit_u32(c, 0xEE100A10u | (14u << 16) | ((int_dst & 0xF) << 12));
}

/* VFP SITOS: sitos dD, Rm (signed int -> double) */
void aarch32_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* vmov s28, Rm ; vcvt.f64.s32 dD, s28 (s28 = reserved scratch d14 low) */
    arm32_emit_u32(c, 0xEE000A10u | (14u << 16) | ((int_src & 0xF) << 12));
    int D = (fp_dst >> 4) & 1, Vd = fp_dst & 0xF;
    arm32_emit_u32(c, 0xEEB80BC0u | (D << 22) | (Vd << 12) | 14u);
}

/* VFP FCPYD: fcpyd dD, dN (move) */
void aarch32_emit_fp_mov(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    int D = (dst >> 4) & 1, Vd = dst & 0xF;
    int M = (src >> 4) & 1, Vm = src & 0xF;
    arm32_emit_u32(c, 0xEEB00B40u | (D << 22) | (Vd << 12) | (M << 5) | Vm);
}

/* =========================================================================
 * NEON 128-bit Vector Load/Store (Phase 2)
 * ========================================================================= */

/* NEON VLD1.64 {qD}, [Rn, #offset] - 128-bit vector load */
void aarch32_emit_vload(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* NEON VLD1.64 encoding: 0xF9... need to verify */
    /* For now, use FLDD to load into d-register pair */
    /* q0 = d0:d1, q1 = d2:d3, etc. */
    int d_reg = dst_reg * 2;  /* qN maps to d(2N):d(2N+1) */
    aarch32_emit_load_fp(c, d_reg, base_reg, offset);
    aarch32_emit_load_fp(c, d_reg + 1, base_reg, offset + 8);
}

/* NEON VST1.64 {qD}, [Rn, #offset] - 128-bit vector store */
void aarch32_emit_vstore(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    int d_reg = src_reg * 2;
    aarch32_emit_store_fp(c, d_reg, base_reg, offset);
    aarch32_emit_store_fp(c, d_reg + 1, base_reg, offset + 8);
}

/* =========================================================================
 * 64-bit Integer Multiply via UMULL/SMULL (Phase 2)
 * ========================================================================= */

/* UMULL: unsigned 64-bit multiply (lo,hi) = a * b */
void aarch32_emit_mul64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    /* Use lr (r14) as dedicated cross-term scratch register.
     * lr is caller-saved, non-allocatable by regalloc, and never used as a spill scratch pair. */
    /* 1. lr = a_lo * b_hi */
    aarch32_emit_mul(c, 14, a_lo, b_hi);
    /* 2. lr = lr + a_hi * b_lo (MLA lr, a_hi, b_lo, lr) */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0x00200090u | (14 << 16) | (14 << 12) | ((b_lo & 0xF) << 8) | (a_hi & 0xF));
    /* 3. (dlo, dhi) = a_lo * b_lo */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_UMULL(dhi, dlo, a_lo, b_lo));
    /* 4. dhi += cross terms */
    aarch32_emit_add(c, dhi, dhi, 14);
}

/* =========================================================================
 * 64-bit Integer Pair Operations (GPR64) for AArch32
 * =========================================================================
 * A 64-bit value lives in a (lo,hi) pair of 32-bit GPRs.
 * lo = lower 32 bits, hi = upper 32 bits.
 */

/* 64-bit ADD: d = a + b (with carry) */
void aarch32_emit_add64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ADD) | ARM_S_BIT |
                   ARM_RD(dlo) | ARM_RN(alo) | ARM_RM(blo));  /* ADDS dlo, alo, blo */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ADC) |
                   ARM_RD(dhi) | ARM_RN(ahi) | ARM_RM(bhi));  /* ADC dhi, ahi, bhi */
}

/* 64-bit SUB: d = a - b (with borrow) */
void aarch32_emit_sub64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SUB) | ARM_S_BIT |
                   ARM_RD(dlo) | ARM_RN(alo) | ARM_RM(blo));  /* SUBS dlo, alo, blo */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_SBC) |
                   ARM_RD(dhi) | ARM_RN(ahi) | ARM_RM(bhi));  /* SBC dhi, ahi, bhi */
}

/* 64-bit AND */
void aarch32_emit_and64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_AND) |
                   ARM_RD(dlo) | ARM_RN(alo) | ARM_RM(blo));
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_AND) |
                   ARM_RD(dhi) | ARM_RN(ahi) | ARM_RM(bhi));
}

/* 64-bit OR */
void aarch32_emit_or64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ORR) |
                   ARM_RD(dlo) | ARM_RN(alo) | ARM_RM(blo));
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_ORR) |
                   ARM_RD(dhi) | ARM_RN(ahi) | ARM_RM(bhi));
}

/* 64-bit XOR */
void aarch32_emit_xor64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_EOR) |
                   ARM_RD(dlo) | ARM_RN(alo) | ARM_RM(blo));
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_EOR) |
                   ARM_RD(dhi) | ARM_RN(ahi) | ARM_RM(bhi));
}

/* 64-bit NOT */
void aarch32_emit_not64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_MVN) |
                   ARM_RD(dlo) | ARM_RM(slo));
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(ARM_OP_MVN) |
                   ARM_RD(dhi) | ARM_RM(shi));
}

/* 64-bit NEG (two's complement) */
void aarch32_emit_neg64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    /* Sprint 450: the immediate operand needs ARM_DP_I_IMM - without
     * it these encoded RSB/RSC against register r0, so aarch32 64-bit
     * negation (e.g. assigning a negative literal to a signed wide
     * bit-field) produced garbage in both words. */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_RSB) | ARM_S_BIT |
                   ARM_RD(dlo) | ARM_RN(slo) | 0);  /* RSBS dlo, slo, #0 */
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_RSC) |
                   ARM_RD(dhi) | ARM_RN(shi) | 0);  /* RSC dhi, shi, #0 */
}

void aarch32_emit_64shift_call(ZeroCCCompiler *c, const char *fn,
                                      int dlo, int dhi, int slo, int shi, int cnt) {
    aarch32_emit_push_reg(c, cnt);
    aarch32_emit_push_reg(c, shi);
    aarch32_emit_push_reg(c, slo);
    aarch32_emit_pop_reg(c, 0);  /* r0 = slo */
    aarch32_emit_pop_reg(c, 1);  /* r1 = shi */
    aarch32_emit_pop_reg(c, 2);  /* r2 = cnt */
    aarch32_emit_call(c, fn);
    if (dlo == 1) {
        if (dhi != 1) aarch32_emit_mov_reg(c, dhi, 1);
        if (dlo != 0) aarch32_emit_mov_reg(c, dlo, 0);
    } else {
        if (dlo != 0) aarch32_emit_mov_reg(c, dlo, 0);
        if (dhi != 1) aarch32_emit_mov_reg(c, dhi, 1);
    }
}

/* 64-bit SHL (left shift) */
void aarch32_emit_shl64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    aarch32_emit_64shift_call(c, "zc_shl64", dlo, dhi, slo, shi, cnt);
}

/* 64-bit SHR (logical right shift) */
void aarch32_emit_shr64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    aarch32_emit_64shift_call(c, "zc_shr64", dlo, dhi, slo, shi, cnt);
}

/* 64-bit SAR (arithmetic right shift) */
void aarch32_emit_sar64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    aarch32_emit_64shift_call(c, "zc_sar64", dlo, dhi, slo, shi, cnt);
}

/* 64-bit CMP */
void aarch32_emit_cmp64(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi) {
    c->lowering.cmp_is_64 = 1;
    c->lowering.cmp64_s1_lo = a_lo; c->lowering.cmp64_s1_hi = a_hi;
    c->lowering.cmp64_s2_lo = b_lo; c->lowering.cmp64_s2_hi = b_hi;
}

/* 64-bit MOV */
void aarch32_emit_mov64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    aarch32_emit_mov_reg(c, dlo, slo);
    aarch32_emit_mov_reg(c, dhi, shi);
}

/* 64-bit LOAD */
void aarch32_emit_load64(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset) {
    if (dlo == base) {
        aarch32_emit_load(c, dhi, base, offset + 4);
        aarch32_emit_load(c, dlo, base, offset);
    } else {
        aarch32_emit_load(c, dlo, base, offset);
        aarch32_emit_load(c, dhi, base, offset + 4);
    }
}

/* 64-bit STORE */
void aarch32_emit_store64(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset) {
    aarch32_emit_store(c, slo, base, offset);
    aarch32_emit_store(c, shi, base, offset + 4);
}

/* 64-bit ZEXT32_64 (zero-extend 32 to 64) */
void aarch32_emit_zext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    aarch32_emit_mov_reg(c, dlo, src);
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dhi) | 0);
}

/* 64-bit SEXT32_64 (sign-extend 32 to 64) */
void aarch32_emit_sext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    if (dhi == src) {
        aarch32_emit_mov_reg(c, dlo, src);
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xE1A00000u | ARM_RD(dhi & 0xF) |
                       ARM_SHIFT_ASR(31) | ARM_RM(dlo & 0xF));  /* ASR dhi, dlo, #31 */
    } else {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xE1A00000u | ARM_RD(dhi & 0xF) |
                       ARM_SHIFT_ASR(31) | ARM_RM(src & 0xF));  /* ASR dhi, src, #31 */
        aarch32_emit_mov_reg(c, dlo, src);
    }
}

/* 64-bit TRUNC64_32 */
void aarch32_emit_trunc64_32(ZeroCCCompiler *c, int dst, int slo, int shi) {
    (void)shi;
    aarch32_emit_mov_reg(c, dst, slo);
}

/* 64-bit MOV_IMM */
void aarch32_emit_mov64_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm) {
    aarch32_emit_mov_imm(c, dlo, (int32_t)(imm & 0xFFFFFFFFLL));
    aarch32_emit_mov_imm(c, dhi, (int32_t)((uint64_t)imm >> 32));
}

/* =========================================================================
 * 64-bit Integer Divide/Modulo via zero_rt helpers (Phase 2)
 * ========================================================================= */

void aarch32_emit_64div_call(ZeroCCCompiler *c, const char *fn,
                                    int dlo, int dhi,
                                    int a_lo, int a_hi, int b_lo, int b_hi) {
    aarch32_emit_push_reg(c, b_hi);
    aarch32_emit_push_reg(c, b_lo);
    aarch32_emit_push_reg(c, a_hi);
    aarch32_emit_push_reg(c, a_lo);
    aarch32_emit_pop_reg(c, 0);  /* r0 */
    aarch32_emit_pop_reg(c, 1);  /* r1 */
    aarch32_emit_pop_reg(c, 2);  /* r2 */
    aarch32_emit_pop_reg(c, 3);  /* r3 */
    aarch32_emit_call(c, fn);
    if (dlo == 1) {
        if (dhi != 1) aarch32_emit_mov_reg(c, dhi, 1);
        if (dlo != 0) aarch32_emit_mov_reg(c, dlo, 0);
    } else {
        if (dlo != 0) aarch32_emit_mov_reg(c, dlo, 0);
        if (dhi != 1) aarch32_emit_mov_reg(c, dhi, 1);
    }
}

void aarch32_emit_div64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    aarch32_emit_64div_call(c, "zc_sdiv64", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}

void aarch32_emit_mod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    aarch32_emit_64div_call(c, "zc_smod64", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}

void aarch32_emit_udiv64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    aarch32_emit_64div_call(c, "zc_udiv64", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}

void aarch32_emit_umod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    aarch32_emit_64div_call(c, "zc_umod64", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}

