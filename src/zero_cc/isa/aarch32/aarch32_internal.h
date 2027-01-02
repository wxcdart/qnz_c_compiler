#ifndef ZERO_CC_AARCH32_INTERNAL_H
#define ZERO_CC_AARCH32_INTERNAL_H
/* Shared declarations for the AArch32 raw (machine-code) emitter files:
 * aarch32.c, aarch32_fp64.c and aarch32_syscall_trap.c. Private to src/zero_cc/isa. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/types/vregs.h"
#include "zero_cc/isa/aarch32/aarch32_soft_float.h"

/* Frame-top save area: r4-r10 in the first 32 bytes, then d14 and d15. */
#define ZC_A32_FP_SAVE_SLOT 48
#define ZC_A32_CALLEE_SAVE_RESERVE ZC_A32_FP_SAVE_SLOT

/* =========================================================================
 * ARMv7-A instruction encoding helpers (32-bit ARM, not Thumb-2)
 * ========================================================================= */
void aarch32_emit_as_thumb(ZeroCCCompiler *c, uint32_t insn);
void aarch32_emit_as_v6m(ZeroCCCompiler *c, uint32_t insn);
const char *aarch32_v6m_helper(const char *name);
void aarch32_emit_call(ZeroCCCompiler *c, const char *func_name);
size_t aarch32_v6m_patch(ZeroCCCompiler *c, size_t at, size_t target);
void aarch32_v6m_lea_rodata(ZeroCCCompiler *c, int rd, size_t rodata_offset);
size_t aarch32_v6m_pool(ZeroCCCompiler *c, int rd);
void aarch32_v6m_slot(ZeroCCCompiler *c, unsigned cond, int64_t target_minus_here);

static inline void arm32_emit_u32(ZeroCCCompiler *c, uint32_t insn) {
    if (c->tgt.no_fpu && zc_a32_softfp_insn(c, insn)) return;
    if (c->tgt.is_v6m) {
        aarch32_emit_as_v6m(c, insn);
        return;
    }
    if (c->tgt.is_thumb) {
        aarch32_emit_as_thumb(c, insn);
        return;
    }
    me_emit_u8(c, insn & 0xFF);
    me_emit_u8(c, (insn >> 8) & 0xFF);
    me_emit_u8(c, (insn >> 16) & 0xFF);
    me_emit_u8(c, (insn >> 24) & 0xFF);
}

static inline void thumb_emit_u16(ZeroCCCompiler *c, uint16_t val) {
    me_emit_u8(c, (uint8_t)(val & 0xFF));
    me_emit_u8(c, (uint8_t)((val >> 8) & 0xFF));
}

static inline void thumb_emit_u32(ZeroCCCompiler *c, uint16_t hw1, uint16_t hw2) {
    thumb_emit_u16(c, hw1);
    thumb_emit_u16(c, hw2);
}

/* Joint 10.5: inline literal-pool address materialization (no rGOT
 * register, no function-end pool range limit, Thumb-1 reusable).
 * ARM (dst r0-r12): ldr rd,[pc,#0]; b done; .word addend;
 * add rd,rd,pc; [ldr rd,[rd] if got]. Pool addend -12 makes the
 * R_ARM_REL32/R_ARM_GOT_PREL result plus pc-at-add equal the target
 * (or its GOT slot). Thumb (dst r0-r7): ldr rd,[pc,#4]; b.w done;
 * [nop pad]; .word addend; add rd,pc; [ldr rd,[rd]]. Addend -8.
 * Returns the pool word offset for the relocation. */
