/* AArch64 raw emitters for NEON (128-bit), SVE and 128-bit vector helpers, split out of aarch64.c */
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* Structured byte lanes require no extra alignment. x16/x17 and x15 are
 * existing GPR scratch, and the producer reserves the caller-saved v31. */
void aarch64_emit_loop_idiom(ZeroCCCompiler *c, int dst, int src, uint64_t bytes, uint8_t fill) {
    arm64_emit_u32(c, 0xaa0003f0u | ((uint32_t)dst << 16)); /* mov x16, dst */
    if (src >= 0) arm64_emit_u32(c, 0xaa0003f1u | ((uint32_t)src << 16));
    else arm64_emit_u32(c, 0x4f00e400u | ((fill & 0xe0u) << 11) |
                         ((fill & 0x1fu) << 5) | ZC_AARCH64_IDIOM_VEC);
    aarch64_emit_mov_imm(c, 15, bytes / 16);
    if (src >= 0) arm64_emit_u32(c, 0x4cdf7220u | ZC_AARCH64_IDIOM_VEC); /* ld1, post +16 */
    arm64_emit_u32(c, 0x4c9f7200u | ZC_AARCH64_IDIOM_VEC); /* st1, post +16 */
    arm64_emit_u32(c, 0xd10005efu); /* sub x15, x15, #1, preserve flags */
    arm64_emit_u32(c, src >= 0 ? 0xb5ffffafu : 0xb5ffffcfu); /* cbnz x15, loop */
}

void aarch64_emit_read_fpcr(ZeroCCCompiler *c, int dst) {
    arm64_emit_u32(c, 0xd53b4400u | (dst & 31));  /* mrs xD, fpcr */
}

/* Structured element accesses retain the original 8-byte alignment even
 * when either row begins eight bytes off a 16-byte boundary. */
void aarch64_emit_ld1_f64x2(ZeroCCCompiler *c, int dst, int base, bool replicate) {
    uint32_t op = replicate ? 0x4d40cc00u : 0x4c407c00u;
    arm64_emit_u32(c, op | ((base & 31) << 5) | (dst & 31));
}

void aarch64_emit_st1_f64x2(ZeroCCCompiler *c, int src, int base) {
    arm64_emit_u32(c, 0x4c007c00u | ((base & 31) << 5) | (src & 31));
}

void aarch64_emit_vload(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    /* 128-bit vector load (LDR Q / LDUR Q) */
    if (offset >= 0 && offset <= 65520 && (offset % 16) == 0) {
        /* Scaled 12-bit unsigned immediate (offset/16) */
        arm64_emit_u32(c, 0x3DC00000 | (((offset / 16) & 0xFFF) << 10) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* Unscaled 9-bit signed immediate */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0x3CC00000 | (imm9 << 12) | ((base & 0x1F) << 5) | (dst & 0x1F));
    } else {
        /* Large or unaligned offset: compute address with scratch x16 */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0x3CE06800u | (16u << 16) | ((base & 0x1F) << 5) | (dst & 0x1F));
    }
}

void aarch64_emit_vstore(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    /* 128-bit vector store (STR Q / STUR Q) */
    if (offset >= 0 && offset <= 65520 && (offset % 16) == 0) {
        /* Scaled 12-bit unsigned immediate (offset/16) */
        arm64_emit_u32(c, 0x3D800000 | (((offset / 16) & 0xFFF) << 10) | ((base & 0x1F) << 5) | (src & 0x1F));
    } else if (offset >= -256 && offset <= 255) {
        /* Unscaled 9-bit signed immediate */
        uint32_t imm9 = ((uint32_t)offset) & 0x1FF;
        arm64_emit_u32(c, 0x3C800000 | (imm9 << 12) | ((base & 0x1F) << 5) | (src & 0x1F));
    } else {
        /* Large or unaligned offset: compute address with scratch x16 */
        aarch64_emit_mov_imm(c, 16, offset);
        arm64_emit_u32(c, 0x3CA06800u | (16u << 16) | ((base & 0x1F) << 5) | (src & 0x1F));
    }
}

