#ifndef ZERO_CC_ISA_X86_64_COMMON_H
#define ZERO_CC_ISA_X86_64_COMMON_H

/* Shared x86-64 machine-code encoding primitives and cross-TU emitter
 * declarations between x86_64.c and x86_64_int128_atomic.c. */

#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/regalloc.h"

/* Register numbers used by this backend are the hardware encodings:
 * 0=rax 1=rcx 2=rdx 3=rbx 4=rsp 5=rbp 6=rsi 7=rdi 8..15=r8..r15 */
#define X86_RAX 0
#define X86_RDX 2
#define X86_RSP 4
#define X86_RBP 5
#define X86_R11 11

/* Private late emission mark for the closed scalar copy's in-place low
 * dword MUL and ADD $1. Not an IR width/type or a serialized operand. */
#define X86_COPY_LOW32 (-685)
void x86_emit_copy_low32(ZeroCCCompiler *c, int dst, int src, bool mul);
void x86_emit_copy_low32_asm(int dst, int src, bool mul, FILE *out);

const char *x86_reg32_name(int r);
const ISACallingConvention *x86_64_get_win64_conv(void);
const ISACallingConvention *x86_64_get_sysv_conv(void);
void x86_emit_rol64_imm(ZeroCCCompiler *c, int dst, int src, unsigned count);
void x86_emit_rol64_imm_asm(ZeroCCCompiler *c, int dst, int src, unsigned count, FILE *out);
void x86_emit_cmov_gt(ZeroCCCompiler *c, int dst, int no, int yes);
void x86_emit_cmov_gt_asm(ZeroCCCompiler *c, int dst, int no, int yes, FILE *out);
void x86_emit_stmxcsr(ZeroCCCompiler *c, int base);
void x86_emit_stmxcsr_asm(ZeroCCCompiler *c, int base, FILE *out);
void x86_emit_dup_f64(ZeroCCCompiler *c, int dst, int src);
void x86_emit_dup_f64_asm(ZeroCCCompiler *c, int dst, int src, FILE *out);
void x86_emit_sse2_pair(ZeroCCCompiler *c, int dst, int a, int b, int kind);
void x86_emit_sse2_pair_asm(ZeroCCCompiler *c, int dst, int a, int b, int kind, FILE *out);
void x86_emit_crypto128(ZeroCCCompiler *c, int dst, int a, int b, int imm);
void x86_emit_crypto128_asm(ZeroCCCompiler *c, int dst, int a, int b, int imm, FILE *out);
void x86_emit_movl_indexed(ZeroCCCompiler *c, int reg, int base, int index, bool store);
void x86_emit_movl_indexed_asm(ZeroCCCompiler *c, int reg, int base, int index, bool store, FILE *out);
void x86_emit_vloadsd_indexed(ZeroCCCompiler *c, int dst, int base, int index, int scale_bits);

/* Helper: emit ModR/M byte for x86-64 */
static inline void x86_modrm(ZeroCCCompiler *c, int mod, int reg, int rm) {
    me_emit_u8(c, (mod << 6) | ((reg & 7) << 3) | (rm & 7));
}

/* REX prefix: w=64-bit, r extends ModRM.reg, x extends SIB.index, b extends ModRM.rm/base */
static inline void x86_rex(ZeroCCCompiler *c, int w, int r, int x, int b) {
    if (w || r || x || b) {
        me_emit_u8(c, 0x40 | (w << 3) | (r << 2) | (x << 1) | b);
    }
}

/* --------------------------------------------------------------------------
 * x87 80-bit extended-precision helpers for long-double ABI interop.
 *
 * System V AMD64 passes `long double` arguments on the stack as 80-bit
 * extended (16-byte slots) and returns `_Complex long double` in ST0:ST1.
 * ZeroCC models `long double` as double precision internally, so the
 * arguments are converted at the call boundary.  x87 load/store performs
 * the double <-> 80-bit extended conversion automatically, so no manual
 * bit extraction is required.
 *
 * All three are frame-relative (disp32) stores/loads balanced on the x87
 * stack (each `fld` is matched by a later `fstp`, net zero stack depth).
 * -------------------------------------------------------------------------- */