static inline size_t zc_arm_emit_pic_pool(ZeroCCCompiler *c, int dst,
                                          bool got, int32_t addend) {
    uint32_t rd = (uint32_t)(dst & 0xF);
    size_t pool;
    if (!c->tgt.is_thumb) {
        arm32_emit_u32(c, 0xE59F0000u | (rd << 12));       /* ldr rd,[pc,#0] */
        arm32_emit_u32(c, 0xEA000000u);                    /* b add (over pool) */
        pool = me_get_offset(c);
        for (int b = 0; b < 4; b++) me_emit_u8(c, (uint8_t)((uint32_t)addend >> (8 * b)));
        arm32_emit_u32(c, 0xE08F0000u | (rd << 12) | rd);  /* add rd,rd,pc */
        if (got) arm32_emit_u32(c, 0xE5900000u | (rd << 16) | (rd << 12));
        return pool;
    }
    size_t start = me_get_offset(c);
    bool pad = (start & 3) == 0;
    thumb_emit_u16(c, (uint16_t)(0x4800u | (rd << 8) | 1u)); /* ldr rd,[pc,#4] */
    size_t seq = 2 + 4 + (pad ? 2 : 0) + 4 + 2 + (got ? 2 : 0);
    int32_t diff = (int32_t)seq - 8 - (got ? 2 : 0);         /* b.w to add */
    thumb_emit_u32(c, 0xF000, (uint16_t)(0xB800u | ((diff >> 1) & 0x7FF)));
    if (pad) thumb_emit_u16(c, 0xBF00);                      /* nop */
    pool = me_get_offset(c);
    for (int b = 0; b < 4; b++) me_emit_u8(c, (uint8_t)((uint32_t)addend >> (8 * b)));
    thumb_emit_u16(c, (uint16_t)(0x4478u | rd));             /* add rd,pc */
    if (got) thumb_emit_u16(c, (uint16_t)(0x6800u | (rd << 3) | rd));
    return pool;
}

/* Joint 10.5c: pool into any dst; Thumb high regs via pushed r3. */
static inline size_t zc_arm_emit_pic_pool_reg(ZeroCCCompiler *c, int dst,
                                              bool got, int32_t addend) {
    bool via_r3 = c->tgt.is_thumb && dst > 7;
    if (via_r3) thumb_emit_u16(c, 0xB408); /* push {r3} */
    size_t pool = zc_arm_emit_pic_pool(c, via_r3 ? 3 : dst, got, addend);
    if (via_r3) {
        thumb_emit_u16(c, (uint16_t)(0x4600u | ((dst & 8) << 4) | (3 << 3) | (dst & 7)));
        thumb_emit_u16(c, 0xBC08); /* pop {r3} */
    }
    return pool;
}

/* Joint 10.5b: PIC .rodata+off address into dst (Thumb: via pushed r3
 * when dst is r12, the FP scratch). Records the REL32 string reloc. */
static inline void zc_arm_pic_lea_rodata(ZeroCCCompiler *c, int dst,
                                         size_t rodata_offset) {
    size_t pool = zc_arm_emit_pic_pool_reg(c, dst, false,
        (int32_t)rodata_offset + (c->tgt.is_thumb ? -8 : -12));
    if (zc_str_reloc_room(c)) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = pool;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst;
        c->out.str_relocs[c->out.str_reloc_count].addr_mat_kind = 1; /* RIP_REL */
        c->out.str_reloc_count++;
    }
}

/* Condition codes (ARMv7-A): 0=EQ, 1=NE, 2=CS/HS, 3=CC/LO, 4=MI, 5=PL, 6=VS, 7=VC,
 * 8=HI, 9=LS, 10=GE, 11=LT, 12=GT, 13=LE, 14=AL, 15=NV */
#define ARM_CC_EQ  0
#define ARM_CC_NE  1
#define ARM_CC_CS  2
#define ARM_CC_CC  3
#define ARM_CC_MI  4
#define ARM_CC_PL  5
#define ARM_CC_VS  6
#define ARM_CC_VC  7
#define ARM_CC_HI  8
#define ARM_CC_LS  9
#define ARM_CC_GE  10
#define ARM_CC_LT  11
#define ARM_CC_GT  12
#define ARM_CC_LE  13
#define ARM_CC_AL  14

/* Helpers: ARM 32-bit instruction field encoding */
#define ARM_COND(cc)     ((uint32_t)(cc) << 28)
#define ARM_DP_I_IMM     (1u << 25)    /* data-processing immediate */
#define ARM_DP_SHIFT_IMM (1u << 25)    /* also for shift-immediate */
#define ARM_RD(rd)       (((uint32_t)(rd) & 0xFu) << 12)
#define ARM_RN(rn)       (((uint32_t)(rn) & 0xFu) << 16)
#define ARM_RM(rm)       ((uint32_t)(rm) & 0xFu)
#define ARM_RS(rs)       (((uint32_t)(rs) & 0xFu) << 8)
#define ARM_OPCODE(op)   ((op) << 21)  /* op in bits 24:21 */
#define ARM_S_BIT        (1u << 20)    /* set condition flags */
#define ARM_IMM8(imm)    (imm)
#define ARM_IMM12(imm)   (imm)
#define ARM_SHIFT_LSL(i) ((i) << 7)
#define ARM_SHIFT_LSR(i) ((i) << 7 | 1u << 5)
#define ARM_SHIFT_ASR(i) ((i) << 7 | 2u << 5)
#define ARM_SHIFT_ROR(i) ((i) << 7 | 3u << 5)

