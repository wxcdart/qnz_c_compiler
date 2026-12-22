/* AArch64 raw scalar FP emitters, split out of aarch64.c */
#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* Floating point operations */
void aarch64_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* ldr dX, [base, #offset] - scalar double-precision load
     * For positive 8-byte aligned offsets (0 to 4095): use LDR (scaled by 8)
     * For negative offsets (-256 to 255): use LDUR (unscaled)
     */
    if (offset >= 0 && offset <= 4095 && (offset % 8) == 0) {
        /* LDR D (scaled): 0xFD400000 | ((offset/8) << 10) | (base << 5) | dst */
        arm64_emit_u32(c, 0xFD400000 | (((offset / 8) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* LDUR D (unscaled): 0xFC400000 | (imm9<<12) | (base<<5) | dst */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xFC400000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        /* Large offset: LDR D (register) [base, x16] (X31=SP is legal in
         * this addressing mode; register ADD cannot use SP). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xFC606800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
}

void aarch64_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    /* str dX, [base, #offset] - scalar double-precision store
     * For positive 8-byte aligned offsets (0 to 4095): use STR (scaled by 8)
     * For negative offsets (-256 to 255): use STUR (unscaled)
     */
    if (offset >= 0 && offset <= 4095 && (offset % 8) == 0) {
        /* STR D (scaled): 0xFD000000 | ((offset/8) << 10) | (base << 5) | src */
        arm64_emit_u32(c, 0xFD000000 | (((offset / 8) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* STUR D (unscaled): 0xFC000000 | (imm9<<12) | (base<<5) | src */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xFC000000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else {
        /* Large offset: STR D (register) [base, x16] (see aarch64_emit_load). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xFC206800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    }
}

void aarch64_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset) {
    int tmp = 16;  /* x16 */
    arm64_emit_u32(c, 0x90000000u | (uint32_t)tmp);  /* adrp x16, 0 */
    size_t patch_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x91000000u | ((uint32_t)tmp << 5) | (uint32_t)tmp);  /* add x16, x16, 0 */
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = tmp;
        c->out.str_reloc_count++;
    }
    arm64_emit_u32(c, 0xFD400200 | (dst_reg & 0x1F));  /* ldr d_dst, [x16] */
}

void aarch64_emit_load_single_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    if (offset >= 0 && offset <= 4095 && (offset % 4) == 0) {
        arm64_emit_u32(c, 0xBD400000 | (((offset / 4) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xBC400000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        /* Large offset: LDR S (register) [base, x16] (X31=SP is legal in
         * this addressing mode; register ADD cannot use SP). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xBC606800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
    /* Widen single to double: fcvt d<dst>, s<dst> */
    arm64_emit_u32(c, 0x1E22C000 | ((dst_reg & 0x1F) << 5) | (dst_reg & 0x1F));
}

void aarch64_emit_store_single_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    int tmp_fp = 16;  /* s16 */
    arm64_emit_u32(c, 0x1E624000 | ((src_reg & 0x1F) << 5) | tmp_fp);  /* fcvt s16, d<src> */
    if (offset >= 0 && offset <= 4095 && (offset % 4) == 0) {
        arm64_emit_u32(c, 0xBD000000 | (((offset / 4) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | tmp_fp);
    } else if (offset >= -256 && offset <= 255) {
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xBC000000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | tmp_fp);
    } else {
        /* Large offset: STR S (register) [base, x16] (see aarch64_emit_load). */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xBC206800u | (16u << 16) | ((base_reg & 0x1F) << 5) | tmp_fp);
    }
}

/* LDR S without the trailing fcvt widen. */
void aarch64_emit_load_single_fp_raw(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    if (offset >= 0 && offset <= 4095 && (offset % 4) == 0) {
        arm64_emit_u32(c, 0xBD400000 | (((offset / 4) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xBC400000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    } else {
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xBC606800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (dst_reg & 0x1F));
    }
}

/* STR S without the leading fcvt narrow (stores the register's low 32). */
void aarch64_emit_store_single_fp_raw(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    if (offset >= 0 && offset <= 4095 && (offset % 4) == 0) {
        arm64_emit_u32(c, 0xBD000000 | (((offset / 4) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0xBC000000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else {
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0xBC206800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    }
}

/* STR/STUR H - store the low 16 bits of an FP register (the _Float16
 * param-save form, cond 5). Encodings verified against GNU as:
 * str h0, [x29, #6] = 0x7D000FA0; stur h0, [x29, #-4] = 0x7C1FC3A0. */
void aarch64_emit_store_half_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    if (offset >= 0 && offset <= 8190 && (offset % 2) == 0) {
        /* STR H (scaled by 2): 0x7D000000 | ((offset/2) << 10) | (base << 5) | src */
        arm64_emit_u32(c, 0x7D000000 | (((offset / 2) & 0xFFF) << 10) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* STUR H (unscaled): 0x7C000000 | (imm9 << 12) | (base << 5) | src */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0x7C000000 | (imm9 << 12) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    } else {
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0x7C206800u | (16u << 16) | ((base_reg & 0x1F) << 5) | (src_reg & 0x1F));
    }
}

/* fcvt s<dst>, d<src> - model double -> ABI float (in-register narrow). */
void aarch64_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src) {
    arm64_emit_u32(c, 0x1E624000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fadd dD, dN, dM - scalar double-precision */
    arm64_emit_u32(c, 0x1E602800 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fsub dD, dN, dM - scalar double-precision */
    arm64_emit_u32(c, 0x1E603800 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fmul dD, dN, dM - scalar double-precision */
    arm64_emit_u32(c, 0x1E600800 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fdiv dD, dN, dM - scalar double-precision */
    arm64_emit_u32(c, 0x1E601800 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_neg(ZeroCCCompiler *c, int dst, int src) {
    /* fneg dD, dN - scalar double-precision */
    arm64_emit_u32(c, 0x1E614000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src) {
    /* fcvt d<dst>, s<src> - widen single to double (GNU vector per-lane) */
    arm64_emit_u32(c, 0x1E22C000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_cvtsd2ss(ZeroCCCompiler *c, int dst, int src) {
    /* fcvt s<dst>, d<src> - narrow double to single (GNU vector per-lane) */
    arm64_emit_u32(c, 0x1E624000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* scvtf s<dst>, w<src> */
    arm64_emit_u32(c, 0x1E220000 | ((int_src & 0x1F) << 5) | (fp_dst & 0x1F));
}

void aarch64_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2) {
    aarch64_last_cmp_fp = 1;
    /* fcmpe dN, dM - scalar double-precision (signaling NaN compare)
     * fcmpe raises Invalid Operation for QNaN, setting V=1 on unordered.
     * This enables IEEE-correct condition codes (mi/ls/gt/ge) for FP.
     * Base is 0x1E602000 (fcmpe d0,d0) - the Rm (second operand) field
     * is bits 16-19 and must NOT be preset: with 0x1E612000, a src2 of 0
     * (or any even reg) silently compared against the wrong register
     * (c-torture/isa_qemu 07_float cvti clamp regression). */
    arm64_emit_u32(c, 0x1E602000 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5));
}

void aarch64_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src) {
    /* fcvtzs x<dst>, d<src> (convert double to 64-bit signed int) */
    arm64_emit_u32(c, 0x9E780000 | ((fp_src & 0x1F) << 5) | (int_dst & 0x1F));
}

void aarch64_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* scvtf d<dst>, x<src> (convert 64-bit signed int to double) */
    arm64_emit_u32(c, 0x9E620000 | ((int_src & 0x1F) << 5) | (fp_dst & 0x1F));
}

/* _Float16 bits (low 16 of a GPR) -> double, native FCVT (exact).
 * fmov s<dst>, w<src> parks the bits in the low half of the FP
 * register (fcvt from H reads only the low 16), then fcvt d<dst>,
 * h<dst>. Encodings verified against GNU as: fmov s4, w6 = 0x1E2700C4;
 * fcvt d3, h5 = 0x1EE2C0A3. */
void aarch64_emit_fp_cvth2d(ZeroCCCompiler *c, int fp_dst, int int_src) {
    arm64_emit_u32(c, 0x1E270000 | ((int_src & 0x1F) << 5) | (fp_dst & 0x1F));
    arm64_emit_u32(c, 0x1EE2C000 | ((fp_dst & 0x1F) << 5) | (fp_dst & 0x1F));
}

/* double -> _Float16 bits (into a GPR), native FCVT: single rounding,
 * round-to-nearest-even - exactly what gcc emits. fcvt h15, d<src>
 * (fp_scratch_reg1) then fmov w<dst>, s<scratch> reads the low 32 (the half
 * pattern sits in the low 16). fcvt h7, d2 = 0x1E63C047;
 * fmov w9, s1 = 0x1E260029. */
void aarch64_emit_fp_cvtd2h(ZeroCCCompiler *c, int int_dst, int fp_src) {
    int scr = BE(c)->fp_scratch_reg1;
    arm64_emit_u32(c, 0x1E63C000 | ((fp_src & 0x1F) << 5) | (scr & 0x1F));
    arm64_emit_u32(c, 0x1E260000 | ((scr & 0x1F) << 5) | (int_dst & 0x1F));
}

void aarch64_emit_fp_mov(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    /* fmov dD, dN - scalar double-precision move */
    arm64_emit_u32(c, 0x1E604000 | ((src & 0x1F) << 5) | (dst & 0x1F));
}