/* fld m64real: DD /0  — load 64-bit double from memory as 80-bit into ST0 */
static inline void x86_emit_x87_fld_m64real(ZeroCCCompiler *c, int base_reg, int32_t offset) {
    x86_rex(c, 0, 0, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0xDD);
    x86_modrm(c, 2, 0, base_reg & 7);   /* mod=10 (disp32), reg=0 (/0), rm=base */
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* ST1 = ST1 op ST0, then pop. These match the AT&T emitter, where
 * the historical GNU x87 mnemonic swaps SUB/SUBR and DIV/DIVR. */
static inline void x86_emit_x87_bin_pop(ZeroCCCompiler *c, ZcX87BinOp kind) {
    static const uint8_t modrm[] = {0xC1, 0xE9, 0xC9, 0xF9};
    if ((unsigned)kind >= sizeof modrm) return;
    me_emit_u8(c, 0xDE);
    me_emit_u8(c, modrm[kind]);
}

/* fstp m32real: D9 /3, rounding ST0 directly to float. */
static inline void x86_emit_x87_fstp_m32real(ZeroCCCompiler *c, int base_reg, int32_t offset) {
    x86_rex(c, 0, 0, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0xD9);
    x86_modrm(c, 2, 3, base_reg & 7);
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* fstp m64real: DD /3  — store ST0 (80-bit) as 64-bit double to memory, pop */
static inline void x86_emit_x87_fstp_m64real(ZeroCCCompiler *c, int base_reg, int32_t offset) {
    x86_rex(c, 0, 0, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0xDD);
    x86_modrm(c, 2, 3, base_reg & 7);   /* mod=10 (disp32), reg=3 (/3), rm=base */
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* fstp m80real: DB /7  — store ST0 (80-bit) to memory as 80-bit, pop */
static inline void x86_emit_x87_fstp_m80real(ZeroCCCompiler *c, int base_reg, int32_t offset) {
    x86_rex(c, 0, 0, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0xDB);
    x86_modrm(c, 2, 7, base_reg & 7);   /* mod=10 (disp32), reg=7 (/7), rm=base */
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* fld m80real: DB /5  — load 80-bit extended from memory into ST0 (Sprint 524) */
static inline void x86_emit_x87_fld_m80real(ZeroCCCompiler *c, int base_reg, int32_t offset) {
    x86_rex(c, 0, 0, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0xDB);
    x86_modrm(c, 2, 5, base_reg & 7);   /* mod=10 (disp32), reg=5 (/5), rm=base */
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* VEX prefix emitter:
 * mm: 1 = 0F, 2 = 0F 38, 3 = 0F 3A
 * pp: 0 = none, 1 = 66, 2 = F3, 3 = F2
 * w:  0 or 1
 * reg: ModRM.reg (dst or src)
 * base_rm: ModRM.rm or memory base
 * vvvv: non-destructive source register (0 if unused)
 * l: 0 = 128-bit (XMM), 1 = 256-bit (YMM)
 */
static inline void x86_vex(ZeroCCCompiler *c, int mm, int pp, int w, int reg, int base_rm, int vvvv, int l) {
    int r = (reg >> 3) & 1;
    int b = (base_rm >> 3) & 1;
    int x = 0;
    int r_inv = r ? 0 : 1;
    int b_inv = b ? 0 : 1;
    int x_inv = 1;
    int v_inv = (~vvvv) & 0x0F;

    if (mm == 1 && x == 0 && b == 0 && w == 0) {
        /* 2-byte VEX (0xC5) */
        me_emit_u8(c, 0xC5);
        me_emit_u8(c, (uint8_t)((r_inv << 7) | (v_inv << 3) | ((l & 1) << 2) | (pp & 3)));
    } else {
        /* 3-byte VEX (0xC4) */
        me_emit_u8(c, 0xC4);
        me_emit_u8(c, (uint8_t)((r_inv << 7) | (x_inv << 6) | (b_inv << 5) | (mm & 0x1F)));
        me_emit_u8(c, (uint8_t)(((w & 1) << 7) | (v_inv << 3) | ((l & 1) << 2) | (pp & 3)));
    }
}

/* EVEX prefix emitter:
 * mm: 1 = 0F, 2 = 0F 38, 3 = 0F 3A
 * pp: 0 = none, 1 = 66, 2 = F3, 3 = F2
 * w:  0 or 1
 * reg: ModRM.reg (dst or src)
 * base_rm: ModRM.rm or memory base
 * vvvv: non-destructive source register (0 if unused)
 * l_prime_l: 0 = 128-bit, 1 = 256-bit, 2 = 512-bit
 * mask: opmask register k0-k7 (0 = k0 / no mask)
 * z: zeroing-masking (0 = merge, 1 = zero)
 */
static inline void x86_evex_ex(ZeroCCCompiler *c, int mm, int pp, int w, int reg, int base_rm, int vvvv, int l_prime_l, int b_flag, int mask, int z) {
    int r = (reg >> 3) & 1;
    int b = (base_rm >> 3) & 1;
    int x = (base_rm >> 4) & 1;  /* EVEX.X: rm bit 4 (register-direct forms); memory bases are GPRs (<16), so this is 0 there */
    int r_prime = (reg >> 4) & 1;
    int v_prime = (vvvv >> 4) & 1;
    int r_inv = r ? 0 : 1;
    int b_inv = b ? 0 : 1;
    int x_inv = x ? 0 : 1;
    int r_prime_inv = r_prime ? 0 : 1;
    int v_prime_inv = v_prime ? 0 : 1;
    int v_inv = (~vvvv) & 0x0F;

    me_emit_u8(c, 0x62);
    me_emit_u8(c, (uint8_t)((r_inv << 7) | (x_inv << 6) | (b_inv << 5) | (r_prime_inv << 4) | (mm & 7)));
    me_emit_u8(c, (uint8_t)(((w & 1) << 7) | (v_inv << 3) | (1 << 2) | (pp & 3)));
    me_emit_u8(c, (uint8_t)(((z & 1) << 7) | ((l_prime_l & 3) << 5) | ((b_flag & 1) << 4) | (v_prime_inv << 3) | (mask & 7)));
}

static inline void x86_evex(ZeroCCCompiler *c, int mm, int pp, int w, int reg, int base_rm, int vvvv, int l_prime_l, int mask, int z) {
    x86_evex_ex(c, mm, pp, w, reg, base_rm, vvvv, l_prime_l, 0, mask, z);
}

/* Emit a 64-bit register-register instruction: REX.W <op...> ModRM(11, reg, rm) */
static inline void x86_rr(ZeroCCCompiler *c, const uint8_t *op, int oplen, int reg, int rm) {
    x86_rex(c, 1, (reg >> 3) & 1, 0, (rm >> 3) & 1);
    for (int i = 0; i < oplen; i++) me_emit_u8(c, op[i]);
    x86_modrm(c, 3, reg, rm);
}

/* Emit a 64-bit register-memory instruction: REX.W <op> ModRM/SIB [base + disp] */
static inline void x86_rm(ZeroCCCompiler *c, uint8_t op, int reg, int base, int32_t disp) {
    x86_rex(c, 1, (reg >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, op);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;          /* [base] (rbp/r13 need a disp) */
    else if (disp >= -128 && disp <= 127)  mod = 1;           /* [base + disp8] */
    else                                   mod = 2;           /* [base + disp32] */
    x86_modrm(c, mod, reg, base);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);           /* SIB: base=rsp/r12, no index */
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
}

/* mov dst, src */
static inline void x86_mov_rr(ZeroCCCompiler *c, int dst, int src) {
    static const uint8_t op[] = {0x89};  /* mov r/m64, r64 */
    if (dst != src) x86_rr(c, op, 1, src, dst);
}

/* dst = dst <op> src for "op r/m64, r64" style ALU instructions (add/sub/and/or/xor) */
static inline void x86_alu(ZeroCCCompiler *c, uint8_t opcode, int dst, int src) {
    x86_rr(c, &opcode, 1, src, dst);
}

/* Three-operand wrapper for commutative ALU ops: dst = src1 <op> src2 */
static inline void x86_alu3_comm(ZeroCCCompiler *c, uint8_t opcode, int dst, int src1, int src2) {
    if (dst == src2) {           /* avoid clobbering src2 with the initial mov */
        int t = src1; src1 = src2; src2 = t;
    }
    x86_mov_rr(c, dst, src1);
    x86_alu(c, opcode, dst, src2);
}

/* Defined in x86_64.c, shared with x86_64_int128_atomic.c */
void x86_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);
void x86_emit_add_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm);
void x86_emit_alu_imm(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm);
void x86_emit_cmp_imm(ZeroCCCompiler *c, int src1, int64_t imm);
bool x86_alu_imm_encodable(ZeroCCCompiler *c, uint16_t op, int64_t imm);
void x86_emit_not(ZeroCCCompiler *c, int dst_reg, int src_reg);

/* Defined in x86_64_int128_atomic.c */
void zero_cc_x86_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void x86_emit_mul128_spilled(ZeroCCCompiler *c, int32_t d_lo, int32_t d_hi,
                             int32_t a_lo, int32_t a_hi, int32_t b_lo, int32_t b_hi);
void x86_emit_mul128_mixed(ZeroCCCompiler *c, int d_mem, int d_lo, int d_hi,
                           int a_mem, int a_lo, int a_hi, int b_mem, int b_lo, int b_hi);
void x86_emit_bin128_sp(ZeroCCCompiler *c, int op, int a_mem, int a_lo, int a_hi,
                        int32_t b_lo, int32_t b_hi, int32_t d_lo, int32_t d_hi);
void x86_emit_add128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_sub128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_mul128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_and128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_or128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_xor128(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
void x86_emit_not128(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
void x86_emit_neg128(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
void x86_emit_mov128(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
void x86_emit_load128(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
void x86_emit_store128(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset);
void x86_emit_zext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void x86_emit_sext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src);
void x86_emit_trunc128_64(ZeroCCCompiler *c, int dst, int s_lo);
void x86_emit_mov128_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);

void x86_emit_atomic_xadd(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void x86_emit_atomic_or(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void x86_emit_atomic_and(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void x86_emit_atomic_xor(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void x86_emit_atomic_cmpxchg(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
void x86_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
void x86_emit_atomic_xchg(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
void x86_emit_mfence(ZeroCCCompiler *c);
void x86_emit_trap(ZeroCCCompiler *c);
void x86_emit_trap_asm(ZeroCCCompiler *c, FILE *out);
void x86_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr, int val, int desired, int width, FILE *out);
void x86_emit_atomic_cmpxchg128(ZeroCCCompiler *c, int dst_lo, int dst_hi, int addr_reg, int exp_lo, int exp_hi, int des_lo, int des_hi, int32_t dst_disp, int32_t addr_disp, int32_t exp_disp, int32_t des_disp);
void x86_emit_atomic_cmpxchg128_asm(ZeroCCCompiler *c, int dst_lo, int dst_hi, int addr_reg, int exp_lo, int exp_hi, int des_lo, int des_hi, int32_t dst_disp, int32_t addr_disp, int32_t exp_disp, int32_t des_disp, FILE *out);
void x86_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg);
void x86_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out);
void x86_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
void x86_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps);

#endif /* ZERO_CC_ISA_X86_64_COMMON_H */
