#include <stdint.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/riscv/riscv_asm.c"  /* Include assembly emission functions */

/* Shared encoders/helpers live in riscv_common.h (Sprint 114 split). */
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv64_internal.h"

/* RISC-V RV64 backend implementation */
void riscv64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);  /* fwd (big frames); extern: also used by riscv32.c prologue */
void riscv64_emit_mov_reg(ZeroCCCompiler *c, int dst, int src);          /* fwd */
static void riscv64_emit_leave(ZeroCCCompiler *c);                               /* fwd */
void riscv64_emit_ret(ZeroCCCompiler *c);                                        /* fwd */

static void riscv64_emit_prologue(ZeroCCCompiler *c, size_t stack_size, uint32_t callee_save_mask) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (c->lowering.is_frameless && !is_isr) return;
    (void)callee_save_mask;
    int header = zc_target_caller_arg_offset(c);

    if (is_isr) {
        static const int caller_regs[15] = {5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-16 * 8), 0x13));
        for (int r = 0; r < 15; r++) {
            riscv_emit_u32(c, rv64_S(RV64_SP, caller_regs[r], 3, (int16_t)(r * 8), 0x23));
        }
        if (c->lowering.is_frameless) return;
    }

    if (c->lowering.frame_align > 16) {
        /* C11 _Alignas(N) realign mode: save the ra/s0 pair (16 bytes),
         * point s0 at the pre-realign base, realign SP to N, then allocate
         * the N-rounded frame below SP'. `andi`'s 12-bit immediate caps N
         * at 4096 (checked in lowering/core.c). Slots are [SP' - k] via
         * frame_delta = frame; the epilogue is the plain FP-mode leave
         * (sp restored from the s0 value). */
        int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;  /* sw (32-bit) vs sd (64-bit) */
        size_t frame = (size_t)c->lowering.frame_delta;
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)-header, 0x13));
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, f3, 8, 0x23));          /* sd/w ra, 8(sp) */
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_S0, f3, 0, 0x23));          /* sd/w s0, 0(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 0, 0, 0x13));           /* mv s0, sp */
        int mask = (~((int32_t)c->lowering.frame_align - 1)) & 0xFFF;      /* ~(N-1) */
        if (mask != 0) {
            riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 7, mask, 0x13));   /* andi sp, sp, mask */
        } else {
            /* N == 4096: ~(N-1) needs bits above the 12-bit andi immediate
             * (andi sp,sp,0 would zero SP). Use a register mask instead. */
            riscv64_emit_mov_imm(c, RV64_T0, (int64_t)~((int64_t)c->lowering.frame_align - 1)); /* li t0, ~(N-1) */
            riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 7, 0));      /* and sp, sp, t0 (f7=0) */
        }
        if (frame <= 2047) {
            riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-(int32_t)frame), 0x13));  /* addi sp, sp, -frame */
        } else {
            riscv64_emit_mov_imm(c, RV64_T0, (int64_t)frame);              /* li t0, frame */
            riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 0, 0x20));  /* sub sp, sp, t0 (f7=0x20) */
        }
        return;
    }

    size_t aligned = (stack_size + 15) & ~(size_t)15;
    size_t total = aligned + (size_t)header;

    if (c->lowering.omit_frame_pointer) {
        /* Option 4: no frame pointer (s0). The decision in lowering/core.c
         * guarantees total <= 2047 so a single addi suffices. The 8 bytes
         * that would hold s0 are left unused, keeping slot geometry
         * identical to the FP layout (delta = aligned). */
        int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;  /* sw (32-bit) vs sd (64-bit) */
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-(int32_t)total), 0x13));
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, f3, (int16_t)(aligned + 8), 0x23));  /* s ra, aligned+8(sp) */
        return;
    }

    int big = (total > 2047);
    if (big) {
        riscv64_emit_mov_imm(c, RV64_T0, (int64_t)total);  /* li t0, total */
        riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 0, 0x20));  /* sub sp, sp, t0 (f7=0x20) */
        if (aligned > 2047) {
            riscv64_emit_mov_imm(c, 6 /* t1 */, (int64_t)aligned);
            riscv_emit_u32(c, rv64_R(6 /* t1 */, RV64_SP, 6 /* t1 */, 0, 0));  /* add t1, sp, t1 */
        } else {
            riscv_emit_u32(c, rv64_I(6 /* t1 */, RV64_SP, 0, (int16_t)aligned, 0x13));
        }
        riscv_emit_u32(c, rv64_S(6 /* t1 */, RV64_RA, 3, 8, 0x23));    /* sd ra, 8(t1) */
        riscv_emit_u32(c, rv64_S(6 /* t1 */, RV64_S0, 3, 0, 0x23));    /* sd s0, 0(t1) */
        riscv_emit_u32(c, rv64_R(RV64_S0, 6 /* t1 */, 0, 0, 0));       /* add s0, t1, zero */
    } else {
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-(int32_t)total), 0x13));
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, 3, (int16_t)(aligned + 8), 0x23));  /* sd ra, aligned+8(sp) */
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_S0, 3, (int16_t)aligned, 0x23));        /* sd s0, aligned(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 0, (int16_t)aligned, 0x13));        /* addi s0, sp, aligned */
    }
}

static void riscv64_emit_epilogue(ZeroCCCompiler *c) {
    riscv64_emit_leave(c);
    riscv64_emit_ret(c);
}

static void riscv64_emit_leave(ZeroCCCompiler *c) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (!c->lowering.is_frameless) {
        if (c->lowering.omit_frame_pointer && c->lowering.frame_align <= 16) {
            /* Option 4: no s0. aligned = frame_delta (decision in
             * lowering/core.c guarantees aligned+16 <= 2047). */
            int aligned = (int)c->lowering.frame_delta;
            int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;  /* lw (32-bit) vs ld (64-bit) */
            riscv_emit_u32(c, rv64_I(RV64_RA, RV64_SP, f3, (int16_t)(aligned + 8), 0x03));  /* l ra, aligned+8(sp) */
            riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(aligned + 16), 0x13));  /* addi sp, sp, aligned+16 */
            if (is_isr) goto restore_isr;
            return;
        }
        /* s0 still anchors the register pair after stack realignment. */
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_S0, 0, 0, 0x13));  /* addi sp, s0, 0 */
        riscv_emit_u32(c, rv64_I(RV64_RA, RV64_SP, 3, 8, 0x03));  /* ld ra, 8(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 3, 0, 0x03));  /* ld s0, 0(sp) */
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, zc_target_caller_arg_offset(c), 0x13));
    }
restore_isr:
    if (is_isr) {
        static const int caller_regs[15] = {5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        for (int r = 0; r < 15; r++) {
            riscv_emit_u32(c, rv64_I(caller_regs[r], RV64_SP, 3, (int16_t)(r * 8), 0x03));
        }
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(16 * 8), 0x13));
    }
}

/* RISC-V register info */
static ISARegInfo riscv_regs = {
    .int_regs = {
        "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
        "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
        "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
        "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6",
    },
    .fp_regs = {
        "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7",
        "fs0", "fs1", "fa0", "fa1", "fa2", "fa3", "fa4", "fa5",
        "fa6", "fa7", "fs2", "fs3", "fs4", "fs5", "fs6", "fs7",
        "fs8", "fs9", "fs10", "fs11", "ft8", "ft9", "ft10", "ft11",
    },
    .int_arg_regs = {"a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"},
    .fp_arg_regs = {"fa0", "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7"},
    .int_ret_reg = "a0",
    .fp_ret_reg = "fa0",
    .num_int_regs = 32,
    .num_fp_regs = 32,
    .vec_regs = {"v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"},
    .num_vec_regs = 32,
};

/* RISC-V calling convention (LP64D for 64-bit, ILP32D for 32-bit) */
/* Register numbers: 0=zero 1=ra 2=sp 3=gp 4=tp 5=t0 6=t1 7=t2 8=s0 9=s1 10=a0... */
static const int riscv64_int_arg_regs[] = {10, 11, 12, 13, 14, 15, 16, 17};  /* a0-a7 */
static const int riscv64_fp_arg_regs[] = {10, 11, 12, 13, 14, 15, 16, 17};  /* fa0-fa7 */
static const int riscv64_callee_saved_gpr[] = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};  /* s0-s11 */

static const ISACallingConvention riscv64_conv = {
    .int_arg_regs = riscv64_int_arg_regs,
    .int_arg_reg_count = 8,
    .fp_arg_regs = riscv64_fp_arg_regs,
    .fp_arg_reg_count = 8,
    .callee_saved_gpr = riscv64_callee_saved_gpr,
    .callee_saved_gpr_count = 12,
    .callee_save_slot_offsets = (const int32_t[]){8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96},
};

/* RISC-V 32-bit conv table + backend instance moved to riscv32.c (Sprint 114). */

/* Assembly emission functions for text output - defined in riscv_asm.c */
/* static void riscv64_emit_prologue_asm(ZeroCCCompiler *c, size_t stack_size) { ... } */
/* static void riscv64_emit_epilogue_asm(ZeroCCCompiler *c) { ... } */
/* static const char *riscv64_get_hw_reg_name(int phys_reg) { ... } */

static size_t riscv64_get_code_offset(ZeroCCCompiler *c) {
    return me_get_offset(c);
}