/* Data processing opcodes (bits 24:21): AND=0, EOR=1, SUB=2, RSB=3, ADD=4, ADC=5, SBC=6, RSC=7,
 * TST=8, TEQ=9, CMP=10, CMN=11, ORR=12, MOV=13, BIC=14, MVN=15 */
#define ARM_OP_AND  0
#define ARM_OP_EOR  1
#define ARM_OP_SUB  2
#define ARM_OP_RSB  3
#define ARM_OP_ADD  4
#define ARM_OP_ADC  5
#define ARM_OP_SBC  6
#define ARM_OP_RSC  7
#define ARM_OP_TST  8
#define ARM_OP_TEQ  9
#define ARM_OP_CMP  10
#define ARM_OP_CMN  11
#define ARM_OP_ORR  12
#define ARM_OP_MOV  13
#define ARM_OP_BIC  14
#define ARM_OP_MVN  15

/* Multiply opcodes: MUL=0, MLA=1, UMAAL=2, MLS=3, UMULL=4, UMLAL=5, SMULL=6, SMLAL=7 */
#define ARM_MUL_MUL  0
#define ARM_MUL_MLA  1
#define ARM_MUL_UMAAL 2
#define ARM_MUL_MLS  3
#define ARM_MUL_UMULL 4
#define ARM_MUL_UMLAL 5
#define ARM_MUL_SMULL 6
#define ARM_MUL_SMLAL 7

/* Branch: B=0, BL=1, BLX=3 (bit 24=1) */
#define ARM_B_B   0
#define ARM_B_BL  1

/* Load/Store: LDR/STR, byte/word, pre/post-index, up/down */
/* LDR/STR: bit 26=1 (0x04000000), P=bit 24, U=bit 23, B=bit 22, W=bit 21, L=bit 20 */
#define ARM_LDR_STR(p,u,b,w,l) (((uint32_t)1<<26)|((p)<<24)|((u)<<23)|((b)<<22)|((w)<<21)|((l)<<20))

/* ========================================================================= */
/* VFPv3/NEON instruction encoding helpers (ARMv7-A) */
/* ========================================================================= */

/* VFP Double-Precision Data Processing (VFPv3) */
/* Encoding: cond(4) | 1110(4) | 1(1) | 1(1) | op(4) | Dd(5) | Dn(5) | Dm(5) | 0(1) */
/* FADDD:  0xEE300A00 | (Dd<<22) | (Dn<<12) | Dm */
/* FSUBD:  0xEE300A40 | (Dd<<22) | (Dn<<12) | Dm */
/* FMULD:  0xEE300A80 | (Dd<<22) | (Dn<<12) | Dm */
/* FDIVD:  0xEE300AC0 | (Dd<<22) | (Dn<<12) | Dm */
#define ARM_VFP_FADDD  0xEE300A00u
#define ARM_VFP_FSUBD  0xEE300A40u
#define ARM_VFP_FMULD  0xEE300A80u
#define ARM_VFP_FDIVD  0xEE300AC0u

/* VFP Unary: FNEGD, FABSD, FSQRTD */
/* Encoding: cond | 11101110 | 1010 | op(4) | Dd(5) | 0(5) | Dm(5) | 0(1) */
#define ARM_VFP_FNEGD  0xEEB00A40u  /* op=0x8 (0x180 in bits 7:4) */
#define ARM_VFP_FABSD  0xEEB00A40u  /* op=0x9 */
#define ARM_VFP_FSQRTD 0xEEB00AC0u  /* op=0xB */

/* VFP Compare: FCMPD, FCMPE (signaling) */
/* Encoding: cond | 11101110 | 1010 | 1111 | Dn(5) | 0(5) | Dm(5) | 0(1) */
#define ARM_VFP_FCMPD  0xEEB00AC0u  /* op=0xF */

