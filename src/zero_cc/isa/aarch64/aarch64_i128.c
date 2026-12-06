/* AArch64 raw emitters for GNU __int128 ops, split out of aarch64.c */
#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* ---- GNU __int128 (Sprint 109): (lo,hi) GPR-pair decompositions ----
 * On AArch64 a REG_CLASS_GPR128 value always spills (regalloc returns -1)
 * and no current test exercises 128-bit integers on this ISA, so these are
 * best-effort (lo,hi) decompositions built from the 64-bit primitives plus
 * the carry/borrow, multiply-high and sign-extract instructions. Encodings
 * verified against `aarch64-linux-gnu-gcc`: ADC=0x9A000000, SBC=0xDA000000,
 * MUL=0x9B007C00, UMULH=0x9BC07C00, ASR#63=0x937FFC00. */
void aarch64_emit_add128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    /* add dlo, alo, blo with S=1 (0xAB): the plain `add` (0x8B) does NOT set the
     * carry flag, so the following `adc` would read a stale C. The flag-setting
     * form matches what gcc emits as `cmn` before its `adc`. */
    arm64_emit_u32(c, 0xAB000000u | ((blo & 0x1F) << 16) | ((alo & 0x1F) << 5) | (dlo & 0x1F));
    arm64_emit_u32(c, 0x9A000000u | ((bhi & 0x1F) << 16) | ((ahi & 0x1F) << 5) | (dhi & 0x1F)); /* adc dhi, ahi, bhi */
}

void aarch64_emit_sub128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    /* sub dlo, alo, blo with S=1 (0xEB): the plain `sub` (0xCB) does NOT set the
     * carry flag, so the following `sbc` would read a stale C. The flag-setting
     * form (C = NOT-borrow) matches what gcc emits as `cmp` before its `sbc`. */
    arm64_emit_u32(c, 0xEB000000u | ((blo & 0x1F) << 16) | ((alo & 0x1F) << 5) | (dlo & 0x1F));
    arm64_emit_u32(c, 0xDA000000u | ((bhi & 0x1F) << 16) | ((ahi & 0x1F) << 5) | (dhi & 0x1F)); /* sbc dhi, ahi, bhi */
}

void aarch64_emit_mul128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    /* low 128 bits of a 128x128 product:
     * dlo = lo(alo*blo); dhi = hi(alo*blo) + lo(alo*bhi) + lo(ahi*blo). */
    int t1 = BE(c)->scratch_reg1, t2 = BE(c)->scratch_reg2;
    arm64_emit_u32(c, 0x9B007C00u | ((blo & 0x1F) << 16) | ((alo & 0x1F) << 5) | (dlo & 0x1F)); /* mul dlo, alo, blo */
    arm64_emit_u32(c, 0x9BC07C00u | ((blo & 0x1F) << 16) | ((alo & 0x1F) << 5) | (dhi & 0x1F)); /* umulh dhi, alo, blo */
    arm64_emit_u32(c, 0x9B007C00u | ((bhi & 0x1F) << 16) | ((alo & 0x1F) << 5) | (t1 & 0x1F));  /* mul t1, alo, bhi */
    aarch64_emit_add(c, dhi, dhi, t1);
    arm64_emit_u32(c, 0x9B007C00u | ((blo & 0x1F) << 16) | ((ahi & 0x1F) << 5) | (t2 & 0x1F));  /* mul t2, ahi, blo */
    aarch64_emit_add(c, dhi, dhi, t2);
}