static void riscv64_emit_mov_imm_32(ZeroCCCompiler *c, int dst_reg, int32_t imm) {
    if (imm >= -2048 && imm <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), 0, 0, (int16_t)imm, 0x13));  /* addi dst, zero, imm */
    } else {
        /* lui + addi: rounded high 20 bits, remainder as 12-bit two's complement.
         * LUI sign-extends bit 31, so this yields the correct 64-bit value. */
        uint32_t u = (uint32_t)imm;
        uint32_t hi = (u + 0x800u) >> 12;
        int64_t lo64 = (int64_t)imm - (int64_t)(hi << 12);  /* -2048..2047 */
        if (hi) {
            riscv_emit_u32(c, rv64_LUI(RV_REG(dst_reg), hi));      /* lui dst, hi */
        }
        if (lo64) {
            /* RV64: use ADDIW (opcode 0x1B) after LUI so the sum is re-sign-
             * extended from bit 31. Plain ADDI is wrong for hi == 0x80000
             * (imm 0x7FFFF800..0x7FFFFFFF): LUI yields 0xFFFFFFFF80000000 and
             * the positive remainder never carries back, leaving garbage in
             * bits 32-63 (e.g. INT_MAX -> 0xFFFFFFFF7FFFFFFF; Sprint 164).
             * RV32 has no ADDIW and needs none (XLEN == 32). */
            uint32_t opc = (hi && c->tgt.isa == ISA_RISCV64) ? 0x1B : 0x13;
            riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), hi ? RV_REG(dst_reg) : 0, 0, (int16_t)lo64, opc));
        }
    }
}

void riscv64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm) {
    if (c->tgt.isa == ISA_RISCV32 || (imm >= -2147483648LL && imm <= 2147483647LL)) {
        riscv64_emit_mov_imm_32(c, dst_reg, (int32_t)imm);
        return;
    }
    uint64_t u64 = (uint64_t)imm;
    uint32_t hi32 = (uint32_t)(u64 >> 32);
    uint32_t lo32 = (uint32_t)u64;

    riscv64_emit_mov_imm_32(c, dst_reg, (int32_t)hi32);
    /* slli dst, dst, 32 */
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(dst_reg), 1, 32, 0x13));

    if (lo32 != 0) {
        int scratch = (dst_reg != RV64_T5) ? RV64_T5 : ((dst_reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm_32(c, scratch, (int32_t)lo32);
        /* zext 32-bit scratch: slli scratch, 32; srli scratch, 32 */
        riscv_emit_u32(c, rv64_I(RV_REG(scratch), RV_REG(scratch), 1, 32, 0x13));
        riscv_emit_u32(c, rv64_I(RV_REG(scratch), RV_REG(scratch), 5, 32, 0x13));
        /* or dst, dst, scratch */
        riscv_emit_u32(c, rv64_R(RV_REG(dst_reg), RV_REG(dst_reg), RV_REG(scratch), 6, 0));
    }
}

void riscv64_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0, 0));
}

void riscv64_emit_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0, 0x20));
}

void riscv64_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0, 1));
}

static void riscv64_emit_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* div/divu dst, src1, src2: opcode 0x33, funct3=4 (div) or 5 (divu), funct7=1 */
    int f3 = c->lowering.div_is_unsigned ? 5 : 4;
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), f3, 1));
}

void riscv64_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 7, 0));
}

void riscv64_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 6, 0));
}

void riscv64_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 4, 0));
}

static void riscv64_emit_shl(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* sll dst, src1, src2 (register shift amount) */
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 1, 0));
}

/* RISC-V has no flags register: the operand registers of the last
 * OP_CMP/OP_CMP_ZERO are recorded in c->lowering.cmp_src1/2 (by the MC
 * dispatch, together with cmp_is_fp); their live ranges are extended to
 * the flag consumer by live_range_compute(), so re-materializing the
 * predicate from them here is safe. */

/* ---- Sprint 538 (S-D part 2): immediate-form ALU (no CMP: RISC-V
 * compares record register operands for cond_set/jcond, so a folded
 * compare immediate would need re-materialization anyway). ---- */
static bool riscv_alu_imm_encodable(ZeroCCCompiler *c, uint16_t op, int64_t imm) {
    switch (op) {
    case OP_ADD: case OP_AND: case OP_OR: case OP_XOR:
        return imm >= -2048 && imm <= 2047;
    case OP_SUB:
        return imm >= -2047 && imm <= 2048;
    case OP_SHL: case OP_SHR: case OP_SAR:
        return imm >= 0 && imm <= (c->tgt.isa == ISA_RISCV32 ? 31 : 63);
    default:
        return false;
    }
}

static void riscv64_emit_alu_imm(ZeroCCCompiler *c, uint16_t op, int dst,
                                 int src1, int64_t imm) {
    int f3;
    int64_t v = imm;
    switch (op) {
    case OP_ADD: f3 = 0; break;
    case OP_SUB: f3 = 0; v = -imm; break;   /* addi dst, src1, -imm */
    case OP_AND: f3 = 7; break;
    case OP_OR:  f3 = 6; break;
    case OP_XOR: f3 = 4; break;
    case OP_SHL: f3 = 1; break;             /* slli */
    case OP_SHR: f3 = 5; break;             /* srli */
    case OP_SAR: f3 = 5; v = imm | 0x400; break;  /* srai */
    default: return;
    }
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src1), f3, (int16_t)v, 0x13));
}

static void riscv64_emit_cmp(ZeroCCCompiler *c, int src1, int src2) {
    (void)src1; (void)src2;  /* state recorded by the MC dispatch */
    c->lowering.cmp_is_64 = 0;
}

/* Sprint 170 (rv32 i64): materialize a 64-bit comparison predicate from
 * the recorded OP_CMP64 operand pairs (cond = CC codes 0..5 signed / 6..9
 * unsigned). The hi halves are compared per signedness, the lo halves
 * tie-break unsigned; all 32-bit on rv32. Scratch: t0/t2/t5 (reserved -
 * operand pairs live in value-pool or spill-scratch registers, never
 * these). Every sequence reads the operands before writing dst. */
static void riscv64_emit_64_pred(ZeroCCCompiler *c, int dst, int cond) {
    int alo = c->lowering.cmp64_s1_lo, ahi = c->lowering.cmp64_s1_hi;
    int blo = c->lowering.cmp64_s2_lo, bhi = c->lowering.cmp64_s2_hi;
    int t0 = RV64_T0, t2 = 7, t5 = RV64_T5;
    if (cond == 4) {  /* EQ: (ahi == bhi) & (alo == blo) */
        riscv64_emit_sub(c, t0, ahi, bhi);
        riscv_emit_u32(c, rv64_I(RV_REG(t0), RV_REG(t0), 3, 1, 0x13));   /* sltiu t0, t0, 1 */
        riscv64_emit_sub(c, t2, alo, blo);
        riscv_emit_u32(c, rv64_I(RV_REG(t2), RV_REG(t2), 3, 1, 0x13));   /* sltiu t2, t2, 1 */
        riscv64_emit_and(c, dst, t0, t2);
        return;
    }
    if (cond == 5) {  /* NE: (ahi != bhi) | (alo != blo) */
        riscv64_emit_sub(c, t0, ahi, bhi);
        riscv_emit_u32(c, rv64_I(RV_REG(t0), RV_REG(t0), 3, 1, 0x13));
        riscv_emit_u32(c, rv64_I(RV_REG(t0), RV_REG(t0), 4, 1, 0x13));   /* xori t0, t0, 1 */
        riscv64_emit_sub(c, t2, alo, blo);
        riscv_emit_u32(c, rv64_I(RV_REG(t2), RV_REG(t2), 3, 1, 0x13));
        riscv_emit_u32(c, rv64_I(RV_REG(t2), RV_REG(t2), 4, 1, 0x13));   /* xori t2, t2, 1 */
        riscv64_emit_or(c, dst, t0, t2);
        return;
    }
    /* LT/LE/GT/GE (signed or unsigned): (hi1 op hi2) | (hi1 == hi2 & lo pred) */
    int hi_f3 = (cond >= 6) ? 3 : 2;                    /* sltu vs slt */
    int hi1 = (cond == 2 || cond == 3 || cond == 8 || cond == 9) ? bhi : ahi;
    int hi2 = (cond == 2 || cond == 3 || cond == 8 || cond == 9) ? ahi : bhi;
    int lo1, lo2; int lo_neg = 0;
    switch (cond) {
        case 0: case 6:  lo1 = alo; lo2 = blo; break;             /* alo <u blo */
        case 1: case 7:  lo1 = blo; lo2 = alo; lo_neg = 1; break; /* !(blo <u alo) */
        case 2: case 8:  lo1 = blo; lo2 = alo; break;             /* alo >u blo */
        default:         lo1 = alo; lo2 = blo; lo_neg = 1; break; /* !(alo <u blo) */
    }
    riscv_emit_u32(c, rv64_R(RV_REG(t0), RV_REG(hi1), RV_REG(hi2), hi_f3, 0));
    riscv64_emit_sub(c, t5, hi1, hi2);
    riscv_emit_u32(c, rv64_I(RV_REG(t5), RV_REG(t5), 3, 1, 0x13)); /* sltiu t5, t5, 1 (hi eq) */
    riscv_emit_u32(c, rv64_R(RV_REG(t2), RV_REG(lo1), RV_REG(lo2), 3, 0)); /* sltu t2, lo1, lo2 */
    if (lo_neg) riscv_emit_u32(c, rv64_I(RV_REG(t2), RV_REG(t2), 4, 1, 0x13)); /* xori t2, t2, 1 */
    riscv64_emit_and(c, t2, t2, t5);
    riscv64_emit_or(c, dst, t0, t2);
}

/* Sprint 170 (rv32 i64): 64-bit branch on the recorded OP_CMP64 operands -
 * materialize the predicate into t0, then the standard inverted-skip + JAL
 * trampoline (same shape as the FP path). */