/* VFP Move: FCPYD (fmov dD, dN) */
/* Encoding: cond | 11101110 | 1010 | 0100 | Dd(5) | 0(5) | Dm(5) | 0(1) */
#define ARM_VFP_FCPYD  0xEEB00A40u  /* op=0x4 */

/* VFP Load/Store Double (FLDD/FSTD) */
/* Encoding: cond | 1101 | P | U | 1 | W | 1 | Rn(4) | Dd(5) | offset_8(8) */
/* P=1, U=1, W=0, L=1 for load; L=0 for store */
#define ARM_VFP_FLDD(p,u,w) ((1u<<28)|(0xD<<25)|((p)<<24)|((u)<<23)|(1u<<22)|((w)<<21)|(1u<<20))
#define ARM_VFP_FSTD(p,u,w) ((1u<<28)|(0xD<<25)|((p)<<24)|((u)<<23)|(1u<<22)|((w)<<21)|(0u<<20))

/* VFP Conversions */
/* FTOSIZS (double -> signed int): 0xEEB80A40 | (Rd<<16) | (Dm<<12) | 0x180 */
/* SITOS   (signed int -> double): 0xEEB80A40 | (Dd<<22) | (Rm<<16) | 0x180 */
#define ARM_VFP_FTOSIZS  0xEEB80A40u
#define ARM_VFP_SITOS    0xEEB80A40u

/* NEON 128-bit Load/Store (VLD1.64 / VST1.64) */
/* Encoding is complex - VLD1.64 {qD}, [Rn, #imm] */
/* For now use: 0xF9... but need to verify exact encoding */
#define ARM_NEON_VLD1_64(qd, rn, imm)  (0xF9000000u | ((qd & 0xF) << 22) | ((rn & 0xF) << 16) | ((imm & 0xFFF) << 4))
#define ARM_NEON_VST1_64(qd, rn, imm)  (0xF9000000u | ((qd & 0xF) << 22) | ((rn & 0xF) << 16) | ((imm & 0xFFF) << 4) | (1u<<20))

/* 64-bit Multiply (UMULL/SMULL) */
/* UMULL: 0xE0800090 | (RdHi<<16) | (RdLo<<12) | (Rn<<8) | Rm */
/* SMULL: 0xE0C00090 | (RdHi<<16) | (RdLo<<12) | (Rn<<8) | Rm */
#define ARM_UMULL(rdhi, rdlo, rn, rm)  (0xE0800090u | ((rdhi & 0xF) << 16) | ((rdlo & 0xF) << 12) | ((rn & 0xF) << 8) | (rm & 0xF))
#define ARM_SMULL(rdhi, rdlo, rn, rm)  (0xE0C00090u | ((rdhi & 0xF) << 16) | ((rdlo & 0xF) << 12) | ((rn & 0xF) << 8) | (rm & 0xF))


/* =========================================================================
 * VREG to physical register mapping
 * VREG_0..7 -> r0..r7 (argument/result/temps), VREG_8..15 -> r8..r15
 * VREG_F0..F7 -> d0..d7, etc.
 * ========================================================================= */
static inline int aarch32_get_int_reg(int vreg) {
    return zc_temp_is_vreg((uint32_t)vreg) ? zc_vreg_hw_num((uint32_t)vreg) : vreg;
}

static inline int aarch32_get_fp_reg(int vreg) {
    return zc_temp_is_vreg((uint32_t)vreg) ? zc_vreg_hw_num((uint32_t)vreg) : vreg;
}

/* =========================================================================
 * ARMv7-A immediate encoding: 8-bit value rotated right by even number of bits
 * Returns 0xFFFFFFFF if the value cannot be encoded as an ARM immediate.
 * ========================================================================= */
static inline uint32_t arm32_encode_imm(int64_t val) {
    uint32_t v = (uint32_t)val;
    if ((v & ~0xFFu) == 0) return v;
    for (int rot = 2; rot < 32; rot += 2) {
        uint32_t rol = (v << rot) | (v >> (32 - rot));
        if ((rol & ~0xFFu) == 0) {
            return rol | ((uint32_t)(rot / 2) << 8);
        }
    }
    return 0xFFFFFFFFu;
}