void aarch64_emit_vaddps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fadd v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x4E20D400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vsubps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fsub v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x4EA0D400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vmulps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fmul v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x6E20DC00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vdivps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fdiv v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x6E20FC00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vaddpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fadd v<dst>.2d, v<src1>.2d, v<src2>.2d */
    arm64_emit_u32(c, 0x4E60D400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vsubpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fsub v<dst>.2d, v<src1>.2d, v<src2>.2d */
    arm64_emit_u32(c, 0x4EE0D400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vmulpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fmul v<dst>.2d, v<src1>.2d, v<src2>.2d */
    arm64_emit_u32(c, 0x6E60DC00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vdivpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* fdiv v<dst>.2d, v<src1>.2d, v<src2>.2d */
    arm64_emit_u32(c, 0x6E60FC00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpaddb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* add v<dst>.16b, v<src1>.16b, v<src2>.16b */
    arm64_emit_u32(c, 0x4E208400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpsubb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* sub v<dst>.16b, v<src1>.16b, v<src2>.16b */
    arm64_emit_u32(c, 0x6E208400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpaddw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* add v<dst>.8h, v<src1>.8h, v<src2>.8h */
    arm64_emit_u32(c, 0x4E608400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpsubw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* sub v<dst>.8h, v<src1>.8h, v<src2>.8h */
    arm64_emit_u32(c, 0x6E608400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpmullw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* mul v<dst>.8h, v<src1>.8h, v<src2>.8h */
    arm64_emit_u32(c, 0x4E609C00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpaddd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* add v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x4EA08400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpsubd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* sub v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x6EA08400 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vpmulld(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* mul v<dst>.4s, v<src1>.4s, v<src2>.4s */
    arm64_emit_u32(c, 0x4EA09C00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vmovaps(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    /* orr v<dst>.16b, v<src>.16b, v<src>.16b */
    arm64_emit_u32(c, 0x4EA01C00 | ((src & 0x1F) << 16) | ((src & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vandps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* and v<dst>.16b, v<src1>.16b, v<src2>.16b */
    arm64_emit_u32(c, 0x4E201C00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* orr v<dst>.16b, v<src1>.16b, v<src2>.16b */
    arm64_emit_u32(c, 0x4EA01C00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

void aarch64_emit_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* eor v<dst>.16b, v<src1>.16b, v<src2>.16b */
    arm64_emit_u32(c, 0x6E201C00 | ((src2 & 0x1F) << 16) | ((src1 & 0x1F) << 5) | (dst & 0x1F));
}

/* =========================================================================
 * ARM SVE Scalable Vector Extension Raw Machine Code Emitters (Sprint 203)
 * ========================================================================= */

void aarch64_emit_sve_ptrue(ZeroCCCompiler *c, int pd, int esz, int pat) {
    uint32_t p = (pat ? pat : 31) & 0x1F;
    arm64_emit_u32(c, 0x2518e3e0 | ((esz & 3) << 22) | (p << 5) | ((uint32_t)pd & 0xF));
}

void aarch64_emit_sve_pfalse(ZeroCCCompiler *c, int pd) {
    arm64_emit_u32(c, 0x2518e400 | ((uint32_t)pd & 0xF));
}

/* STR/LDR Pt,[Xn]: SVE predicate spill and fill. */
void aarch64_emit_sve_pstr(ZeroCCCompiler *c, int pn, int base) { arm64_emit_u32(c, 0xe5800000 | ((uint32_t)(base & 0x1F) << 5) | ((uint32_t)pn & 0xF)); }
void aarch64_emit_sve_pldr(ZeroCCCompiler *c, int pn, int base) { arm64_emit_u32(c, 0x85800000 | ((uint32_t)(base & 0x1F) << 5) | ((uint32_t)pn & 0xF)); }

void aarch64_emit_sve_whilelt(ZeroCCCompiler *c, int pd, int esz, int kind, int opw, int r1, int r2) {
    /* kind: 0 lt, 1 le, 2 gt, 3 ge, 4 lo, 5 ls, 6 hi, 7 hs. gt/ge/hi/hs
     * emit NOT of le/lt/ls/lo under all-true P0 (lowering guarantees it).
     * opw: 2 = 32-bit (W) operands, 3 = 64-bit (X, sf bit). */
    int invert = (kind == 2 || kind == 3 || kind == 6 || kind == 7);
    int hw = (kind == 2) ? 1 : (kind == 3) ? 0 : (kind == 6) ? 5 : (kind == 7) ? 4 : kind;
    uint32_t base = (hw == 1) ? 0x25200410u : (hw == 4) ? 0x25200c00u :
                    (hw == 5) ? 0x25200c10u : 0x25200400u;
    arm64_emit_u32(c, base | ((esz & 3) << 22) | ((opw == 3 ? 1u : 0u) << 12) |
                   ((r2 & 0x1F) << 16) | ((r1 & 0x1F) << 5) | ((uint32_t)pd & 0xF));
    if (invert) {
        arm64_emit_u32(c, 0x25004200u | (((uint32_t)pd & 0xF) << 5) | ((uint32_t)pd & 0xF));
    }
}

void aarch64_emit_sve_cnt(ZeroCCCompiler *c, int rd, int esz, int pat) {
    uint32_t p = (pat ? pat : 31) & 0x1F;
    arm64_emit_u32(c, 0x0420e3e0 | ((esz & 3) << 22) | (p << 5) | (rd & 0x1F));
}

void aarch64_emit_sve_ld1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz) {
    uint32_t base_enc = (esz == 0) ? 0xa400a000 : (esz == 1 ? 0xa4a0a000 : (esz == 2 ? 0xa540a000 : 0xa5e0a000));
    arm64_emit_u32(c, base_enc | (((uint32_t)offset & 0xF) << 16) | (((uint32_t)pg & 7) << 10) | ((base & 0x1F) << 5) | (zt & 0x1F));
}

void aarch64_emit_sve_st1(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz) {
    uint32_t base_enc = (esz == 0) ? 0xe400e000 : (esz == 1 ? 0xe4a0e000 : (esz == 2 ? 0xe540e000 : 0xe5e0e000));
    arm64_emit_u32(c, base_enc | (((uint32_t)offset & 0xF) << 16) | (((uint32_t)pg & 7) << 10) | ((base & 0x1F) << 5) | (zt & 0x1F));
}

/* Sprint 680: widening contiguous load into dword lanes under the
 * whilelt predicate (esz_sign = esz | sign<<8, esz 1 or 2). Bases
 * assembler-verified: ld1b/ld1sb/ld1h/ld1sh {z.s}, p0/z, [x]. */
void aarch64_emit_sve_ld1_widen(ZeroCCCompiler *c, int zt, int pg, int base, int esz_sign) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    uint32_t base_enc = (esz == 2) ? (sign ? 0xa520a000u : 0xa4c0a000u)
                                   : (sign ? 0xa5a0a000u : 0xa440a000u);
    arm64_emit_u32(c, base_enc | (((uint32_t)pg & 7) << 10) | ((base & 0x1F) << 5) | (zt & 0x1F));
}

/* Sprint 680: narrowing contiguous store of the low esz bytes of each
 * dword lane (st1b/st1h {z.s}, p0, [x]). */
void aarch64_emit_sve_st1_narrow(ZeroCCCompiler *c, int zt, int pg, int base, int esz) {
    uint32_t base_enc = (esz == 2) ? 0xe4c0e000u : 0xe440e000u;
    arm64_emit_u32(c, base_enc | (((uint32_t)pg & 7) << 10) | ((base & 0x1F) << 5) | (zt & 0x1F));
}

void aarch64_emit_sve_add(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp) {
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
    if (is_fp) {
        arm64_emit_u32(c, 0x65008000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    } else {
        arm64_emit_u32(c, 0x04000000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    }
}

void aarch64_emit_sve_sub(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp) {
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
    if (is_fp) {
        arm64_emit_u32(c, 0x65018000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    } else {
        arm64_emit_u32(c, 0x04010000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    }
}

void aarch64_emit_sve_mul(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp) {
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
    if (is_fp) {
        arm64_emit_u32(c, 0x65028000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    } else {
        arm64_emit_u32(c, 0x04100000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    }
}

void aarch64_emit_sve_div(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp) {
    (void)is_fp;
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
    arm64_emit_u32(c, 0x650d8000 | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
}

/* Predicated logicals are merging-only (/m, destructive): the lowering zeroing-loads
 * the first operand for _z/_x. Unpredicated form (autovectorizer, predicated == 0)
 * keeps the Sprint 203 encoding. Bases assembler-verified (Sprint 578). */
static void aarch64_emit_sve_logic(ZeroCCCompiler *c, uint32_t pred_base, uint32_t unpred_base,
                                   int zd, int pg, int zn, int zm, int esz, int predicated) {
    if (!predicated) {
        arm64_emit_u32(c, unpred_base | ((zm & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
        return;
    }
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
    arm64_emit_u32(c, pred_base | ((esz & 3) << 22) | ((pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
}

void aarch64_emit_sve_and(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated) {
    aarch64_emit_sve_logic(c, 0x041a0000u, 0x04203000u, zd, pg, zn, zm, esz, predicated);
}

void aarch64_emit_sve_orr(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated) {
    aarch64_emit_sve_logic(c, 0x04180000u, 0x04603000u, zd, pg, zn, zm, esz, predicated);
}

void aarch64_emit_sve_eor(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated) {
    aarch64_emit_sve_logic(c, 0x04190000u, 0x04a03000u, zd, pg, zn, zm, esz, predicated);
}

void aarch64_emit_sve_bic(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int predicated) {
    aarch64_emit_sve_logic(c, 0x041b0000u, 0x04a03000u, zd, pg, zn, zm, esz, predicated);
}

void aarch64_emit_sve_sel(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz) {
    arm64_emit_u32(c, 0x0520c000u | ((esz & 3) << 22) | ((zm & 0x1F) << 16) |
                   ((pg & 7) << 10) | ((zn & 0x1F) << 5) | (zd & 0x1F));
}

void aarch64_emit_sve_cmp(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, int is_unsigned) {
    /* cond: 0 eq, 1 gt, 2 ne, 3 ge, 4 lt, 5 le; lt/le swap operands onto gt/ge
     * (hi/hs for unsigned). Bases assembler-verified (Sprint 578). */
    uint32_t pp = (((uint32_t)pg & 7) << 10) | ((uint32_t)pd & 0xF);
    int first = zn, second = zm;
    if (cond == 4 || cond == 5) { first = zm; second = zn; cond = (cond == 4) ? 1 : 3; }
    if (is_fp) {
        uint32_t op = (cond == 1) ? 0x65804010u : (cond == 3) ? 0x65804000u :
                      (cond == 2) ? 0x65806010u : 0x65806000u;
        arm64_emit_u32(c, op | pp | ((esz == 3 ? 1 : 0) << 22) | ((second & 0x1F) << 16) | ((first & 0x1F) << 5));
    } else if (is_unsigned) {
        uint32_t op = (cond == 1) ? 0x24000010u : (cond == 3) ? 0x24000000u :
                      (cond == 2) ? 0x2400a010u : 0x2400a000u;
        arm64_emit_u32(c, op | pp | ((esz & 3) << 22) | ((second & 0x1F) << 16) | ((first & 0x1F) << 5));
    } else {
        uint32_t op = (cond == 1) ? 0x24008010u : (cond == 3) ? 0x24008000u :
                      (cond == 2) ? 0x2400a010u : 0x2400a000u;
        arm64_emit_u32(c, op | pp | ((esz & 3) << 22) | ((second & 0x1F) << 16) | ((first & 0x1F) << 5));
    }
}

void aarch64_emit_sve_addv(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, int is_unsigned) {
    const uint32_t pgb = ((uint32_t)pg & 7) << 10;
    if (is_fp) {
        arm64_emit_u32(c, 0x65802000 | pgb | ((esz == 3 ? 1 : 0) << 22) | ((zn & 0x1F) << 5) | (zd & 0x1F));
        if (esz != 3) {
            arm64_emit_u32(c, 0x1E22C000 | ((zd & 0x1F) << 5) | (zd & 0x1F));
        }
    } else {
        /* SADDV widens s8/s16/s32 into D; no .d form exists, so s64 sums use
         * UADDV (identical bit pattern). UADDV covers every unsigned width. */
        uint32_t base = (is_unsigned || esz == 3) ? 0x04012000u : 0x04002000u;
        arm64_emit_u32(c, base | pgb | ((esz & 3) << 22) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
}

/* kind: 0 smaxv, 1 sminv, 2 umaxv, 3 uminv, 4 fmaxv, 5 fminv. */
void aarch64_emit_sve_red(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind) {
    static const uint32_t base[6] = {0x04082000u, 0x040a2000u, 0x04092000u,
                                     0x040b2000u, 0x65862000u, 0x65872000u};
    uint32_t sz = (kind >= 4) ? ((esz == 3 ? 1u : 0u) << 22) : ((uint32_t)(esz & 3) << 22);
    arm64_emit_u32(c, base[kind] | sz | (((uint32_t)pg & 7) << 10) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    if (kind >= 4 && esz != 3) {
        arm64_emit_u32(c, 0x1E22C000 | ((zd & 0x1F) << 5) | (zd & 0x1F));
    }
}

void aarch64_emit_sve_qadd(ZeroCCCompiler *c, int zd, int zn, int zm, int esz) {
    arm64_emit_u32(c, 0x04a01000 | ((esz & 3) << 22) | ((zm & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
}

void aarch64_emit_sve_qsub(ZeroCCCompiler *c, int zd, int zn, int zm, int esz) {
    arm64_emit_u32(c, 0x04a01800 | ((esz & 3) << 22) | ((zm & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
}

/* Sprint 580 core math. Predicated binary forms are destructive (Zd == Zn):
 * copy Zn into Zd first, then the merging op keeps inactive lanes from Zd,
 * which the lowering zeroing-loads for _z/_x. Bases assembler-verified. */
static void aarch64_sve_copy_zn(ZeroCCCompiler *c, int zd, int zn) {
    if (zd != zn) {
        arm64_emit_u32(c, 0x04603000 | ((zn & 0x1F) << 16) | ((zn & 0x1F) << 5) | (zd & 0x1F));
    }
}

static void aarch64_emit_sve_bin_pred(ZeroCCCompiler *c, uint32_t base, int zd, int pg,
                                      int zn, int zm, int esz) {
    aarch64_sve_copy_zn(c, zd, zn);
    arm64_emit_u32(c, base | ((uint32_t)(esz & 3) << 22) | (((uint32_t)pg & 7) << 10) |
                   ((zm & 0x1F) << 5) | (zd & 0x1F));
}

/* kind: 0 lsl, 1 lsr, 2 asr; +4 wide (shift operand .d lanes). */
void aarch64_emit_sve_shift(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind) {
    static const uint32_t base[3] = {0x04138000u, 0x04118000u, 0x04108000u};
    uint32_t b = base[kind & 3] | ((kind & 4) ? 0x00080000u : 0u);
    aarch64_emit_sve_bin_pred(c, b, zd, pg, zn, zm, esz);
}

/* kind: 0 smax, 1 smin, 2 umax, 3 umin, 4 fmax, 5 fmin, 6 fmaxnm, 7 fminnm. */
void aarch64_emit_sve_minmax(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind) {
    static const uint32_t base[8] = {0x04080000u, 0x040a0000u, 0x04090000u, 0x040b0000u,
                                     0x65868000u, 0x65878000u, 0x65848000u, 0x65858000u};
    if (kind >= 4) {
        /* FP size is one bit: .s esz 2 clears it, .d esz 3 sets it. */
        aarch64_sve_copy_zn(c, zd, zn);
        arm64_emit_u32(c, base[kind] | ((esz == 3 ? 1u : 0u) << 22) |
                       (((uint32_t)pg & 7) << 10) | ((zm & 0x1F) << 5) | (zd & 0x1F));
    } else {
        aarch64_emit_sve_bin_pred(c, base[kind], zd, pg, zn, zm, esz);
    }
}

/* kind: 0 mla, 1 mls, 2 fmla, 3 fmls. Zd is the accumulator (dest temp). */
void aarch64_emit_sve_mla(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind) {
    static const uint32_t base[4] = {0x04004000u, 0x04006000u, 0x65200000u, 0x65202000u};
    arm64_emit_u32(c, base[kind] | ((uint32_t)(esz & 3) << 22) | ((zm & 0x1F) << 16) |
                   (((uint32_t)pg & 7) << 10) | ((zn & 0x1F) << 5) | (zd & 0x1F));
}

/* kind: 0 abs, 1 neg, 2 fabs, 3 fneg, 4 cls, 5 clz, 6 cnt. Inactive lanes
 * keep Zd, so copy Zn (zeroing-loaded for _z/_x) into Zd first. */
void aarch64_emit_sve_unary(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int kind) {
    static const uint32_t base[7] = {0x0416a000u, 0x0417a000u, 0x041ca000u, 0x041da000u,
                                     0x0418a000u, 0x0419a000u, 0x041aa000u};
    aarch64_sve_copy_zn(c, zd, zn);
    arm64_emit_u32(c, base[kind] | ((uint32_t)(esz & 3) << 22) |
                   (((uint32_t)pg & 7) << 10) | ((zd & 0x1F) << 5) | (zd & 0x1F));
}

/* kind: 0 smulh, 1 umulh. */
void aarch64_emit_sve_mulh(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int kind) {
    aarch64_emit_sve_bin_pred(c, kind ? 0x04130000u : 0x04120000u, zd, pg, zn, zm, esz);
}

/* Sprint 646: broadcast a scalar register to every SVE lane.
 * Integer source: dup (mov) z.<sz>, w/x; FP source: cpy z.<sz>, p0/m,
 * s/d (p0 is the vectorizer's loop predicate). */
void aarch64_emit_sve_dup(ZeroCCCompiler *c, int zd, int src, int esz, int is_fp) {
    uint32_t base = is_fp ? 0x05208000u : 0x05203800u;
    arm64_emit_u32(c, base | ((uint32_t)(esz & 3) << 22) |
                   ((src & 0x1F) << 5) | (zd & 0x1F));
}

void aarch64_emit_sve_rev(ZeroCCCompiler *c, int zd, int zn, int esz) {
    arm64_emit_u32(c, 0x05383800u | ((uint32_t)(esz & 3) << 22) |
                   ((zn & 0x1F) << 5) | (zd & 0x1F));
}

/* Horizontal SIMD Vector Reductions (Sprint 210) */
void aarch64_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (esz == 3) {
            /* faddp d<dst>, v<src>.2d */
            arm64_emit_u32(c, 0x7E70D800 | ((src & 0x1F) << 5) | (dst & 0x1F));
        } else {
            /* faddp v<dst>.4s, v<src>.4s, v<src>.4s */
            arm64_emit_u32(c, 0x6E20D400 | ((src & 0x1F) << 16) | ((src & 0x1F) << 5) | (dst & 0x1F));
            /* faddp v<dst>.4s, v<dst>.4s, v<dst>.4s */
            arm64_emit_u32(c, 0x6E20D400 | ((dst & 0x1F) << 16) | ((dst & 0x1F) << 5) | (dst & 0x1F));
            /* fcvt d<dst>, s<dst> */
            arm64_emit_u32(c, 0x1E22C000 | ((dst & 0x1F) << 5) | (dst & 0x1F));
        }
    } else {
        /* addv s16, v<src>.4s */
        arm64_emit_u32(c, 0x4EB1B800 | ((src & 0x1F) << 5) | 16);
        /* fmov w<dst>, s16; sxtw x<dst>, w<dst> (Sprint 646: sign-extend
         * like x86 movslq, else a 64-bit accumulator zero-extends) */
        arm64_emit_u32(c, 0x1E260000 | (16 << 5) | (dst & 0x1F));
        arm64_emit_u32(c, 0x93407C00 | ((dst & 0x1F) << 5) | (dst & 0x1F));
    }
}

void aarch64_emit_v128_hmin(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (esz == 3) {
            /* fminnmv d<dst>, v<src>.2d */
            arm64_emit_u32(c, 0x6EE0C800 | ((src & 0x1F) << 5) | (dst & 0x1F));
        } else {
            /* fminnmv s<dst>, v<src>.4s */
            arm64_emit_u32(c, 0x6EA0C800 | ((src & 0x1F) << 5) | (dst & 0x1F));
            /* fcvt d<dst>, s<dst> */
            arm64_emit_u32(c, 0x1E22C000 | ((dst & 0x1F) << 5) | (dst & 0x1F));
        }
    } else {
        /* sminv s16, v<src>.4s */
        arm64_emit_u32(c, 0x4EB1A800 | ((src & 0x1F) << 5) | 16);
        /* fmov w<dst>, s16; sxtw x<dst>, w<dst> (Sprint 646: sign-extend
         * like x86 movslq, else a 64-bit accumulator zero-extends) */
        arm64_emit_u32(c, 0x1E260000 | (16 << 5) | (dst & 0x1F));
        arm64_emit_u32(c, 0x93407C00 | ((dst & 0x1F) << 5) | (dst & 0x1F));
    }
}

void aarch64_emit_v128_hmax(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (esz == 3) {
            /* fmaxnmv d<dst>, v<src>.2d */
            arm64_emit_u32(c, 0x6EE0F800 | ((src & 0x1F) << 5) | (dst & 0x1F));
        } else {
            /* fmaxnmv s<dst>, v<src>.4s */
            arm64_emit_u32(c, 0x6EA0F800 | ((src & 0x1F) << 5) | (dst & 0x1F));
            /* fcvt d<dst>, s<dst> */
            arm64_emit_u32(c, 0x1E22C000 | ((dst & 0x1F) << 5) | (dst & 0x1F));
        }
    } else {
        /* smaxv s16, v<src>.4s */
        arm64_emit_u32(c, 0x4EB16800 | ((src & 0x1F) << 5) | 16);
        /* fmov w<dst>, s16; sxtw x<dst>, w<dst> (Sprint 646: sign-extend
         * like x86 movslq, else a 64-bit accumulator zero-extends) */
        arm64_emit_u32(c, 0x1E260000 | (16 << 5) | (dst & 0x1F));
        arm64_emit_u32(c, 0x93407C00 | ((dst & 0x1F) << 5) | (dst & 0x1F));
    }
}

void aarch64_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz) {
    if (esz == 8) {
        /* ld1 {v<dst>.d}[0], [x<base>] */
        arm64_emit_u32(c, 0x0D408400u | ((base & 0x1F) << 5) | (dst & 0x1F));
        /* add x16, x<base>, #stride */
        arm64_emit_u32(c, 0x91000000u | (((uint32_t)stride & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
        /* ld1 {v<dst>.d}[1], [x16] */
        arm64_emit_u32(c, 0x4D408400u | (16 << 5) | (dst & 0x1F));
    } else {
        static const uint32_t ld1_opcodes[4] = { 0x0D408000u, 0x0D409000u, 0x4D408000u, 0x4D409000u };
        /* ld1 {v<dst>.s}[0], [x<base>] */
        arm64_emit_u32(c, ld1_opcodes[0] | ((base & 0x1F) << 5) | (dst & 0x1F));
        for (int lane = 1; lane < 4; lane++) {
            uint32_t off = (uint32_t)(lane * stride);
            arm64_emit_u32(c, 0x91000000u | ((off & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
            arm64_emit_u32(c, ld1_opcodes[lane] | (16 << 5) | (dst & 0x1F));
        }
    }
}

void aarch64_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz) {
    if (esz == 8) {
        /* st1 {v<src>.d}[0], [x<base>] */
        arm64_emit_u32(c, 0x0D008400u | ((base & 0x1F) << 5) | (src & 0x1F));
        /* add x16, x<base>, #stride */
        arm64_emit_u32(c, 0x91000000u | (((uint32_t)stride & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
        /* st1 {v<src>.d}[1], [x16] */
        arm64_emit_u32(c, 0x4D008400u | (16 << 5) | (src & 0x1F));
    } else {
        static const uint32_t st1_opcodes[4] = { 0x0D008000u, 0x0D009000u, 0x4D008000u, 0x4D009000u };
        /* st1 {v<src>.s}[0], [x<base>] */
        arm64_emit_u32(c, st1_opcodes[0] | ((base & 0x1F) << 5) | (src & 0x1F));
        for (int lane = 1; lane < 4; lane++) {
            uint32_t off = (uint32_t)(lane * stride);
            arm64_emit_u32(c, 0x91000000u | ((off & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
            arm64_emit_u32(c, st1_opcodes[lane] | (16 << 5) | (src & 0x1F));
        }
    }
}


/* Sprint 619: narrow load widened to dword lanes; Sprint 646 admits
 * strided narrow accesses (ld1 lane inserts at lane*stride).
 * esz_sign = esz | sign<<8. ld1 {v.4h}/{v.8b} then sxtl/uxtl (twice for bytes). */
void aarch64_emit_v128_load_widen(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) { /* Sprint 646 FP: 2 float lanes -> 2 double lanes */
        if (stride == 4) {
            arm64_emit_u32(c, 0xFD400000u | ((base & 0x1F) << 5) | (dst & 0x1F)); /* ldr d,[x] */
        } else {
            static const uint32_t ld1_s[2] = { 0x0D408000u, 0x0D409000u };
            for (int lane = 0; lane < 2; lane++) {
                if (lane == 0) {
                    arm64_emit_u32(c, ld1_s[0] | ((base & 0x1F) << 5) | (dst & 0x1F));
                } else {
                    arm64_emit_u32(c, 0x91000000u | (((uint32_t)stride & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
                    arm64_emit_u32(c, ld1_s[1] | (16 << 5) | (dst & 0x1F));
                }
            }
        }
        arm64_emit_u32(c, 0x0E617800u | ((dst & 0x1F) << 5) | (dst & 0x1F)); /* fcvtl v.2d,v.2s */
        return;
    }
    if (stride != esz) {
        static const uint32_t ld1_h[4] = { 0x0D404000u, 0x0D404800u, 0x0D405000u, 0x0D405800u };
        static const uint32_t ld1_b[4] = { 0x0D400000u, 0x0D400400u, 0x0D400800u, 0x0D400C00u };
        for (int lane = 0; lane < 4; lane++) {
            uint32_t op = (esz == 2) ? ld1_h[lane] : ld1_b[lane];
            if (lane == 0) {
                arm64_emit_u32(c, op | ((base & 0x1F) << 5) | (dst & 0x1F));
            } else {
                uint32_t off = (uint32_t)(lane * stride);
                arm64_emit_u32(c, 0x91000000u | ((off & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
                arm64_emit_u32(c, op | (16 << 5) | (dst & 0x1F));
            }
        }
        if (esz == 1)
            arm64_emit_u32(c, (sign ? 0x0F08A400u : 0x2F08A400u) | ((dst & 0x1F) << 5) | (dst & 0x1F));
        arm64_emit_u32(c, (sign ? 0x0F10A400u : 0x2F10A400u) | ((dst & 0x1F) << 5) | (dst & 0x1F));
        return;
    }
    if (esz == 2) {
        arm64_emit_u32(c, 0x0C407400u | ((base & 0x1F) << 5) | (dst & 0x1F)); /* ld1 {v.4h},[x] */
        arm64_emit_u32(c, (sign ? 0x0F10A400u : 0x2F10A400u) | ((dst & 0x1F) << 5) | (dst & 0x1F)); /* sxtl/uxtl v.4s,v.4h */
    } else {
        arm64_emit_u32(c, 0x0C407000u | ((base & 0x1F) << 5) | (dst & 0x1F)); /* ld1 {v.8b},[x] */
        arm64_emit_u32(c, (sign ? 0x0F08A400u : 0x2F08A400u) | ((dst & 0x1F) << 5) | (dst & 0x1F)); /* sxtl/uxtl v.8h,v.8b */
        arm64_emit_u32(c, (sign ? 0x0F10A400u : 0x2F10A400u) | ((dst & 0x1F) << 5) | (dst & 0x1F)); /* sxtl/uxtl v.4s,v.4h */
    }
}

/* Sprint 619: store low esz bytes of each dword lane via lane st1. */
void aarch64_emit_v128_store_narrow(ZeroCCCompiler *c, int src, int base, int stride, int esz_in) {
    int esz = esz_in & 0xFF;
    if (esz == 4) { /* Sprint 646 FP via caller-saved scratch. */
        const int tmp = ZC_A64_VEC_SCRATCH;
        arm64_emit_u32(c, 0x0E616800u | ((src & 0x1F) << 5) | tmp); /* fcvtn v<tmp>.2s,v.2d */
        if (stride == 4) {
            arm64_emit_u32(c, 0xFD000000u | ((base & 0x1F) << 5) | tmp); /* str d<tmp>,[x] */
        } else {
            static const uint32_t st1_s[2] = { 0x0D008000u, 0x0D009000u };
            arm64_emit_u32(c, st1_s[0] | ((base & 0x1F) << 5) | tmp);
            arm64_emit_u32(c, 0x91000000u | (((uint32_t)stride & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
            arm64_emit_u32(c, st1_s[1] | (16 << 5) | tmp);
        }
        return;
    }
    static const uint32_t st1_h[4] = { 0x0D004000u, 0x0D005000u, 0x4D004000u, 0x4D005000u };
    static const uint32_t st1_b[4] = { 0x0D000000u, 0x0D001000u, 0x4D000000u, 0x4D001000u };
    for (int lane = 0; lane < 4; lane++) {
        uint32_t op = (esz == 2) ? st1_h[lane] : st1_b[lane];
        if (lane == 0) {
            arm64_emit_u32(c, op | ((base & 0x1F) << 5) | (src & 0x1F));
        } else {
            uint32_t off = (uint32_t)(lane * stride);
            arm64_emit_u32(c, 0x91000000u | ((off & 0xFFF) << 10) | ((base & 0x1F) << 5) | 16);
            arm64_emit_u32(c, op | (16 << 5) | (src & 0x1F));
        }
    }
}

void aarch64_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz) {
    int lanes = (esz == 8) ? 2 : 4;
    static const uint32_t ld1_s[4] = { 0x0D408000u, 0x0D409000u, 0x4D408000u, 0x4D409000u };
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            /* mov x16, v<idx>.d[k] */
            arm64_emit_u32(c, 0x4E003C00u | (((uint32_t)((k << 4) | 8)) << 16) | ((idx & 0x1F) << 5) | 16);
            /* add x16, x<base>, x16, lsl #3 */
            arm64_emit_u32(c, 0x8B100C00u | ((base & 0x1F) << 5) | 16);
            /* ld1 {v<dst>.d}[k], [x16] */
            arm64_emit_u32(c, (k == 0 ? 0x0D408400u : 0x4D408400u) | (16 << 5) | (dst & 0x1F));
        } else {
            /* smov x16, v<idx>.s[k] */
            arm64_emit_u32(c, 0x4E002C00u | (((uint32_t)((k << 3) | 4)) << 16) | ((idx & 0x1F) << 5) | 16);
            /* add x16, x<base>, x16, lsl #2 */
            arm64_emit_u32(c, 0x8B100800u | ((base & 0x1F) << 5) | 16);
            /* ld1 {v<dst>.s}[k], [x16] */
            arm64_emit_u32(c, ld1_s[k] | (16 << 5) | (dst & 0x1F));
        }
    }
}

void aarch64_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz) {
    int lanes = (esz == 8) ? 2 : 4;
    static const uint32_t st1_s[4] = { 0x0D008000u, 0x0D009000u, 0x4D008000u, 0x4D009000u };
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            /* mov x16, v<idx>.d[k] */
            arm64_emit_u32(c, 0x4E003C00u | (((uint32_t)((k << 4) | 8)) << 16) | ((idx & 0x1F) << 5) | 16);
            /* add x16, x<base>, x16, lsl #3 */
            arm64_emit_u32(c, 0x8B100C00u | ((base & 0x1F) << 5) | 16);
            /* st1 {v<src>.d}[k], [x16] */
            arm64_emit_u32(c, (k == 0 ? 0x0D008400u : 0x4D008400u) | (16 << 5) | (src & 0x1F));
        } else {
            /* smov x16, v<idx>.s[k] */
            arm64_emit_u32(c, 0x4E002C00u | (((uint32_t)((k << 3) | 4)) << 16) | ((idx & 0x1F) << 5) | 16);
            /* add x16, x<base>, x16, lsl #2 */
            arm64_emit_u32(c, 0x8B100800u | ((base & 0x1F) << 5) | 16);
            /* st1 {v<src>.s}[k], [x16] */
            arm64_emit_u32(c, st1_s[k] | (16 << 5) | (src & 0x1F));
        }
    }
}

void aarch64_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz) {
    (void)esz;
    /* orr v<dst>.16b, v<mask>.16b, v<mask>.16b if dst != mask */
    if (dst != mask) {
        arm64_emit_u32(c, 0x4EA01C00u | (((uint32_t)(mask & 0x1F)) << 16) | (((uint32_t)(mask & 0x1F)) << 5) | (uint32_t)(dst & 0x1F));
    }
    /* bsl v<dst>.16b, v<src_true>.16b, v<src_false>.16b */
    arm64_emit_u32(c, 0x6E601C00u | (((uint32_t)(src_false & 0x1F)) << 16) | (((uint32_t)(src_true & 0x1F)) << 5) | (uint32_t)(dst & 0x1F));
}

void aarch64_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp) {
    uint32_t d = (uint32_t)(dst & 0x1F);
    uint32_t s1 = (uint32_t)(src1 & 0x1F);
    uint32_t s2 = (uint32_t)(src2 & 0x1F);
    bool is_d = (esz == 8 || esz == 3);

    if (is_fp) {
        uint32_t op = 0;
        uint32_t first = s1, second = s2;
        bool invert = false;
        switch (cond) {
            case CC_EQ: op = is_d ? 0x4E60E400u : 0x4E20E400u; break; /* fcmeq */
            case CC_NE: op = is_d ? 0x4E60E400u : 0x4E20E400u; invert = true; break;
            case CC_GT: case CC_FLT_GT: op = is_d ? 0x6EE0E400u : 0x6EA0E400u; break; /* fcmgt */
            case CC_GE: case CC_FLT_GE: op = is_d ? 0x6E60E400u : 0x6E20E400u; break; /* fcmge */
            case CC_LT: case CC_FLT_LT: op = is_d ? 0x6EE0E400u : 0x6EA0E400u; first = s2; second = s1; break;
            case CC_LE: case CC_FLT_LE: op = is_d ? 0x6E60E400u : 0x6E20E400u; first = s2; second = s1; break;
            default: op = is_d ? 0x4E60E400u : 0x4E20E400u; break;
        }
        arm64_emit_u32(c, op | (second << 16) | (first << 5) | d);
        if (invert) {
            arm64_emit_u32(c, 0x6E205800u | (d << 5) | d); /* mvn v<d>.16b, v<d>.16b */
        }
    } else {
        uint32_t op = 0;
        uint32_t first = s1, second = s2;
        bool invert = false;
        /* Lane size is in the size field: the previous bases encoded
         * 16b/8h lanes (and cmtst for EQ) while the text twin emitted
         * .4s/.2d; assembler-verified bases below (Sprint 569).
         * Unsigned conds are signed+6 (CC_FLT_* values, integer path):
         * cmhi/cmhs, previously falling back to equality. */
        switch (cond) {
            case CC_EQ: op = is_d ? 0x6EE08C00u : 0x6EA08C00u; break; /* cmeq */
            case CC_NE: op = is_d ? 0x6EE08C00u : 0x6EA08C00u; invert = true; break;
            case CC_GT: op = is_d ? 0x4EE03400u : 0x4EA03400u; break; /* cmgt */
            case CC_GE: op = is_d ? 0x4EE03C00u : 0x4EA03C00u; break; /* cmge */
            case CC_LT: op = is_d ? 0x4EE03400u : 0x4EA03400u; first = s2; second = s1; break;
            case CC_LE: op = is_d ? 0x4EE03C00u : 0x4EA03C00u; first = s2; second = s1; break;
            case CC_FLT_GT: op = is_d ? 0x6EE03400u : 0x6EA03400u; break; /* cmhi (unsigned >) */
            case CC_FLT_GE: op = is_d ? 0x6EE03C00u : 0x6EA03C00u; break; /* cmhs (unsigned >=) */
            case CC_FLT_LT: op = is_d ? 0x6EE03400u : 0x6EA03400u; first = s2; second = s1; break;
            case CC_FLT_LE: op = is_d ? 0x6EE03C00u : 0x6EA03C00u; first = s2; second = s1; break;
            default: op = is_d ? 0x6EE08C00u : 0x6EA08C00u; break;
        }
        arm64_emit_u32(c, op | (second << 16) | (first << 5) | d);
        if (invert) {
            arm64_emit_u32(c, 0x6E205800u | (d << 5) | d); /* mvn v<d>.16b, v<d>.16b */
        }
    }
}

/* Sprint 657: dword-lane multiply-high / shift-right-immediate.
 * The intermediate uses reserved caller-saved emitter scratch. */
void aarch64_emit_v128_mulhi(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned) {
    int d = dst & 0x1F, s1 = src1 & 0x1F, s2 = src2 & 0x1F, tmp = ZC_A64_VEC_SCRATCH;
    uint32_t lo = is_unsigned ? 0x2EA0C000u : 0x0EA0C000u; /* umull/smull .2d,.2s,.2s */
    uint32_t hi = is_unsigned ? 0x6EA0C000u : 0x4EA0C000u; /* umull2/smull2 .2d,.4s,.4s */
    arm64_emit_u32(c, hi | (s2 << 16) | (s1 << 5) | tmp);
    arm64_emit_u32(c, lo | (s2 << 16) | (s1 << 5) | d);
    arm64_emit_u32(c, 0x0F208400u | (d << 5) | d);   /* shrn d.2s, d.2d, #32 */
    arm64_emit_u32(c, 0x4F208400u | (tmp << 5) | d); /* shrn2 d.4s, tmp.2d, #32 */
}

void aarch64_emit_v128_shr_imm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith) {
    int d = dst & 0x1F, s = src & 0x1F;
    if (shift == 0) {
        if (d != s) arm64_emit_u32(c, 0x4EA01C00u | (s << 16) | (s << 5) | d); /* orr d.16b,s.16b,s.16b */
        return;
    }
    uint32_t base = is_arith ? 0x4F000400u : 0x6F000400u; /* sshr/ushr .4s */
    arm64_emit_u32(c, base | ((uint32_t)(64 - shift) << 16) | (s << 5) | d);
}