static size_t riscv64_emit_jcond64(ZeroCCCompiler *c, int cond) {
    riscv64_emit_64_pred(c, RV64_T0, cond);
    riscv_emit_u32(c, rv64_B(RV64_T0, 0, 0, 8));  /* beq t0, zero, +8 (inverted) */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));              /* jal zero, 0 */
    return patch_pos;
}

static void riscv64_emit_neg(ZeroCCCompiler *c, int dst, int src) {
    /* sub dst, zero, src */
    riscv_emit_u32(c, rv64_R(RV_REG(dst), 0, RV_REG(src), 0, 0x20));
}

/* In-place width extension (dst and src are the same physical register in
 * the width-fixup path; the general form handles distinct registers too).
 * sext:  slli rd, rs, N; srai rd, rd, N     (N = 56/48/32 for 8/16/32-bit)
 * zext8: andi rd, rs, 0xff
 * zext16/32: slli rd, rs, N; srli rd, rd, N */
static void riscv64_emit_extend(ZeroCCCompiler *c, int dst, int src, int width, int sign) {
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark" per the Instr.width
         * encoding; 8+ = zero-extend flag): at most a move is needed
         * (they previously fell through to the 32-bit path and truncated
         * the value). */
        if (dst != src) riscv64_emit_mov_reg(c, dst, src);
        return;
    }
    if (c->tgt.isa == ISA_RISCV32) {
        if (sign) {
            int shamt = (width == 1) ? 24 : (width == 2) ? 16 : 0;
            if (shamt > 0) {
                riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 1, shamt, 0x13));          /* slli (f3=1) */
                riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 5, shamt, 0x13) | (1u << 30)); /* srai (f3=5, bit 30) */
            } else if (dst != src) {
                riscv64_emit_mov_reg(c, dst, src);
            }
        } else if (width == 1) {
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 7, 0xFF, 0x13));           /* andi rd, rs, 0xff */
        } else if (width == 2) {
            int shamt = 16;
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 1, shamt, 0x13));          /* slli (f3=1) */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 5, shamt, 0x13));          /* srli (f3=5) */
        } else if (dst != src) {
            riscv64_emit_mov_reg(c, dst, src);
        }
        return;
    }
    if (sign) {
        int shamt = (width == 1) ? 56 : (width == 2) ? 48 : 32;
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 1, shamt, 0x13));          /* slli (f3=1) */
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 5, shamt, 0x13) | (1u << 30)); /* srai (f3=5, bit 30) */
    } else if (width == 1) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 7, 0xFF, 0x13));           /* andi rd, rs, 0xff */
    } else {
        int shamt = (width == 2) ? 48 : 32;
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 1, shamt, 0x13));          /* slli (f3=1) */
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 5, shamt, 0x13));          /* srli (f3=5) */
    }
}

void riscv64_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* ld dst, offset(base) for RV64 (f3=3), lw for RV32 (f3=2) */
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(base_reg), f3, (int16_t)offset, 0x03));
    } else {
        int scratch = (base_reg != RV64_T5 && dst_reg != RV64_T5) ? RV64_T5 :
                      ((base_reg != RV64_T0 && dst_reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base_reg), scratch, 0, 0));
        riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), scratch, f3, 0, 0x03));
    }
}

void riscv64_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    /* sd src, offset(base) for RV64 (f3=3), sw for RV32 (f3=2) */
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_S(RV_REG(base_reg), RV_REG(src_reg), f3, (int16_t)offset, 0x23));
    } else {
        int scratch = (base_reg != RV64_T5 && src_reg != RV64_T5) ? RV64_T5 :
                      ((base_reg != RV64_T0 && src_reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base_reg), scratch, 0, 0));
        riscv_emit_u32(c, rv64_S(scratch, RV_REG(src_reg), f3, 0, 0x23));
    }
}

static size_t riscv64_emit_jmp(ZeroCCCompiler *c, const char *label) {
    (void)label;
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));  /* jal zero, 0 - patched later */
    return patch_pos;
}

/* OP_JE/JNE lower to `test src,src` + je/jne: emit_test records the value
 * register (below); the branch is on that register against zero.
 * To support arbitrary target distances up to +/-1MB (exceeding B-type's
 * +/-4KB limit), every conditional branch is emitted as an inverted
 * B-type branch that skips (+8) a 20-bit JAL trampoline. */
static size_t riscv64_emit_jeq(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 4);  /* EQ (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src1, 0, 1, 8));  /* bne val, zero, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));                           /* jal zero, 0 */
    return patch_pos;
}

static size_t riscv64_emit_jne(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 5);  /* NE (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src1, 0, 0, 8));  /* beq val, zero, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));                           /* jal zero, 0 */
    return patch_pos;
}

/* JL/JLE/JG/JGE follow an OP_CMP: inverted B-type skip (+8) + JAL trampoline */
static size_t riscv64_emit_jlt(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 0);  /* LT (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src1, c->lowering.cmp_src2, 5, 8));  /* bge a, b, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));
    return patch_pos;
}

static size_t riscv64_emit_jle(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 1);  /* LE (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src2, c->lowering.cmp_src1, 4, 8));  /* blt b, a, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));
    return patch_pos;
}

static size_t riscv64_emit_jgt(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 2);  /* GT (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src2, c->lowering.cmp_src1, 5, 8));  /* bge b, a, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));
    return patch_pos;
}

static size_t riscv64_emit_jge(ZeroCCCompiler *c, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, 3);  /* GE (Sprint 170) */
    riscv_emit_u32(c, rv64_B(c->lowering.cmp_src1, c->lowering.cmp_src2, 4, 8));  /* blt a, b, +8 */
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));
    return patch_pos;
}

void riscv64_emit_call(ZeroCCCompiler *c, const char *func_name) {
    /* Internal non-nested calls patch jal directly; deferred nested/external
     * calls emit R_RISCV_JAL, or auipc+jalr + R_RISCV_CALL_PLT under PIC. */
    ZeroCCFunction *fn = func_name ? zero_cc_find_function_by_symbol(c, func_name) : NULL;
    size_t pos = me_get_offset(c);
    bool rv_plt_call = c->opts.pic_mode && func_name && !zc_symbol_uses_pcrel_pic(c, func_name);
    if (!rv_plt_call && fn && !fn->is_prototype && !fn->is_nested && (!fn->lto_defer || fn->lto_lowered) &&
        !(fn->is_clone && !fn->lto_lowered)) {
        riscv_emit_u32(c, rv64_J(1 /* ra */, (int32_t)(fn->text_offset - pos)));
    } else {
        if (rv_plt_call) { riscv_emit_u32(c, 0x00000097u); riscv_emit_u32(c, 0x000080E7u); }
        else riscv_emit_u32(c, rv64_J(1 /* ra */, 0));
        if (func_name && c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            memset(r, 0, sizeof(*r));
            r->text_patch_offset = pos;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
            r->is_call = true;
            r->addr_mat_kind = rv_plt_call ? (uint8_t)ZC_ADDR_PLT32 : 0;
        } else if (func_name) {
            zero_cc_reloc_overflow_note(c);
        }
    }
    zc_rv32_softfp_after_call(c);
}
static void riscv_emit_stack_guard_init(ZeroCCCompiler *c, int32_t slot_off) {
    /* auipc t5, 0; addi t5, t5, 0 */
    uint32_t auipc = (uint32_t)(((uint32_t)RV64_T5 << 7) | 0x17u);
    uint32_t addi  = (uint32_t)(((uint32_t)RV64_T5 << 15) | ((uint32_t)RV64_T5 << 7) | 0x13u);
    riscv_emit_u32(c, auipc);
    riscv_emit_u32(c, addi);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__stack_chk_guard");
        r->is_call = false;
    }
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(RV64_T5), f3, 0, 0x03)); /* ld/lw t5, 0(t5) */
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    riscv64_emit_store(c, RV64_T5, base_reg, disp);
    riscv_emit_u32(c, 0x00000F13); /* li/mv t5, zero */
}

static void riscv_emit_stack_guard_check(ZeroCCCompiler *c, int32_t slot_off) {
    int base_reg = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot_off);
    riscv64_emit_load(c, RV64_T5, base_reg, disp);
    /* auipc t6, 0; addi t6, t6, 0 */
    uint32_t auipc = (uint32_t)(((uint32_t)RV64_T6 << 7) | 0x17u);
    uint32_t addi  = (uint32_t)(((uint32_t)RV64_T6 << 15) | ((uint32_t)RV64_T6 << 7) | 0x13u);
    riscv_emit_u32(c, auipc);
    riscv_emit_u32(c, addi);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__stack_chk_guard");
        r->is_call = false;
    }
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T6), RV_REG(RV64_T6), f3, 0, 0x03)); /* ld/lw t6, 0(t6) */
    riscv_emit_u32(c, 0x01ff0463); /* beq t5, t6, +8 */
    riscv64_emit_call(c, "__stack_chk_fail");
}

void riscv64_emit_ret(ZeroCCCompiler *c) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    if (cur_fn && cur_fn->is_interrupt) {
        if (cur_fn->interrupt_mode == 2) {
            riscv_emit_u32(c, 0x00200073); /* uret */
        } else if (cur_fn->interrupt_mode == 3) {
            riscv_emit_u32(c, 0x10200073); /* sret */
        } else {
            riscv_emit_u32(c, 0x30200073); /* mret */
        }
        return;
    }
    /* jalr zero, 0(ra) */
    riscv_emit_u32(c, 0x00008067);
}


/* sar dst_reg, src1, src2 (arithmetic shift right: dst = src1 >> src2) */
static void riscv64_emit_sar(ZeroCCCompiler *c, int dst_reg, int src1, int src2) {
    riscv_emit_u32(c, rv64_R(RV_REG(dst_reg), RV_REG(src1), RV_REG(src2), 5, 0x20));  /* sra */
}