/* Functions defined in aarch32.c, aarch32_fp64.c and aarch32_syscall_trap.c */
void aarch32_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_load_single_fp_raw(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_load_single_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_store_single_fp_raw(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_store_single_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_vloadsd_unaligned(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_vstoresd_unaligned(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_vloadss_unaligned(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_vstoress_unaligned(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_fp_bounce_asm(ZeroCCCompiler *c, bool is_store, bool is_single,
                                int reg, int base, int32_t offset, FILE *out);
void aarch32_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset);
void aarch32_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_fp_neg(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2);
void aarch32_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src);
void aarch32_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src);
void aarch32_emit_fp_mov(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_vload(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_vstore(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_mul64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_add64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch32_emit_sub64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch32_emit_and64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch32_emit_or64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch32_emit_xor64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi);
void aarch32_emit_not64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch32_emit_neg64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch32_emit_64shift_call(ZeroCCCompiler *c, const char *fn,
                                      int dlo, int dhi, int slo, int shi, int cnt);
void aarch32_emit_shl64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt);
void aarch32_emit_shr64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt);
void aarch32_emit_sar64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt);
void aarch32_emit_cmp64(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_mov64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi);
void aarch32_emit_load64(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
void aarch32_emit_store64(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset);
void aarch32_emit_zext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src);
void aarch32_emit_sext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src);
void aarch32_emit_trunc64_32(ZeroCCCompiler *c, int dst, int slo, int shi);
void aarch32_emit_mov64_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);
void aarch32_emit_64div_call(ZeroCCCompiler *c, const char *fn,
                                    int dlo, int dhi,
                                    int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_div64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_mod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_udiv64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_umod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void aarch32_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void aarch32_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void aarch32_emit_cmp_zero(ZeroCCCompiler *c, int src_reg);
void aarch32_emit_lnot(ZeroCCCompiler *c, int dst_reg, int src_reg);
void aarch32_emit_atomic_xadd(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void aarch32_emit_atomic_or(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void aarch32_emit_atomic_and(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void aarch32_emit_atomic_xor(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void aarch32_emit_atomic_cmpxchg(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
void aarch32_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
void aarch32_emit_atomic_xchg(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void aarch32_emit_mfence(ZeroCCCompiler *c);
void aarch32_emit_trap(ZeroCCCompiler *c);
void aarch32_emit_trap_asm(ZeroCCCompiler *c, FILE *out);
size_t aarch32_emit_pair_jcond(ZeroCCCompiler *c, int cond);
void aarch32_emit_pair_jcond_asm(ZeroCCCompiler *c, int cond, const char *label, FILE *out);
void aarch32_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr, int val, int desired, int width, FILE *out);
void aarch32_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg);
void aarch32_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out);
void aarch32_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b, int width, int op);
void aarch32_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b, int width, int op, FILE *out);
void aarch32_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write);
void aarch32_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out);
void aarch32_emit_push_reg(ZeroCCCompiler *c, int reg);
void aarch32_emit_pop_reg(ZeroCCCompiler *c, int reg);
void aarch32_emit_add_imm(ZeroCCCompiler *c, int dst, int16_t offset);
void aarch32_emit_sub_imm(ZeroCCCompiler *c, int dst, int16_t offset);
void aarch32_emit_inc(ZeroCCCompiler *c, int dst);
void aarch32_emit_dec(ZeroCCCompiler *c, int dst);

const char *aarch32_get_hw_reg_name(int phys_reg);
void aarch32_emit_lea(ZeroCCCompiler *c, int dst, int base, int32_t offset);
void aarch32_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_add(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_call(ZeroCCCompiler *c, const char *func_name);
void aarch32_emit_mov_reg(ZeroCCCompiler *c, int dst, int src);
void aarch32_emit_load(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
void aarch32_emit_store(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
void aarch32_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);
void aarch32_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2);
void aarch32_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2);
size_t aarch32_patch_jmp(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset);
void aarch32_emit_cmp(ZeroCCCompiler *c, int src1, int src2);

static inline bool aarch32_cmp_uses_cmn(int64_t imm) {
    /* INT32_MIN is directly encodable for CMP. Its negation has the
     * same 32-bit pattern, but CMN sets a different signed overflow flag. */
    return imm < 0 && imm != INT32_MIN;
}

#endif
