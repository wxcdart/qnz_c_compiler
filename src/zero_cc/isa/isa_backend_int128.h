#ifndef ZERO_CC_ISA_BACKEND_INT128_H
#define ZERO_CC_ISA_BACKEND_INT128_H

/* ZeroCCBackendInt128: optional ISA extension vtable (split from isa_backend.h). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"

typedef struct ZeroCCBackendInt128 {

    /* GNU __int128 (Sprint 109): 128-bit integer ops on a (lo,hi) GPR pair.
     * NULL on backends that do not implement __int128 (the lowering rejects
     * 128-bit codegen on those targets). x86-64 only for now. */
    void (*emit_add128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_sub128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mul128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    /* MUL128 with dst AND both sources spilled (Sprint 109): compute the low
     * 128 bits of a*b directly between frame slots, reading/writing memory
     * throughout. Required because MUL128 writes d partway through the
     * sequence (so d may not alias a source half) and on ISAs with a single
     * 128-bit scratch pair (x86-64) no register pair remains for the third
     * value. Implementations must use only the working registers reserved
     * around OP_MUL128 by the VREG_0/VREG_2 pseudo-intervals (rax/rdx on
     * x86-64, x0/x1 on aarch64, a0/a1 on riscv64). Offsets are frame-relative
     * (already frame-disp adjusted). NULL where unsupported. */
    void (*emit_mul128_spilled)(ZeroCCCompiler *c,
                                int32_t d_lo_off, int32_t d_hi_off,
                                int32_t a_lo_off, int32_t a_hi_off,
                                int32_t b_lo_off, int32_t b_hi_off);
    /* MUL128 with a MIX of register-pair and frame-slot operands (Sprint 109
     * 1-scratch-pair fix): needed when exactly one or two of (d, a, b) are
     * spilled and the ISA has a single 128-bit scratch pair. Each operand is
     * either REG (physical register pair in *_lo / *_hi) or MEM (frame-relative
     * displacements of the lo/hi slots), selected by the *_mem flags. */
    void (*emit_mul128_mixed)(ZeroCCCompiler *c,
                              int d_mem, int d_lo, int d_hi,
                              int a_mem, int a_lo, int a_hi,
                              int b_mem, int b_lo, int b_hi);
    /* ADD128/SUB128/AND128/OR128/XOR128 with src2 AND dst in frame slots,
     * src1 register-resident or spilled (Sprint 109 1-scratch-pair fix):
     * d = a OP b computed through a single working register (rax on
     * x86-64), b and d read/written directly from frame slots. The x86-64
     * register-form emits are two-step (`mov d, a; alu d, b`), which is NOT
     * d==b alias-safe, so the spilled-dst + spilled-src2 combination cannot
     * reuse a scratch pair in place. a_mem selects a's home (0: physical
     * registers in a_lo/a_hi; 1: frame displacements). The b/d offsets are
     * frame displacements. NULL where the backend's two scratch pairs already
     * cover these cases. */
    void (*emit_bin128_sp)(ZeroCCCompiler *c, int op, int a_mem,
                           int a_lo, int a_hi,
                           int32_t b_lo, int32_t b_hi,
                           int32_t d_lo, int32_t d_hi);
    /* Same as emit_bin128_sp for the -S assembly-text path (Sprint 109). */
    void (*emit_bin128_sp_asm)(ZeroCCCompiler *c, int op, int a_mem,
                               int a_lo, int a_hi,
                               int32_t b_lo, int32_t b_hi,
                               int32_t d_lo, int32_t d_hi, FILE *out);
    /* -S twin of emit_mul128_mixed (Sprint 109): reg/mem per operand. */
    void (*emit_mul128_mixed_asm)(ZeroCCCompiler *c,
                                  int d_mem, int d_lo, int d_hi,
                                  int a_mem, int a_lo, int a_hi,
                                  int b_mem, int b_lo, int b_hi, FILE *out);
    void (*emit_and128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_or128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_xor128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_not128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_neg128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_shl128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_shr128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_sar128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_cmp128)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_load128)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
    void (*emit_store128)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset);
    void (*emit_zext64_128)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_sext64_128)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_trunc128_64)(ZeroCCCompiler *c, int dst, int s_lo);

    /* Sprint 170 (rv32 i64): 64-bit integer ops on a (lo,hi) pair of 32-bit
     * GPRs. Emitted only for --target riscv32; on the 64-bit ISAs width-8
     * values stay single-register and these are NULL. The pair emitters must
     * be alias-safe for d==a and d==b (in-place compound ops) and may use
     * only the reserved t0/t2/t5 scratch (never an allocatable register).
     * DIV64/MOD64/UDIV64/UMOD64 are Phase 3 (libgcc __divdi3/__moddi3/...); they
     * are NULL until then and the lowering keeps the pre-Sprint-170 path. */
    void (*emit_add64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_sub64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mul64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_and64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_or64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_xor64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_not64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_neg64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_shl64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    void (*emit_shr64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    void (*emit_sar64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    /* CMP64: record the (lo,hi) operand pairs for flag re-materialization by
     * emit_cond_set / the jcond family (RISC-V has no flags register). */
    void (*emit_cmp64)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mov64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_load64)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
    void (*emit_store64)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset);
    void (*emit_zext32_64)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_sext32_64)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_trunc64_32)(ZeroCCCompiler *c, int dst, int s_lo, int s_hi);
    void (*emit_mov64_imm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);
    void (*emit_div64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mod64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_udiv64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_umod64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);

    /* Sprint 170 (rv32 i64) -S (assembly-text) counterparts of the pair
     * emitters above; NULL on backends without rv32 64-bit support. */
    void (*emit_add64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_sub64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mul64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_and64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_or64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_xor64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_not64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_neg64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_shl64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_shr64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_sar64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_cmp64_asm)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mov64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_load64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
    void (*emit_store64_asm)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset, FILE *out);
    void (*emit_zext32_64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_sext32_64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_trunc64_32_asm)(ZeroCCCompiler *c, int dst, int s_lo, int s_hi, FILE *out);
    void (*emit_mov64_imm_asm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
    void (*emit_div64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mod64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_udiv64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_umod64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);

    /* GNU __int128 -S (assembly-text) counterparts of the MC emitters above.
     * NULL on backends without 128-bit support; asm_emitter.c dispatches the
     * OP_*128 ops through these so `zerocc -S` emits real code instead of the
     * `# UNKNOWN` fallback (Sprint 109 128-bit ALU fix). */
    void (*emit_add128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_sub128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mul128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    /* ASM-text version of emit_mul128_spilled (Sprint 109). */
    void (*emit_mul128_spilled_asm)(ZeroCCCompiler *c,
                                    int32_t d_lo_off, int32_t d_hi_off,
                                    int32_t a_lo_off, int32_t a_hi_off,
                                    int32_t b_lo_off, int32_t b_hi_off, FILE *out);
    void (*emit_and128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_or128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_xor128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_not128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_neg128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_load128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
    void (*emit_store128_asm)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset, FILE *out);
    void (*emit_trunc128_64_asm)(ZeroCCCompiler *c, int dst, int s_lo, FILE *out);
    /* Sprint 174 (rv32 i64 Phase 4): 64-bit pair signed overflow checks on rv32. */
    void (*emit_ovf_trap64)(ZeroCCCompiler *c, int rlo, int rhi, int alo, int ahi, int blo, int bhi, int width, int op);
    void (*emit_ovf_trap64_asm)(ZeroCCCompiler *c, int rlo, int rhi, int alo, int ahi, int blo, int bhi, int width, int op, FILE *out);
} ZeroCCBackendInt128;

#endif