/* call [reg] - call through register */
static void riscv64_emit_call_reg(ZeroCCCompiler *c, int reg) {
    riscv_emit_u32(c, (uint32_t)(((uint32_t)(reg & 0x1F) << 15) | (1u << 7) | 0x67u));  /* jalr ra, 0(reg) */
    zc_rv32_softfp_after_call(c);
}

/* jmp [reg] - indirect jump through register */
static void riscv64_emit_jmp_reg(ZeroCCCompiler *c, int reg) {
    /* jalr zero, 0(reg) */
    riscv_emit_u32(c, (uint32_t)(((uint32_t)(reg & 0x1F) << 15) | 0x67u));
}

/* auipc + addi pair - load label address PC-relative */
static size_t riscv64_emit_lea_label(ZeroCCCompiler *c, int dst_reg) {
    size_t patch_pos = me_get_offset(c);
    int r = dst_reg & 0x1F;
    uint32_t auipc = (uint32_t)(((uint32_t)r << 7) | 0x17u);
    uint32_t addi  = (uint32_t)(((uint32_t)r << 15) | ((uint32_t)r << 7) | 0x13u);
    riscv_emit_u32(c, auipc);
    riscv_emit_u32(c, addi);
    return patch_pos;
}

/* stack_align - ensure 16-byte stack alignment (frames are 16-byte aligned) */
static void riscv64_emit_stack_align(ZeroCCCompiler *c, uint8_t alignment) {
    (void)c;
    (void)alignment;
}

/* add_imm dst_reg, imm (add immediate) */
static void riscv64_emit_add_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(dst_reg), 0, imm, 0x13));
}

/* sub_imm dst_reg, imm (subtract immediate) */
static void riscv64_emit_sub_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(dst_reg), 0, (int16_t)(-imm), 0x13));
}

/* inc dst_reg (increment) */
static void riscv64_emit_inc(ZeroCCCompiler *c, int dst_reg) {
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(dst_reg), 0, 1, 0x13));
}

/* dec dst_reg (decrement) */
static void riscv64_emit_dec(ZeroCCCompiler *c, int dst_reg) {
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(dst_reg), 0, -1, 0x13));
}


static void riscv_resolve_labels(ZeroCCCompiler *c) {
    (void)c;
}

static void riscv64_emit_const(ZeroCCCompiler *c, int64_t value) {
    riscv64_emit_mov_imm(c, 10, value);  /* a0 */
}

static void riscv64_emit_stack_adjust(ZeroCCCompiler *c, int32_t delta) {
    if (delta == 0) return;
    /* addi sp, sp, delta (12-bit range; call-stack deltas are small) */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)delta, 0x13));
}

static void riscv64_emit_push_reg(ZeroCCCompiler *c, int reg) {
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -8, 0x13));  /* addi sp, sp, -8 */
    riscv_emit_u32(c, rv64_S(RV64_SP, RV_REG(reg), 3, 0, 0x23));  /* sd reg, 0(sp) */
}

static void riscv64_emit_pop_reg(ZeroCCCompiler *c, int reg) {
    riscv_emit_u32(c, rv64_I(RV_REG(reg), RV64_SP, 3, 0, 0x03));  /* ld reg, 0(sp) */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, 8, 0x13));      /* addi sp, sp, 8 */
}

static void riscv64_emit_label(ZeroCCCompiler *c, const char *name) {
    (void)c; (void)name;
}

static size_t riscv64_patch_jmp(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset) {
    if (patch_offset + 4 > c->out.text_section.length) return patch_offset;
    uint32_t *insn = (uint32_t *)((uint8_t *)c->out.text_section.data + patch_offset);
    int32_t rel = (int32_t)(target_offset - patch_offset);
    uint32_t cur = *insn;
    uint32_t op = cur & 0x7Fu;
    if (op == 0x6Fu) {
        /* J-type (jal): imm[20|10:1|11|19:12] */
        uint32_t u = (uint32_t)rel & 0x1FFFFFu;
        uint32_t imm = ((u & 0x100000u) << 11) | ((u & 0x7FEu) << 20) |
                       ((u & 0x800u) << 9) | (u & 0xFF000u);
        *insn = (cur & 0xFFFu) | imm;  /* keep rd + opcode */
    } else if (op == 0x63u) {
        /* B-type (branch): imm[12|10:5] rs2 rs1 funct3 imm[4:1|11] */
        uint32_t u = (uint32_t)rel & 0x1FFFu;
        uint32_t keep = 0x7Fu | (7u << 12) | (0x1Fu << 15) | (0x1Fu << 20);
        uint32_t imm = ((u & 0x1000u) << 19) | ((u & 0x7E0u) << 20) |
                       ((u & 0x1Eu) << 7) | ((u & 0x800u) >> 4);
        *insn = (cur & keep) | imm;
    } else if (op == 0x17u) {
        /* AUIPC + ADDI pair: 32-bit PC-relative load */
        int32_t hi20 = (rel + 0x800) >> 12;
        int32_t lo12 = rel - (hi20 << 12);
        *insn = (cur & 0xFFFu) | ((uint32_t)hi20 << 12);
        if (patch_offset + 8 <= c->out.text_section.length) {
            uint32_t *addi_insn = insn + 1;
            *addi_insn = (*addi_insn & 0xFFFFF) | ((uint32_t)(lo12 & 0xFFF) << 20);
        }
    }
    return patch_offset;
}



static void riscv64_emit_test(ZeroCCCompiler *c, int src1, int src2) {
    /* No-op on RISC-V: record the value register so emit_jeq/jne can
     * branch on it against zero (mirrors x86 `test src,src; je/jne`). */
    (void)src2;
    c->lowering.cmp_src1 = src1;
    c->lowering.cmp_is_64 = 0;  /* a direct test is a 32-bit zero test */
}

static void riscv64_emit_cqo(ZeroCCCompiler *c) {
    (void)c;
}

static void riscv64_emit_idiv(ZeroCCCompiler *c, int src) {
    /* div a0, a0, src: opcode 0x33, funct3=4, funct7=1 */
    riscv_emit_u32(c, rv64_R(10, 10, RV_REG(src), 4, 1));
}

static void riscv64_emit_lea(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    /* addi dst, base, offset */
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 0, (int16_t)offset, 0x13));
    } else {
        int scratch = (base != RV64_T5 && dst != RV64_T5) ? RV64_T5 :
                      ((base != RV64_T0 && dst != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(base), RV_REG(scratch), 0, 0));
    }
}

static void riscv64_emit_mod(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* rem/remu dst, src1, src2: opcode 0x33, funct3=6 (rem) or 7 (remu), funct7=1 */
    int f3 = c->lowering.div_is_unsigned ? 7 : 6;
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), f3, 1));
}

/* Core emission functions */

/* mov_reg dst, src - register-to-register move */
void riscv64_emit_mov_reg(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    /* addi dst, src, 0 */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 0, 0, 0x13));
}

/* not dst, src - bitwise NOT */
static void riscv64_emit_not(ZeroCCCompiler *c, int dst, int src) {
    /* xori dst, src, -1 (copy src first when distinct) */
    if (dst != src) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 0, 0, 0x13));
    }
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 4, -1, 0x13));  /* xori dst, dst, -1 */
}

/* shr dst, src, shift - logical shift right (register shift amount) */
static void riscv64_emit_shr(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* srl dst, src1, src2 */
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 5, 0));
}

/* Memory operations */

/* deref dst, [src] - pointer dereference (64-bit load on RV64, 32-bit on RV32) */
static void riscv64_emit_deref(ZeroCCCompiler *c, int dst, int src) {
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), f3, 0, 0x03));
}

/* load_32 dst, [base] - 32-bit load from the address in base (offset 0). */
static void riscv64_emit_load_32(ZeroCCCompiler *c, int dst, int base) {
    /* lw dst, 0(base) */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 2, 0, 0x03));
}

/* load_16 dst, [base] - 16-bit load from the address in base (offset 0). */
static void riscv64_emit_load_16(ZeroCCCompiler *c, int dst, int base) {
    /* lhu dst, 0(base): OP_LOAD_16 zero-extends. */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 5, 0, 0x03));
}

/* load_byte dst, [base] - 8-bit load from the address in base (offset 0). */
static void riscv64_emit_load_byte(ZeroCCCompiler *c, int dst, int base) {
    /* lbu dst, 0(base): OP_LOAD_BYTE zero-extends. */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 4, 0, 0x03));
}

/* store_64 src, [base] - 64-bit store on RV64, 32-bit word store on RV32 (offset 0). */
static void riscv64_emit_store_64(ZeroCCCompiler *c, int src, int base) {
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;
    riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(src), f3, 0, 0x23));
}

/* store_32 src, [base] - 32-bit store to the address in base (offset 0). */
static void riscv64_emit_store_32(ZeroCCCompiler *c, int src, int base) {
    /* sw src, 0(base) */
    riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(src), 2, 0, 0x23));
}

/* store_16 src, [base] - 16-bit store to the address in base (offset 0). */
static void riscv64_emit_store_16(ZeroCCCompiler *c, int src, int base) {
    /* sh src, 0(base) */
    riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(src), 1, 0, 0x23));
}

/* store_byte src, [base] - 8-bit store to the address in base (offset 0). */
static void riscv64_emit_store_byte(ZeroCCCompiler *c, int src, int base) {
    /* sb src, 0(base) */
    riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(src), 0, 0, 0x23));
}

/* lea_rip dst, rodata_offset - address of a .rodata string. RISC-V has no
 * RIP-relative mode: emit auipc dst, 0; addi dst, dst, 0 and attach a
 * string relocation to the addi (the ELF writer pairs it with an
 * R_RISCV_PCREL_HI20 on the auipc). */