void aarch64_emit_mul128_spilled(ZeroCCCompiler *c,
                                        int32_t d_lo, int32_t d_hi,
                                        int32_t a_lo, int32_t a_hi,
                                        int32_t b_lo, int32_t b_hi) {
    /* Spilled MUL128 (Sprint 109): all operands live in frame slots. Uses
     * only the reserved 128-bit scratch pairs (never hold a live value):
     * pair0 (lo,hi) holds the current product, pair1.lo the second factor. */
    int base = zero_cc_frame_base_reg(c);
    int plo = BE(c)->g128_scratch_lo[0], phi = BE(c)->g128_scratch_hi[0];
    int b1lo = BE(c)->g128_scratch_lo[1];
    /* P0 = a_lo * b_lo: phi=P0.hi (umulh FIRST - the following mul overwrites
     * plo, which holds a_lo), plo=P0.lo (mul) */
    BE(c)->core.emit_load(c, plo, base, a_lo);
    BE(c)->core.emit_load(c, b1lo, base, b_lo);
    arm64_emit_u32(c, 0x9BC07C00u | ((b1lo & 0x1F) << 16) | ((plo & 0x1F) << 5) | (phi & 0x1F)); /* umulh phi, plo, b1lo */
    arm64_emit_u32(c, 0x9B007C00u | ((b1lo & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1lo */
    BE(c)->core.emit_store(c, plo, base, d_lo);
    BE(c)->core.emit_store(c, phi, base, d_hi);
    /* P1 = a_lo * b_hi; dhi += P1.lo */
    BE(c)->core.emit_load(c, plo, base, a_lo);
    BE(c)->core.emit_load(c, b1lo, base, b_hi);
    arm64_emit_u32(c, 0x9B007C00u | ((b1lo & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1lo */
    BE(c)->core.emit_load(c, b1lo, base, d_hi);
    aarch64_emit_add(c, b1lo, b1lo, plo);
    BE(c)->core.emit_store(c, b1lo, base, d_hi);
    /* P2 = a_hi * b_lo; dhi += P2.lo */
    BE(c)->core.emit_load(c, plo, base, a_hi);
    BE(c)->core.emit_load(c, b1lo, base, b_lo);
    arm64_emit_u32(c, 0x9B007C00u | ((b1lo & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1lo */
    BE(c)->core.emit_load(c, b1lo, base, d_hi);
    aarch64_emit_add(c, b1lo, b1lo, plo);
    BE(c)->core.emit_store(c, b1lo, base, d_hi);
}

/* MUL128 with an arbitrary mix of register-pair / frame-slot operands
 * (Sprint 109 1-scratch-pair fix). Each of d/a/b is either REG (physical
 * registers) or MEM (frame displacements), per the *_mem flags. Uses only
 * the four reserved 128-bit scratch registers (pair0 = plo/phi, pair1 =
 * b1/hi1); d is written last so d may alias a or b. */
void aarch64_emit_mul128_mixed(ZeroCCCompiler *c,
                                      int d_mem, int d_lo, int d_hi,
                                      int a_mem, int a_lo, int a_hi,
                                      int b_mem, int b_lo, int b_hi) {
    int base = zero_cc_frame_base_reg(c);
    int plo = BE(c)->g128_scratch_lo[0], phi = BE(c)->g128_scratch_hi[0];
    int b1 = BE(c)->g128_scratch_lo[1], b1h = BE(c)->g128_scratch_hi[1];
    /* load a half into a scratch reg (mov if REG, ldr if MEM) */
    #define A_LOAD(reg, home, is_mem) \
        do { if (is_mem) BE(c)->core.emit_load(c, (reg), base, (home)); \
             else aarch64_emit_mov_reg(c, (reg), (home)); } while (0)
    /* P0 = a_lo * b_lo: phi=P0.hi (umulh FIRST - the following mul overwrites
     * plo, which holds a_lo), plo=P0.lo (mul) */
    A_LOAD(plo, a_lo, a_mem);
    A_LOAD(b1, b_lo, b_mem);
    arm64_emit_u32(c, 0x9BC07C00u | ((b1 & 0x1F) << 16) | ((plo & 0x1F) << 5) | (phi & 0x1F)); /* umulh phi, plo, b1 */
    arm64_emit_u32(c, 0x9B007C00u | ((b1 & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1 */
    aarch64_emit_mov_reg(c, b1h, plo);  /* stash P0.lo (plo is reused below) */
    /* P1 = a_lo * b_hi; d_hi += P1.lo */
    A_LOAD(plo, a_lo, a_mem);
    A_LOAD(b1, b_hi, b_mem);
    arm64_emit_u32(c, 0x9B007C00u | ((b1 & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1 */
    if (d_mem) {
        BE(c)->core.emit_load(c, b1, base, d_hi);
        aarch64_emit_add(c, b1, b1, plo);
        BE(c)->core.emit_store(c, b1, base, d_hi);
    } else {
        aarch64_emit_add(c, d_hi, d_hi, plo);
    }
    /* P2 = a_hi * b_lo; d_hi += P2.lo */
    A_LOAD(plo, a_hi, a_mem);
    A_LOAD(b1, b_lo, b_mem);
    arm64_emit_u32(c, 0x9B007C00u | ((b1 & 0x1F) << 16) | ((plo & 0x1F) << 5) | (plo & 0x1F)); /* mul plo, plo, b1 */
    if (d_mem) {
        BE(c)->core.emit_load(c, b1, base, d_hi);
        aarch64_emit_add(c, b1, b1, plo);
        BE(c)->core.emit_store(c, b1, base, d_hi);
    } else {
        aarch64_emit_add(c, d_hi, d_hi, plo);
    }
    /* write d last (d may alias a or b) */
    if (d_mem) {
        BE(c)->core.emit_store(c, b1h, base, d_lo);
        BE(c)->core.emit_store(c, phi, base, d_hi);
    } else {
        aarch64_emit_mov_reg(c, d_lo, b1h);
        aarch64_emit_mov_reg(c, d_hi, phi);
    }
    #undef A_LOAD
}

void aarch64_emit_and128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    aarch64_emit_and(c, dlo, alo, blo); aarch64_emit_and(c, dhi, ahi, bhi);
}

void aarch64_emit_or128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    aarch64_emit_or(c, dlo, alo, blo); aarch64_emit_or(c, dhi, ahi, bhi);
}

void aarch64_emit_xor128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    aarch64_emit_xor(c, dlo, alo, blo); aarch64_emit_xor(c, dhi, ahi, bhi);
}

void aarch64_emit_not128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    aarch64_emit_not(c, dlo, slo); aarch64_emit_not(c, dhi, shi);
}

void aarch64_emit_neg128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    /* -x = 0 - x. low = 0-slo must SET the C flag (borrow) for the high sbc, so
     * use the flag-setting SUBS (0xEB S=1), not plain SUB (0xCB S=0).
     * Extended-register SUBS: Rn = xzr (31), Rm = slo. (The earlier encoding
     * put slo in Rn and nothing in Rm - `subs dlo, slo, xzr` - which computed
     * dlo = slo instead of 0 - slo.) */
    arm64_emit_u32(c, 0xEB000000u | ((slo & 0x1F) << 16) | (31u << 5) | (dlo & 0x1F));        /* subs dlo, xzr, slo (set CF) */
    arm64_emit_u32(c, 0xDA000000u | ((shi & 0x1F) << 16) | (31u << 5) | (dhi & 0x1F)); /* sbc dhi, xzr, shi */
}

void aarch64_emit_mov128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    aarch64_emit_mov_reg(c, dlo, slo); aarch64_emit_mov_reg(c, dhi, shi);
}

void aarch64_emit_load128(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset) {
    /* Aliasing: if dlo == base, load the hi half first (see x86 note); the
     * self-referential lo load `ldr dlo, [base]` is safe on AArch64. */
    if (dlo == base) {
        aarch64_emit_load(c, dhi, base, offset + 8);
        aarch64_emit_load(c, dlo, base, offset);
    } else {
        aarch64_emit_load(c, dlo, base, offset);
        aarch64_emit_load(c, dhi, base, offset + 8);
    }
}

void aarch64_emit_store128(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset) {
    aarch64_emit_store(c, slo, base, offset);
    aarch64_emit_store(c, shi, base, offset + 8);
}

void aarch64_emit_zext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    aarch64_emit_mov_reg(c, dlo, src);
    aarch64_emit_mov_imm(c, dhi, 0);
}

void aarch64_emit_sext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    aarch64_emit_mov_reg(c, dlo, src);
    arm64_emit_u32(c, 0x937FFC00u | ((src & 0x1F) << 5) | (dhi & 0x1F));  /* asr dhi, src, #63 */
}

void aarch64_emit_trunc128_64(ZeroCCCompiler *c, int dst, int slo) {
    aarch64_emit_mov_reg(c, dst, slo);
}

void aarch64_emit_mov128_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm) {
    aarch64_emit_mov_imm(c, dlo, imm);
    aarch64_emit_mov_imm(c, dhi, 0);
}