static void riscv64_emit_lea_rip(ZeroCCCompiler *c, int dst, size_t rodata_offset) {
    riscv_emit_u32(c, rv64_AUIPC(RV_REG(dst), 0));
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 0, 0, 0x13));
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst;
        c->out.str_reloc_count++;
    }
}

/* Comparisons */

/* cond_set dst, cond - set dst to 1 or 0 based on condition code
 * IR condition codes: CC_LT=0, CC_LE=1, CC_GT=2, CC_GE=3, CC_EQ=4, CC_NE=5
 *
 * For RISC-V, we use SLT with the operands from the previous CMP instruction.
 * The CMP instruction stores the operands in c->lowering.cmp_src1/2.
 *
 * Condition code mapping:
 * - CC_LT: slt dst, src1, src2 (dst = src1 < src2)
 * - CC_LE: slt dst, src2, src1; xnor dst, dst, zero (dst = !(src2 < src1) = src1 <= src2)
 * - CC_GT: slt dst, src2, src1; xnor dst, dst, zero (dst = !(src2 < src1) = src1 > src2)
 * - CC_GE: slt dst, src1, src2; xnor dst, dst, zero (dst = !(src1 < src2) = src1 >= src2)
 * - CC_EQ: seqz dst, src1; seqz dst, dst (src1 == 0)
 * - CC_NE: snez dst, src1; snez dst, dst (src1 != 0)
 */
/* Comparisons (flag materialization).
 *
 * RISC-V has no flags register. The MC dispatch records the operands of
 * the last OP_CMP/OP_CMP_ZERO in c->lowering.cmp_src1/cmp_src2 (plus the
 * FP-class flag cmp_is_fp), and live_range_compute() extends those operand
 * live ranges to the flag consumer. The consumer then re-materializes the
 * predicate straight from the operand registers - no scratch register, so
 * spill reloads or register reuse between producer and consumer cannot
 * corrupt the condition.
 *
 * IR condition codes: CC_LT=0, CC_LE=1, CC_GT=2, CC_GE=3, CC_EQ=4, CC_NE=5
 */

/* Emit the FP predicate for (fs1 OP fs2) into integer register rd. */
static void riscv64_emit_fp_pred(ZeroCCCompiler *c, int rd, int fs1, int fs2, int cond) {
    switch (cond) {
        case 0:  riscv_emit_u32(c, rv64_FP(rd, fs1, fs2, 0x51, 1)); break;  /* flt.d (rm=1) */
        case 1:  riscv_emit_u32(c, rv64_FP(rd, fs1, fs2, 0x51, 0)); break;  /* fle.d (rm=0) */
        case 2:  riscv_emit_u32(c, rv64_FP(rd, fs2, fs1, 0x51, 1)); break;  /* flt.d swapped */
        case 3:  riscv_emit_u32(c, rv64_FP(rd, fs2, fs1, 0x51, 0)); break;  /* fle.d swapped */
        case 4:  riscv_emit_u32(c, rv64_FP(rd, fs1, fs2, 0x51, 2)); break;  /* feq.d (rm=2) */
        case 12: { /* unordered: either operand is a NaN */
            int t = rd != RV64_T0 ? RV64_T0 : RV64_T1;
            riscv_emit_u32(c, rv64_FP(rd, fs1, fs1, 0x51, 2));
            riscv_emit_u32(c, rv64_FP(t, fs2, fs2, 0x51, 2));
            riscv_emit_u32(c, rv64_R(rd, rd, t, 7, 0)); riscv_emit_u32(c, rv64_I(rd, rd, 4, 1, 0x13));
            break;
        }
        default: riscv_emit_u32(c, rv64_FP(rd, fs1, fs2, 0x51, 2));         /* feq.d */
                 riscv_emit_u32(c, rv64_I(rd, rd, 4, 1, 0x13));             /* xori rd, rd, 1 */
    }
}

static void riscv64_emit_cond_set(ZeroCCCompiler *c, int dst, int cond) {
    if (c->lowering.cmp_is_64) {
        riscv64_emit_64_pred(c, dst, cond);  /* Sprint 170 (rv32 i64) */
        return;
    }
    int src1 = c->lowering.cmp_src1;
    int src2 = c->lowering.cmp_src2;
    if (c->lowering.cmp_is_fp) {
        /* FP compare results write directly into the integer destination */
        riscv64_emit_fp_pred(c, RV_REG(dst), src1, src2, cond);
        return;
    }
    switch (cond) {
        case 0: /* CC_LT: dst = src1 < src2 */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 2, 0));  /* slt */
            break;
        case 1: /* CC_LE: dst = !(src2 < src1) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src2), RV_REG(src1), 2, 0));  /* slt */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 4, 1, 0x13));           /* xori dst, dst, 1 */
            break;
        case 2: /* CC_GT: dst = src2 < src1 */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src2), RV_REG(src1), 2, 0));  /* slt */
            break;
        case 3: /* CC_GE: dst = !(src1 < src2) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 2, 0));  /* slt */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 4, 1, 0x13));           /* xori dst, dst, 1 */
            break;
        case 6: /* CC_ULT: dst = (uint)src1 < (uint)src2 */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 3, 0));  /* sltu */
            break;
        case 7: /* CC_ULE: dst = !((uint)src2 < (uint)src1) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src2), RV_REG(src1), 3, 0));  /* sltu */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 4, 1, 0x13));           /* xori dst, dst, 1 */
            break;
        case 8: /* CC_UGT: dst = (uint)src2 < (uint)src1 */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src2), RV_REG(src1), 3, 0));  /* sltu */
            break;
        case 9: /* CC_UGE: dst = !((uint)src1 < (uint)src2) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 3, 0));  /* sltu */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 4, 1, 0x13));           /* xori dst, dst, 1 */
            break;
        case 4: /* CC_EQ: dst = (src1 - src2) == 0 (sub into dst, then seqz: sltiu dst, dst, 1) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0, 0x20));  /* sub dst, src1, src2 */
            riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 3, 1, 0x13));              /* sltiu dst, dst, 1 (seqz) */
            break;
        default: /* CC_NE: dst = (src1 - src2) != 0 (sub into dst, then snez: sltu dst, zero, dst) */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0, 0x20));  /* sub dst, src1, src2 */
            riscv_emit_u32(c, rv64_R(RV_REG(dst), 0, RV_REG(dst), 3, 0));                 /* sltu dst, zero, dst (snez) */
            break;
    }
}

/* jcond: Bcc on the previous CMP's recorded operands (cmp_src1/2). */
/* jcond cond, label - conditional jump on the last CMP's operands. The
 * patch position points at the emitted branch; the FP form needs a
 * predicate materialization first, so the branch is the second insn. */
static size_t riscv64_emit_jcond(ZeroCCCompiler *c, int cond, const char *label) {
    (void)label;
    if (c->lowering.cmp_is_64) return riscv64_emit_jcond64(c, cond);  /* Sprint 170 */
    int src1 = c->lowering.cmp_src1;
    int src2 = c->lowering.cmp_src2;
    if (c->lowering.cmp_is_fp) {
        riscv64_emit_fp_pred(c, RV64_T0, src1, src2, cond);
        riscv_emit_u32(c, rv64_B(RV64_T0, 0, 0, 8));  /* beq t0, zero, +8 (inverted) */
        size_t patch_pos = me_get_offset(c);
        riscv_emit_u32(c, rv64_J(0, 0));              /* jal zero, 0 */
        return patch_pos;
    }
    switch (cond) {
        case 0:  riscv_emit_u32(c, rv64_B(src1, src2, 5, 8)); break;  /* blt -> bge a, b, +8 */
        case 1:  riscv_emit_u32(c, rv64_B(src2, src1, 4, 8)); break;  /* ble -> blt b, a, +8 */
        case 2:  riscv_emit_u32(c, rv64_B(src2, src1, 5, 8)); break;  /* bgt -> bge b, a, +8 */
        case 3:  riscv_emit_u32(c, rv64_B(src1, src2, 4, 8)); break;  /* bge -> blt a, b, +8 */
        case 4:  riscv_emit_u32(c, rv64_B(src1, src2, 1, 8)); break;  /* beq -> bne a, b, +8 */
        case 6: case 9: riscv_emit_u32(c, rv64_B(src1, src2, cond == 6 ? 7 : 6, 8)); break; /* bltu/bgeu */
        case 7: case 8: riscv_emit_u32(c, rv64_B(src2, src1, cond == 7 ? 6 : 7, 8)); break; /* bleu/bgtu */
        default: riscv_emit_u32(c, rv64_B(src1, src2, 0, 8)); break;  /* bne -> beq a, b, +8 */
    }
    size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));                  /* jal zero, 0 */
    return patch_pos;
}

/* setl/setle/setg/setge/sete/setne dst - materialize the last CMP's
 * predicate into dst (1/0). */
static void riscv64_emit_setl(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 0);
}

static void riscv64_emit_setle(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 1);
}

static void riscv64_emit_setg(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 2);
}

static void riscv64_emit_setge(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 3);
}

static void riscv64_emit_sete(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 4);
}

static void riscv64_emit_setne(ZeroCCCompiler *c, int dst) {
    riscv64_emit_cond_set(c, dst, 5);
}

/* cmp_zero src - compare to zero (state recorded by the MC dispatch,
 * with cmp_src2 = zero). */
static void riscv64_emit_cmp_zero(ZeroCCCompiler *c, int src) {
    (void)c; (void)src;
}

/* lnot dst, src - logical NOT (dst = !src) */
static void riscv64_emit_lnot(ZeroCCCompiler *c, int dst, int src) {
    /* seqz dst, src: sltiu dst, src, 1 */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(src), 3, 1, 0x13));
}

/* Control flow */

/* Function ABI */

/* param_save_int reg_idx, offset - save incoming integer parameter a0..a7 to -offset(s0) (or SP+delta) */
static void riscv64_emit_param_save_int(ZeroCCCompiler *c, int reg_idx, int slot) {
    if (reg_idx < 0 || reg_idx >= 8) return;
    int reg = 10 + reg_idx;  /* a0..a7 = x10..x17 */
    int f3 = (c->tgt.isa == ISA_RISCV32) ? 2 : 3;  /* sw (32-bit) vs sd (64-bit) */
    int32_t off = zero_cc_frame_disp(c, -slot);
    int base = zero_cc_frame_base_reg(c);
    if (off >= -2048 && off <= 2047) {
        riscv_emit_u32(c, rv64_S(base, reg, f3, (int16_t)off, 0x23));
    } else {
        int scratch = (base != RV64_T5 && reg != RV64_T5) ? RV64_T5 :
                      ((base != RV64_T0 && reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, off);
        riscv_emit_u32(c, rv64_R(scratch, base, scratch, 0, 0));
        riscv_emit_u32(c, rv64_S(scratch, reg, f3, 0, 0x23));
    }
}

/* param_save_fp reg_idx, offset - save incoming FP parameter fa0..fa7 to -offset(s0) (or SP+delta) */
static void riscv64_emit_param_save_fp(ZeroCCCompiler *c, int reg_idx, int slot, int is_single) {
    if (reg_idx < 0 || reg_idx >= 8) return;
    /* The caller packs FP arguments into conv->fp_arg_regs (f10-f17 in
     * zerocc's RISC-V table) - map the index through it, like the
     * aarch64/x86 backends do (a raw reg_idx saved f0-f7, i.e. garbage,
     * for every non-promoted FP parameter). */
    int src_reg = BE(c)->conv->fp_arg_regs[reg_idx];
    int base = zero_cc_frame_base_reg(c);
    int32_t disp = zero_cc_frame_disp(c, -slot);
    if (is_single == 5) {
        /* _Float16 parameter (FP-register ABI): move the FP register's
         * bits to scratch t0 (fmv.x.d / fmv.x.w - the binary16 pattern
         * is the low 16 either way) and store just those 2 bytes.
         * Encodings verified against GNU as: fmv.x.d t0, fa3 =
         * 0xE20682D3; fmv.x.w t1, fa2 = 0xE0060353. */
        int t0 = BE(c)->scratch_reg1;
        uint32_t fmv_base = (c->tgt.isa == ISA_RISCV32) ? 0xE0000053u : 0xE2000053u;
        riscv_emit_u32(c, fmv_base | ((RV_REG(src_reg)) << 15) | ((RV_REG(t0)) << 7));
        if (disp >= -2048 && disp <= 2047) {
            riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(t0), 1, (int16_t)disp, 0x23));  /* sh t0, disp(base) */
        } else {
            int t1 = BE(c)->scratch_reg2;
            riscv64_emit_mov_imm(c, t1, disp);
            riscv64_emit_add(c, t1, base, t1);
            riscv_emit_u32(c, rv64_S(RV_REG(t1), RV_REG(t0), 1, 0, 0x23));                /* sh t0, 0(t1) */
        }
        return;
    }
    if (is_single) {
        /* Sprint 115m/732: raw low-32 store (external float pattern;
         * RV32 _Complex float halves have a 4-byte object stride, so
         * an 8-byte fsd overwrote the next slot with 0xffffffff). */
        riscv64_emit_vstoress_raw(c, src_reg, base, disp);
    } else {
        riscv64_emit_store_fp(c, src_reg, base, disp);
    }
}

/* RV64 saves only unconsumed GPs and materializes the start pointer. */
static void riscv64_emit_variadic_spill(ZeroCCCompiler *c, int first, int32_t base_offset) {
    if (c->tgt.isa == ISA_RISCV32) {
        int entry = zc_target_caller_arg_offset(c);
        int gp_base = entry - ZC_RV32_VA_SAVE;
        for (int off = first; off < entry; off += ZC_VA32_WORD) {
            int arg = (off - gp_base) / ZC_VA32_WORD;
            riscv64_emit_store(c, BE(c)->conv->int_arg_regs[arg], RV64_S0, off);
        }
        BE(c)->core.emit_lea(c, RV64_T0, RV64_S0, first);
        riscv64_emit_store(c, RV64_T0, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -base_offset));
        return;
    }
    for (int disp = first; disp < ZC_RV64_VA_ENTRY; disp += ZC_RV64_VA_WORD) {
        int i = (disp - ZC_RV64_VA_GP_BASE) / ZC_RV64_VA_WORD;
        riscv64_emit_store(c, BE(c)->conv->int_arg_regs[i], RV64_S0, disp);
    }
    BE(c)->core.emit_lea(c, RV64_T0, RV64_S0, first);
    riscv64_emit_store(c, RV64_T0, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -base_offset));
}

/* variadic_al_setup - setup for variadic arguments */
static void riscv64_emit_variadic_al_setup(ZeroCCCompiler *c, int num_fp_args) {
    (void)c; (void)num_fp_args;
}

/* vla_alloc dst, size - variable length array allocation */
static void riscv64_emit_vla_alloc(ZeroCCCompiler *c, int dst_reg, int size_reg) {
    int32_t slot = c->lowering.vla.cur_sp_slot_disp;
    if (slot != 0) { /* anchor SP so a re-entered declaration does not leak */
        riscv64_emit_load(c, RV64_T6, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, slot));
        riscv_emit_u32(c, rv64_B(RV64_T6, 0, 1, 8));          /* bne t6, x0, +8 */
        riscv_emit_u32(c, rv64_I(RV64_T6, 2, 0, 0, 0x13));    /* mv t6, sp */
        riscv64_emit_store(c, RV64_T6, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, slot));
        riscv_emit_u32(c, rv64_I(2, RV64_T6, 0, 0, 0x13));    /* mv sp, t6 */
    }
    /* sub sp, sp, size (sub x2, x2, size_reg): opcode 0x33, funct3 0, funct7 0x20 */
    riscv_emit_u32(c, 0x40000033 | (2 << 7) | (2 << 15) | ((RV_REG(size_reg) & 0x1f) << 20));
    if (dst_reg != 2) {
        riscv64_emit_mov_reg(c, dst_reg, 2 /* sp */);
    }
}

/* atomic_cmpxchg dst, addr, expected, desired, width - atomic compare and swap */
static void riscv64_emit_atomic_cmpxchg(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    /* Sprint 539: lr into dst clobbers operands sharing dst's register. */
    if (dst == addr) { riscv64_emit_mov_reg(c, RV64_T6, addr); addr = RV64_T6; }
    if (dst == desired) { riscv64_emit_mov_reg(c, RV64_T6, desired); desired = RV64_T6; }
    if (dst == expected) { riscv64_emit_mov_reg(c, RV64_T6, expected); expected = RV64_T6; }
    /* 1: lr.w.aq / lr.d.aq dst, (addr) */
    riscv_emit_u32(c, 0x1400002F | (f3 << 12) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
    /* bne dst, expected, 2f (+12 bytes) */
    riscv_emit_u32(c, rv64_B(RV_REG(dst), RV_REG(expected), 1, 12));
    /* sc.w.rl / sc.d.rl t5, desired, (addr) */
    riscv_emit_u32(c, 0x1A00002F | (f3 << 12) | ((RV_REG(desired) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | (RV64_T5 << 7));
    /* bne t5, zero, 1b (-12 bytes) */
    riscv_emit_u32(c, rv64_B(RV64_T5, 0, 1, -12));
    /* 2: */
}

/* atomic_xadd dst, addr, val, width - atomic add and swap */
static void riscv64_emit_atomic_xadd(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    riscv_emit_u32(c, 0x0600002F | (f3 << 12) | ((RV_REG(val) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
}

/* atomic_xchg dst, addr, val, width - atomic exchange */
static void riscv64_emit_atomic_xchg(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    riscv_emit_u32(c, 0x0E00002F | (f3 << 12) | ((RV_REG(val) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
}

static void riscv64_emit_atomic_or(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    riscv_emit_u32(c, 0x4600002F | (f3 << 12) | ((RV_REG(val) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
}

static void riscv64_emit_atomic_and(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    riscv_emit_u32(c, 0x6600002F | (f3 << 12) | ((RV_REG(val) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
}

static void riscv64_emit_atomic_xor(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    uint32_t f3 = (width == 8) ? 3 : 2;
    riscv_emit_u32(c, 0x2600002F | (f3 << 12) | ((RV_REG(val) & 0x1F) << 20) | ((RV_REG(addr) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));
}

static void riscv64_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    riscv64_emit_atomic_cmpxchg(c, dst, addr, expected, desired, width);
    /* xor dst, dst, expected */
    riscv_emit_u32(c, rv64_R(RV_REG(dst), RV_REG(dst), RV_REG(expected), 4, 0));
    /* sltiu dst, dst, 1 */
    riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(dst), 3, 1, 0x13));
}



/* Sprint 170 (rv32 i64): 64-bit (lo,hi) pair emitters moved to riscv32.c */

/* RISC-V 64-bit backend instance */

/* RISC-V VREG mapping: map virtual register numbers to RISC-V encodings
 * VREG_0 (result) -> a0 (x10)
 * VREG_1-7 (temps/args) -> a1-a7 (x11-x17)
 * VREG_8-15 (temps) -> t0-t7 (x5-x7, x28-x30)
 * Special: use BE(c)->fp_reg (s0/x8) and BE(c)->sp_reg (sp/x2)
 */

/* simd128 capability group for riscv64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
static ZeroCCBackendSIMD128 riscv64_simd128 = {
    .emit_mov128 = riscv64_emit_mov128,
    .emit_mov128_imm = riscv64_emit_mov128_imm,
    .patch_jmp = riscv64_patch_jmp,
    .resolve_labels = riscv_resolve_labels,
    .emit_vload = riscv64_emit_vload,
    .emit_vstore = riscv64_emit_vstore,
    .emit_v128_hadd = riscv64_emit_v128_hadd,
    .emit_v128_load_strided = riscv64_emit_v128_load_strided,
    .emit_v128_store_strided = riscv64_emit_v128_store_strided, .emit_v128_load_widen = riscv64_emit_v128_load_widen, .emit_v128_store_narrow = riscv64_emit_v128_store_narrow,
    .emit_v128_gather = riscv64_emit_v128_gather,
    .emit_v128_scatter = riscv64_emit_v128_scatter,
    .emit_v128_cmp = riscv64_emit_v128_cmp,
    .emit_v128_mulhi = riscv64_emit_v128_mulhi, .emit_v128_shr_imm = riscv64_emit_v128_shr_imm,
    .emit_v128_select = riscv64_emit_v128_select,
    .emit_v128_hadd_asm = riscv_emit_v128_hadd_asm,
    .emit_cvtss2sd = riscv64_emit_fp_cvtss2sd,
    .emit_cvttsd2ss = riscv64_emit_fp_cvttsd2ss,
    .emit_cvtsi2ss = riscv64_emit_fp_cvtsi2ss,
    .emit_cvtsd2ss = riscv64_emit_fp_cvtsd2ss,
};

/* rvv capability group for riscv64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
static ZeroCCBackendRVV riscv64_rvv = {
    .emit_rvv_vsetvli = riscv64_emit_rvv_vsetvli,
    .emit_rvv_vle = riscv64_emit_rvv_vle, .emit_rvv_vse = riscv64_emit_rvv_vse,
    .emit_rvv_vle_widen = riscv64_emit_rvv_vle_widen, .emit_rvv_vse_narrow = riscv64_emit_rvv_vse_narrow,
    .emit_rvv_vadd = riscv64_emit_rvv_vadd,
    .emit_rvv_vsub = riscv64_emit_rvv_vsub,
    .emit_rvv_vmul = riscv64_emit_rvv_vmul, .emit_rvv_vdiv = riscv64_emit_rvv_vdiv, .emit_rvv_vrem = riscv64_emit_rvv_vrem,
    .emit_rvv_vand = riscv64_emit_rvv_vand,
    .emit_rvv_vor = riscv64_emit_rvv_vor,
    .emit_rvv_vxor = riscv64_emit_rvv_vxor,
    .emit_rvv_vcmp = riscv64_emit_rvv_vcmp,
    .emit_rvv_vredsum = riscv64_emit_rvv_vredsum,
    .emit_rvv_vmv_v_x = riscv64_emit_rvv_vmv_v_x,
    .emit_rvv_vfmv_v_f = riscv64_emit_rvv_vfmv_v_f,
    .emit_rvv_vmv_x_s = riscv64_emit_rvv_vmv_x_s,
    .emit_rvv_vfmv_f_s = riscv64_emit_rvv_vfmv_f_s,
    .emit_rvv_vlse = riscv64_emit_rvv_vlse,
    .emit_rvv_vsse = riscv64_emit_rvv_vsse,
    .emit_rvv_vluxei = riscv64_emit_rvv_vluxei,
    .emit_rvv_vsuxei = riscv64_emit_rvv_vsuxei,
};

/* int128 capability group for riscv64_backend (NULL-able: absent capability leaves the backend's pointer NULL) */
static ZeroCCBackendInt128 riscv64_int128 = {
    .emit_add128 = riscv64_emit_add128,
    .emit_sub128 = riscv64_emit_sub128,
    .emit_mul128 = riscv64_emit_mul128,
    .emit_mul128_spilled = riscv64_emit_mul128_spilled,
    .emit_mul128_mixed = riscv64_emit_mul128_mixed,
    .emit_and128 = riscv64_emit_and128,
    .emit_or128 = riscv64_emit_or128,
    .emit_xor128 = riscv64_emit_xor128,
    .emit_not128 = riscv64_emit_not128,
    .emit_neg128 = riscv64_emit_neg128,
    .emit_load128 = riscv64_emit_load128,
    .emit_store128 = riscv64_emit_store128,
    .emit_zext64_128 = riscv64_emit_zext64_128,
    .emit_sext64_128 = riscv64_emit_sext64_128,
    .emit_trunc128_64 = riscv64_emit_trunc128_64,
};

ZeroCCISABackend riscv64_backend = {  /* writable: ASM emit pointers are filled in lazily */
    .isa = ISA_RISCV64,
    .regs = &riscv_regs,
    .conv = &riscv64_conv,
    .fp_reg = 8,   /* s0 */
    .sp_reg = 2,   /* sp */
    .scratch_reg1 = 5,                         /* t0 */
    .scratch_reg2 = 6,                         /* t1 */
    .fp_scratch_reg1 = 15,                     /* f15 - outside XMM pool 0-7 */
    .fp_scratch_reg2 = 14,                     /* f14 - outside XMM pool 0-7 */
    /* 128-bit spill scratch (reserved; excluded from the 64-bit pool, and NOT t0
     * (5) which RISC-V add128/sub128/neg128/mul128 use as carry/intermediate
     * scratch): pair0 = (t1, t3), pair1 = (t4, t5). */
    .g128_scratch_lo = {6, 29},
    .g128_scratch_hi = {28, 31},
    .g128_scratch_pair_count = 2,
    .callee_save_frame_reserve = 96,           /* 12 callee-saved regs: s0-s11 */

    .core.emit_prologue = riscv64_emit_prologue,
    .core.emit_leave = riscv64_emit_leave,
    .core.emit_epilogue = riscv64_emit_epilogue,
    .core.get_code_offset = riscv64_get_code_offset,
    .core.emit_stack_guard_init = riscv_emit_stack_guard_init,
    .core.emit_stack_guard_check = riscv_emit_stack_guard_check,

    .core.emit_prologue_asm = riscv_emit_prologue_asm,
    .core.emit_epilogue_asm = riscv_emit_epilogue_asm,
    .core.get_hw_reg_name = riscv_get_hw_reg_name,
    .core.get_vec_reg_name = riscv_get_vec_reg_name,

    .core.emit_mov_imm = riscv64_emit_mov_imm,
    .core.emit_mov_reg = riscv64_emit_mov_reg,
    .core.emit_add = riscv64_emit_add,
    .core.emit_sub = riscv64_emit_sub,
    .core.emit_mul = riscv64_emit_mul,
    .core.emit_div = riscv64_emit_div,
    .core.emit_mod = riscv64_emit_mod,
    .core.emit_and = riscv64_emit_and,
    .core.emit_or = riscv64_emit_or,
    .core.emit_xor = riscv64_emit_xor,
    .core.emit_not = riscv64_emit_not,
    .core.emit_shl = riscv64_emit_shl,
    .core.emit_shr = riscv64_emit_shr,
    .core.emit_cmp = riscv64_emit_cmp,
    .core.emit_alu_imm = riscv64_emit_alu_imm,
    .core.alu_imm_encodable = riscv_alu_imm_encodable,
    .core.emit_cond_set = riscv64_emit_cond_set,
    .core.emit_jcond = riscv64_emit_jcond,
    .core.emit_neg = riscv64_emit_neg,
    .core.emit_extend = riscv64_emit_extend,
    .core.emit_test = riscv64_emit_test,
    .core.emit_cqo = riscv64_emit_cqo,
    .core.emit_idiv = riscv64_emit_idiv,
    .core.emit_lea = riscv64_emit_lea,

    /* GNU __int128 (Sprint 109) */


    .core.emit_load = riscv64_emit_load,
    .core.emit_store = riscv64_emit_store,
    .core.emit_vloadss = riscv64_emit_vloadss,
    .core.emit_vloadsd = riscv64_emit_load_fp,
    .core.emit_vstoress = riscv64_emit_vstoress,
    .core.emit_vstoredsd = riscv64_emit_store_fp,
    .core.emit_vloadss_raw = riscv64_emit_vloadss_raw,
    .core.emit_vstoress_raw = riscv64_emit_vstoress_raw,
    .core.emit_vaddps = riscv64_emit_vaddps,
    .core.emit_vsubps = riscv64_emit_vsubps,
    .core.emit_vmulps = riscv64_emit_vmulps,
    .core.emit_vdivps = riscv64_emit_vdivps,
    .core.emit_vaddpd = riscv64_emit_vaddpd,
    .core.emit_vsubpd = riscv64_emit_vsubpd,
    .core.emit_vmulpd = riscv64_emit_vmulpd,
    .core.emit_vdivpd = riscv64_emit_vdivpd,
    .core.emit_vpaddb = riscv64_emit_vpaddb,
    .core.emit_vpsubb = riscv64_emit_vpsubb,
    .core.emit_vpaddw = riscv64_emit_vpaddw,
    .core.emit_vpsubw = riscv64_emit_vpsubw,
    .core.emit_vpmullw = riscv64_emit_vpmullw,
    .core.emit_vpaddd = riscv64_emit_vpaddd,
    .core.emit_vpsubd = riscv64_emit_vpsubd,
    .core.emit_vpmulld = riscv64_emit_vpmulld,
    .core.emit_vmovaps = riscv64_emit_vmovaps,
    .core.emit_vandps = riscv64_emit_vandps,
    .core.emit_vorps = riscv64_emit_vorps,
    .core.emit_vxorps = riscv64_emit_vxorps,

    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    .core.emit_deref = riscv64_emit_deref,
    .core.emit_load_32 = riscv64_emit_load_32,
    .core.emit_load_16 = riscv64_emit_load_16,
    .core.emit_load_byte = riscv64_emit_load_byte,
    .core.emit_store_64 = riscv64_emit_store_64,
    .core.emit_store_32 = riscv64_emit_store_32,
    .core.emit_store_16 = riscv64_emit_store_16,
    .core.emit_store_byte = riscv64_emit_store_byte,
    .core.emit_lea_rip = riscv64_emit_lea_rip,

    .core.emit_jmp = riscv64_emit_jmp,
    .core.emit_jeq = riscv64_emit_jeq,
    .core.emit_jne = riscv64_emit_jne,
    .core.emit_jlt = riscv64_emit_jlt,
    .core.emit_jle = riscv64_emit_jle,
    .core.emit_jgt = riscv64_emit_jgt,
    .core.emit_jge = riscv64_emit_jge,
    .core.emit_call = riscv64_emit_call,
    .core.emit_call_reg = riscv64_emit_call_reg,
    .core.emit_jmp_reg = riscv64_emit_jmp_reg,
    .core.emit_lea_label = riscv64_emit_lea_label,
    .core.emit_ret = riscv64_emit_ret,
    .core.emit_syscall = riscv_emit_syscall,
    .core.emit_clone = riscv_emit_clone,

    .core.emit_setl = riscv64_emit_setl,
    .core.emit_setle = riscv64_emit_setle,
    .core.emit_setg = riscv64_emit_setg,
    .core.emit_setge = riscv64_emit_setge,
    .core.emit_sete = riscv64_emit_sete,
    .core.emit_setne = riscv64_emit_setne,
    .core.emit_cmp_zero = riscv64_emit_cmp_zero,
    .core.emit_lnot = riscv64_emit_lnot,

    .core.emit_param_save_int = riscv64_emit_param_save_int,
    .core.emit_param_save_fp = riscv64_emit_param_save_fp,
    .core.emit_variadic_spill = riscv64_emit_variadic_spill,
    .core.emit_variadic_al_setup = riscv64_emit_variadic_al_setup,

    .core.emit_vla_alloc = riscv64_emit_vla_alloc,
    .core.emit_atomic_cmpxchg = riscv64_emit_atomic_cmpxchg,
    .core.emit_atomic_cmpxchg_bool = riscv64_emit_atomic_cmpxchg_bool,
    .core.emit_atomic_xadd = riscv64_emit_atomic_xadd,
    .core.emit_atomic_or = riscv64_emit_atomic_or,
    .core.emit_atomic_and = riscv64_emit_atomic_and,
    .core.emit_atomic_xor = riscv64_emit_atomic_xor,
    .core.emit_atomic_xchg = riscv64_emit_atomic_xchg,
    .core.emit_mfence = riscv64_emit_mfence,
    .core.emit_trap = riscv64_emit_trap,
    .core.emit_trap_asm = riscv64_emit_trap_asm,
    .core.emit_atomic_asm = riscv64_emit_atomic_asm,
    .core.emit_semihosting = riscv_emit_semihosting,
    .core.emit_semihosting_asm = riscv_emit_semihosting_asm,
    .core.emit_ovf_trap = riscv64_emit_ovf_trap,
    .core.emit_asan_check = riscv64_emit_asan_check,

    .core.get_int_reg = riscv_get_int_reg,
    .core.get_fp_reg = riscv_get_fp_reg,

    .core.emit_load_fp = riscv64_emit_load_fp,
    .core.emit_store_fp = riscv64_emit_store_fp,
    .core.emit_load_fp_rodata = riscv64_emit_load_fp_rodata,
    .core.emit_fp_add = riscv64_emit_fp_add,
    .core.emit_fp_sub = riscv64_emit_fp_sub,
    .core.emit_fp_mul = riscv64_emit_fp_mul,
    .core.emit_fp_div = riscv64_emit_fp_div,
    .core.emit_fp_neg = riscv64_emit_fp_neg,
    .core.emit_fp_cmp = riscv64_emit_fp_cmp,
    .core.emit_fp_cvtsi = riscv64_emit_fp_cvtsi,
    .core.emit_fp_cvtsf = riscv64_emit_fp_cvtsf,
    .core.emit_fp_mov = riscv64_emit_fp_mov,

    .core.emit_const = riscv64_emit_const,
    .core.emit_stack_adjust = riscv64_emit_stack_adjust,
    .core.emit_stack_align = riscv64_emit_stack_align,
    .core.emit_push_reg = riscv64_emit_push_reg,
    .core.emit_pop_reg = riscv64_emit_pop_reg,
    .core.emit_add_imm = riscv64_emit_add_imm,
    .core.emit_sub_imm = riscv64_emit_sub_imm,
    .core.emit_inc = riscv64_emit_inc,
    .core.emit_dec = riscv64_emit_dec,
    .core.emit_sar = riscv64_emit_sar,
    .core.emit_label = riscv64_emit_label,

    /* Assembly emission for IR instructions (Option A) */
    .core.emit_mov_imm_asm = riscv_emit_mov_imm_asm,
    .core.emit_mov_reg_asm = riscv_emit_mov_reg_asm,
    .core.emit_load_asm = riscv_emit_load_asm,
    .core.emit_store_asm = riscv_emit_store_asm,
    .core.emit_add_asm = riscv_emit_add_asm,
    .core.emit_alu_imm_asm = riscv_emit_alu_imm_asm,
    .core.emit_sub_asm = riscv_emit_sub_asm,
    .core.emit_mul_asm = riscv_emit_mul_asm,
    .core.emit_div_asm = riscv_emit_div_asm,
    .core.emit_and_asm = riscv_emit_and_asm,
    .core.emit_or_asm = riscv_emit_or_asm,
    .core.emit_xor_asm = riscv_emit_xor_asm,
    .core.emit_shl_asm = riscv_emit_shl_asm,
    .core.emit_shr_asm = riscv_emit_shr_asm,
    .core.emit_sar_asm = riscv_emit_sar_asm,
    .core.emit_extend_asm = riscv_emit_extend_asm,
    .core.emit_cmp_asm = riscv_emit_cmp_asm,
    .core.emit_cond_set_asm = riscv_emit_cond_set_asm,
    .core.emit_neg_asm = riscv_emit_neg_asm,
    .core.emit_lea_asm = riscv_emit_lea_asm,
    .core.emit_deref_asm = riscv_emit_deref_asm,
    .core.emit_call_asm = riscv_emit_call_asm,
    .core.emit_ret_asm = riscv_emit_ret_asm,
    .core.emit_label_asm = riscv_emit_label_asm,
    .core.emit_jmp_asm = riscv_emit_jmp_asm,
    .core.emit_jeq_asm = riscv_emit_jeq_asm,
    .core.emit_jne_asm = riscv_emit_jne_asm,
    .core.emit_jlt_asm = riscv_emit_jlt_asm,
    .core.emit_jle_asm = riscv_emit_jle_asm,
    .core.emit_jgt_asm = riscv_emit_jgt_asm,
    .core.emit_jge_asm = riscv_emit_jge_asm,
    .core.emit_load_fp_asm = riscv_emit_load_fp_asm,
    .core.emit_store_fp_asm = riscv_emit_store_fp_asm,
    .core.emit_fp_add_asm = riscv_emit_fp_add_asm,
    .core.emit_fp_sub_asm = riscv_emit_fp_sub_asm,
    .core.emit_fp_mul_asm = riscv_emit_fp_mul_asm,
    .core.emit_fp_div_asm = riscv_emit_fp_div_asm,
    .core.emit_fp_mov_asm = riscv_emit_fp_mov_asm,
    .core.emit_vla_alloc_asm = riscv_emit_vla_alloc_asm,
    .core.emit_param_save_int_asm = riscv_emit_param_save_int_asm,
    .core.emit_param_save_fp_asm = riscv_emit_param_save_fp_asm,
    .simd128 = &riscv64_simd128,
    .rvv = &riscv64_rvv,
    .int128 = &riscv64_int128,
};

/* RISC-V 32-bit backend (conv table, frame fns, vtable) moved to
 * riscv32.c - Sprint 114. The vtable is copy-initialized from the RV64
 * table by riscv32_init_backend(). */

/* Sprint 99: OP_NONLOCAL_GOTO absolute jump (AOT).
 * auipc t0, 0   (R_RISCV_PCREL_HI20 against a local label symbol at
 * text_target_offset, attached by the .o writer)
 * jalr zero, 0(t0) (R_RISCV_PCREL_LO12_I against the auipc position)
 * t0 is a caller-saved scratch, dead after the jump. */
void zero_cc_riscv_emit_nonlocal_goto_jump(ZeroCCCompiler *c, size_t text_offset) {
    if (c->tgt.isa != ISA_RISCV64) return;
    size_t patch_pos = me_get_offset(c);
    uint32_t auipc = (uint32_t)(((uint32_t)RV64_T0 << 7) | 0x17u);
    uint32_t jalr  = (uint32_t)(((uint32_t)RV64_T0 << 15) | 0x67u);
    riscv_emit_u32(c, auipc);
    riscv_emit_u32(c, jalr);
    if (c->nl_goto_reloc_count < 64) {
        c->nl_goto_relocs[c->nl_goto_reloc_count].text_patch_offset = patch_pos;
        c->nl_goto_relocs[c->nl_goto_reloc_count].text_target_offset = text_offset;
        c->nl_goto_reloc_count++;
    }
}
