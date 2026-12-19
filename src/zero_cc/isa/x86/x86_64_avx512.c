#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"
#include "zero_cc/ir/abi_classify.h"

/* =========================================================================
 * AVX-512 Raw Binary Emitters (512-bit ZMM, EVEX prefix)
 * ========================================================================= */
void x86_emit_v512_load(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, base, 0, 2, 0, 0);
    me_emit_u8(c, 0x10);  /* vmovups zmm_dst, [base + offset] */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % 64 == 0) && (offset / 64 >= -128) && (offset / 64 <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / 64));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v512_store(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, src, base, 0, 2, 0, 0);
    me_emit_u8(c, 0x11);  /* vmovups [base + offset], zmm_src */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % 64 == 0) && (offset / 64 >= -128) && (offset / 64 <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / 64));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v512_addps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_subps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mulps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_divps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_addpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_subpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mulpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_divpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_andps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x54);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_orps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x56);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 0, 0);
    me_emit_u8(c, 0x57);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* AVX-512 Opmask / Predication (Sprint 201 & Sprint 205) */
void x86_emit_kmov_to_k1(ZeroCCCompiler *c, int src_gpr) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, 1, src_gpr, 0, 0);
    me_emit_u8(c, 0x92);
    x86_modrm(c, 3, 1, src_gpr & 7);
}

void x86_emit_kmov_to_k1_wide(ZeroCCCompiler *c, int src_gpr, int width) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    /* kmovd k1, r32: VEX.L0.F2.0F.W0 92; kmovq k1, r64: VEX.L0.F2.0F.W1 92 (AVX512BW) */
    x86_vex(c, 1, 3, width == 2 ? 1 : 0, 1, src_gpr, 0, 0);
    me_emit_u8(c, 0x92);
    x86_modrm(c, 3, 1, src_gpr & 7);
}

void x86_emit_kmov_from_k1(ZeroCCCompiler *c, int dst_gpr) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst_gpr, 1, 0, 0);
    me_emit_u8(c, 0x93);
    x86_modrm(c, 3, dst_gpr & 7, 1);
}

void x86_emit_kmov_to_k(ZeroCCCompiler *c, int k_dst, int src_gpr) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, src_gpr, 0, 0);
    me_emit_u8(c, 0x92);
    x86_modrm(c, 3, k_dst & 7, src_gpr & 7);
}

void x86_emit_kmov_from_k(ZeroCCCompiler *c, int dst_gpr, int k_src) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst_gpr, k_src & 7, 0, 0);
    me_emit_u8(c, 0x93);
    x86_modrm(c, 3, dst_gpr & 7, k_src & 7);
}

void x86_emit_kmov_kk(ZeroCCCompiler *c, int k_dst, int k_src) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, k_src & 7, 0, 0);
    me_emit_u8(c, 0x90);
    x86_modrm(c, 3, k_dst & 7, k_src & 7);
}

void x86_emit_kand(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, k_src2 & 7, k_src1 & 7, 1);
    me_emit_u8(c, 0x41);
    x86_modrm(c, 3, k_dst & 7, k_src2 & 7);
}

void x86_emit_kor(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, k_src2 & 7, k_src1 & 7, 1);
    me_emit_u8(c, 0x45);
    x86_modrm(c, 3, k_dst & 7, k_src2 & 7);
}

void x86_emit_kxor(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, k_src2 & 7, k_src1 & 7, 1);
    me_emit_u8(c, 0x47);
    x86_modrm(c, 3, k_dst & 7, k_src2 & 7);
}

void x86_emit_knot(ZeroCCCompiler *c, int k_dst, int k_src) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, k_dst & 7, k_src & 7, 0, 0);
    me_emit_u8(c, 0x44);
    x86_modrm(c, 3, k_dst & 7, k_src & 7);
}


void x86_emit_kortest(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    /* test_type bit0: 0 = kortestz (ZF), 1 = kortestc (CF).
     * test_type bit1: 8-bit mask. kortestb (VEX.66.0F 98, AVX512DQ) only
     * looks at the low 8 bits; kortestw would see 16 bits and never set CF
     * for a zero-extended 0xFF | 0xFF. */
    int is_byte = (test_type >> 1) & 1;
    x86_vex(c, 1, is_byte ? 1 : 0, 0, k_src1 & 7, k_src2 & 7, 0, 0);
    me_emit_u8(c, 0x98);
    x86_modrm(c, 3, k_src1 & 7, k_src2 & 7);
    x86_emit_cond_set(c, dst_gpr, ((test_type & 1) == 0) ? 4 /* CC_EQ */ : 6 /* CC_ULT */);
}

void x86_emit_v512_blendps(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 2, 1, 0, dst, src2, src1, 2, k_mask & 7, 0);
    me_emit_u8(c, 0x65);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_blendpd(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 2, 1, 1, dst, src2, src1, 2, k_mask & 7, 0);
    me_emit_u8(c, 0x65);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_load(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    /* z bit0: zeroing, bit1: pd (vmovupd, EVEX.66.0F.W1: 64-bit mask lanes) */
    int pd = (z >> 1) & 1;
    x86_evex(c, 1, pd, pd, dst, base, 0, 2, 1, z & 1);
    me_emit_u8(c, 0x10);
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % 64 == 0) && (offset / 64 >= -128) && (offset / 64 <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / 64));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v512_mask_store(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    /* pd: vmovupd (EVEX.66.0F.W1) so the opmask selects 64-bit lanes */
    x86_evex(c, 1, pd ? 1 : 0, pd ? 1 : 0, src, base, 0, 2, 1, 0);
    me_emit_u8(c, 0x11);
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % 64 == 0) && (offset / 64 >= -128) && (offset / 64 <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / 64));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v512_mask_addps(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_subps(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_mulps(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_divps(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 0, 0, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_addpd(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_subpd(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_mulpd(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_mask_divpd(ZeroCCCompiler *c, int dst, int src1, int src2, int z) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, 1, dst, src2, src1, 2, 1, z ? 1 : 0);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_cmp_mask(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mm = 1, pp = 0, w = 0, is_64 = 0;
    uint8_t op = 0xC2;
    int kpp = 0; /* kmov r32,k prefix: none = kmovw, 66 = kmovb, F2 = kmovd */
    int vl = 2;  /* EVEX L'L: 2 = 512-bit, 0 = scalar xmm form */
    if (cmp_type == 7) { /* sh: EVEX.LIG.F3.0F3A.W0 C2, result in k bit 0 */
        mm = 3; pp = 2; w = 0; op = 0xC2; vl = 0;
    } else if (cmp_type == 6) { /* ph: EVEX.512.NP.0F3A.W0 C2, 32-bit mask */
        mm = 3; pp = 0; w = 0; op = 0xC2; kpp = 3;
    } else if (cmp_type == 1) { /* pd */
        pp = 1; w = 1; is_64 = 1; op = 0xC2;
    } else if (cmp_type == 2) { /* epi32 */
        mm = 3; pp = 1; w = 0; op = 0x1F;
    } else if (cmp_type == 3) { /* epu32 */
        mm = 3; pp = 1; w = 0; op = 0x1E;
    } else if (cmp_type == 4) { /* epi64 */
        mm = 3; pp = 1; w = 1; is_64 = 1; op = 0x1F;
    } else if (cmp_type == 5) { /* epu64 */
        mm = 3; pp = 1; w = 1; is_64 = 1; op = 0x1E;
    }
    x86_evex(c, mm, pp, w, 1, src2, src1, vl, 0, 0);
    me_emit_u8(c, op);
    x86_modrm(c, 3, 1, src2 & 7);
    me_emit_u8(c, (uint8_t)imm_predicate);
    x86_vex(c, 1, is_64 ? 1 : kpp, 0, dst_gpr, 1, 0, 0);
    me_emit_u8(c, 0x93);
    x86_modrm(c, 3, dst_gpr & 7, 1);
}

/* AVX-512 Integer SIMD Raw Binary Emitters (Sprint 202) */
void x86_emit_v512_int_binop(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int mm, int pp, int w, uint8_t op) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mask = (mask_mode > 0) ? 1 : 0;
    int z = (mask_mode == 2) ? 1 : 0;
    x86_evex(c, mm, pp, w, dst, src2, src1, 2, mask, z);
    me_emit_u8(c, op);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_paddd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xFE);
}

void x86_emit_v512_psubd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xFA);
}

void x86_emit_v512_pmulld(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x40);
}

void x86_emit_v512_paddq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 1, 0xD4);
}

void x86_emit_v512_psubq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 1, 0xFB);
}

void x86_emit_v512_pmullq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x40);
}

void x86_emit_v512_pandd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xDB);
}

void x86_emit_v512_pord(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xEB);
}

void x86_emit_v512_pxord(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xEF);
}

void x86_emit_v512_pandnd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xDF);
}

void x86_emit_v512_paddb(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xFC);
}

void x86_emit_v512_psubb(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xF8);
}

void x86_emit_v512_paddw(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xFD);
}

void x86_emit_v512_psubw(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xF9);
}

void x86_emit_v512_pmullw(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xD5);
}

/* AVX-512 min/max/permute (Sprint 277) */
void x86_emit_v512_pminsd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x39);
}

void x86_emit_v512_pmaxsd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x3D);
}

void x86_emit_v512_pminud(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x3B);
}

void x86_emit_v512_pmaxud(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x3F);
}

void x86_emit_v512_pmaxub(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 0, 0xDE);
}

void x86_emit_v512_permd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x36);
}

void x86_emit_v512_permps(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x16);
}

void x86_emit_v512_unop(ZeroCCCompiler *c, int dst, int src, int mask_mode, int mm, int pp, int w, uint8_t op, bool reg_is_src) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mask = (mask_mode > 0) ? 1 : 0;
    int z = (mask_mode == 2) ? 1 : 0;
    x86_evex(c, mm, pp, w, reg_is_src ? src : dst, reg_is_src ? dst : src, 0, 2, mask, z);
    me_emit_u8(c, op);
    if (reg_is_src) {
        x86_modrm(c, 3, src & 7, dst & 7);
    } else {
        x86_modrm(c, 3, dst & 7, src & 7);
    }
}

void x86_emit_v512_minps(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 0, 0, 0x5D);
}

void x86_emit_v512_maxps(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 0, 0, 0x5F);
}

void x86_emit_v512_minpd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 1, 0x5D);
}

void x86_emit_v512_maxpd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 1, 1, 1, 0x5F);
}

void x86_emit_v512_pminsq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x39);
}

void x86_emit_v512_pmaxsq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x3D);
}

void x86_emit_v512_pminuq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x3B);
}

void x86_emit_v512_pmaxuq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x3F);
}

void x86_emit_v512_conflictd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0xC4, false);
}

void x86_emit_v512_conflictq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0xC4, false);
}

void x86_emit_v512_psllvd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x47);
}

void x86_emit_v512_fmadd231ph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 6, 1, 0, 0xB8);
}

/* Complex FP16 ops (vf[c]mulcph / vf[c]maddcph) raise #UD when the destination equals
 * a source. The allocator can alias them, so a conflicting destination is computed in
 * zmm31 (the x86-64 allocator only hands out zmm0-15) and copied back. The accumulating
 * forms and merge-masked forms seed the scratch with the old destination first. */
void x86_emit_v512_complex_ph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int pp, uint8_t op, bool accum) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mask = (mask_mode > 0) ? 1 : 0;
    int z = (mask_mode == 2) ? 1 : 0;
    bool conflict = (dst == src1 || dst == src2);
    int d = conflict ? 31 : dst;
    if (conflict && (accum || mask_mode == 1)) { /* vmovdqa64 zmm31, dst */
        x86_evex(c, 1, 1, 1, 31, dst, 0, 2, 0, 0);
        me_emit_u8(c, 0x6F);
        x86_modrm(c, 3, 31 & 7, dst & 7);
    }
    x86_evex(c, 6, pp, 0, d, src2, src1, 2, mask, z);
    me_emit_u8(c, op);
    x86_modrm(c, 3, d & 7, src2 & 7);
    if (conflict) { /* vmovdqa64 dst, zmm31 */
        x86_evex(c, 1, 1, 1, 31, dst, 0, 2, 0, 0);
        me_emit_u8(c, 0x7F);
        x86_modrm(c, 3, 31 & 7, dst & 7);
    }
}

void x86_emit_v512_fmaddcph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_complex_ph(c, dst, src1, src2, mask_mode, 2, 0x56, true);
}

void x86_emit_v512_fcmaddcph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_complex_ph(c, dst, src1, src2, mask_mode, 3, 0x56, true);
}

void x86_emit_v512_mulcph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_complex_ph(c, dst, src1, src2, mask_mode, 2, 0xD6, false);
}

void x86_emit_v512_cmulcph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_complex_ph(c, dst, src1, src2, mask_mode, 3, 0xD6, false);
}

/* Scalar FP16 ops (v*sh and the ss/sd <-> sh conversions): EVEX with L'L = 0, so the
 * operation reads and writes element 0 of an xmm and bits 127:16 of the result come
 * from src1 (the vvvv operand); bits above 127 are zeroed by the hardware. The 132 FMA
 * forms compute dst = dst * src2 + src1 with the accumulator already in dst. */
void x86_emit_v512_scalar_sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int mm, int pp, int w, uint8_t op) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    /* mask_mode bits 1:0 = merge/zero mask, bits 3:2 = embedded rounding (0 none, else
     * (rc + 1) for the _round_ intrinsics: EVEX.b = 1 with L'L = rc, which also implies SAE). */
    int rnd = mask_mode >> 2;
    int mask = ((mask_mode & 3) > 0) ? 1 : 0;
    int z = ((mask_mode & 3) == 2) ? 1 : 0;
    if (rnd) x86_evex_ex(c, mm, pp, w, dst, src2, src1, rnd - 1, 1, mask, z);
    else x86_evex(c, mm, pp, w, dst, src2, src1, 0, mask, z);
    me_emit_u8(c, op);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_addsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x58);
}

void x86_emit_v512_subsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x5C);
}

void x86_emit_v512_mulsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x59);
}

void x86_emit_v512_divsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x5E);
}

void x86_emit_v512_minsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x5D);
}

void x86_emit_v512_maxsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x5F);
}

void x86_emit_v512_sqrtsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x51);
}

void x86_emit_v512_cvtss2sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x1D);
}

void x86_emit_v512_cvtsh2ss(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 6, 0, 0, 0x13);
}

void x86_emit_v512_cvtsd2sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 3, 1, 0x5A);
}

void x86_emit_v512_cvtsh2sd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 5, 2, 0, 0x5A);
}

void x86_emit_v512_fmadd132sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 6, 1, 0, 0x99);
}

void x86_emit_v512_fmsub132sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 6, 1, 0, 0x9B);
}

void x86_emit_v512_fnmadd132sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 6, 1, 0, 0x9D);
}

void x86_emit_v512_fnmsub132sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_scalar_sh(c, dst, src1, src2, mask_mode, 6, 1, 0, 0x9F);
}

/* Scalar FP16 ops with a general-purpose side. The integer or flag result travels in
 * lane 0 of the destination vector like every other OP_V512 result, so the allocator
 * sees plain vector temps; r11 (an emitter scratch, never allocated) carries the
 * GPR half. Result/operand bits above the integer width are zero (vmovd/vmovq). */

/* vcomish (EVEX.LLIG.MAP5.NP.W0 2F) then setcc into r11 and vmovd to dst. swap compares
 * (src2, src1) so lt/le reuse the CF/ZF-only above tests, which are false when unordered. */
void x86_emit_v512_comi_sh(ZeroCCCompiler *c, int dst, int src1, int src2, int swap, int cond) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int a = swap ? src2 : src1, b = swap ? src1 : src2;
    x86_evex(c, 5, 0, 0, a, b, 0, 0, 0, 0);
    me_emit_u8(c, 0x2F);
    x86_modrm(c, 3, a & 7, b & 7);
    x86_emit_cond_set(c, X86_R11, cond);
    x86_evex(c, 1, 1, 0, dst, X86_R11, 0, 0, 0, 0); /* vmovd xmm, r32 */
    me_emit_u8(c, 0x6E);
    x86_modrm(c, 3, dst & 7, X86_R11 & 7);
}

/* vcvtsi2sh dst, src1, r11 with the integer taken from lane 0 of src2. */
void x86_emit_v512_cvtsi2sh_gpr(ZeroCCCompiler *c, int dst, int src1, int src2, int w, uint8_t op, int rnd) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, 1, w, src2, X86_R11, 0, 0, 0, 0); /* vmovd/vmovq r11, xmm (7E) */
    me_emit_u8(c, 0x7E);
    x86_modrm(c, 3, src2 & 7, X86_R11 & 7);
    if (rnd) x86_evex_ex(c, 5, 2, w, dst, X86_R11, src1, rnd - 1, 1, 0, 0);
    else x86_evex(c, 5, 2, w, dst, X86_R11, src1, 0, 0, 0);
    me_emit_u8(c, op);
    x86_modrm(c, 3, dst & 7, X86_R11 & 7);
}

/* vcvt[t]sh2si r11, src1 (src2 ignored) then vmovd/vmovq dst, r11. */
void x86_emit_v512_cvtsh2si_gpr(ZeroCCCompiler *c, int dst, int src1, int w, uint8_t op, int rnd) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    if (rnd) x86_evex_ex(c, 5, 2, w, X86_R11, src1, 0, rnd - 1, 1, 0, 0);
    else x86_evex(c, 5, 2, w, X86_R11, src1, 0, 0, 0, 0);
    me_emit_u8(c, op);
    x86_modrm(c, 3, X86_R11 & 7, src1 & 7);
    x86_evex(c, 1, 1, w, dst, X86_R11, 0, 0, 0, 0); /* vmovd/vmovq xmm, r (6E) */
    me_emit_u8(c, 0x6E);
    x86_modrm(c, 3, dst & 7, X86_R11 & 7);
}

void x86_emit_v512_comieqsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 0, 10);
}

void x86_emit_v512_comiltsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 1, 8);
}

void x86_emit_v512_comilesh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 1, 9);
}

void x86_emit_v512_comigtsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 0, 8);
}

void x86_emit_v512_comigesh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 0, 9);
}

void x86_emit_v512_comineqsh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_comi_sh(c, dst, src1, src2, 0, 11);
}

void x86_emit_v512_cvtsi2sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_cvtsi2sh_gpr(c, dst, src1, src2, 0, 0x2A, mask_mode >> 2);
}

void x86_emit_v512_cvtsi642sh(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_cvtsi2sh_gpr(c, dst, src1, src2, 1, 0x2A, mask_mode >> 2);
}

void x86_emit_v512_cvtsh2si(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)src2;
    x86_emit_v512_cvtsh2si_gpr(c, dst, src1, 0, 0x2D, mask_mode >> 2);
}

void x86_emit_v512_cvtsh2si64(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)src2;
    x86_emit_v512_cvtsh2si_gpr(c, dst, src1, 1, 0x2D, mask_mode >> 2);
}

void x86_emit_v512_cvttsh2si(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)src2;
    x86_emit_v512_cvtsh2si_gpr(c, dst, src1, 0, 0x2C, mask_mode >> 2);
}

void x86_emit_v512_cvttsh2si64(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)src2;
    x86_emit_v512_cvtsh2si_gpr(c, dst, src1, 1, 0x2C, mask_mode >> 2);
}

void x86_emit_v512_maxph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x5F);
}

void x86_emit_v512_minph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x5D);
}

void x86_emit_v512_divph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x5E);
}

void x86_emit_v512_mulph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x59);
}

void x86_emit_v512_subph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x5C);
}

void x86_emit_v512_addph(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 5, 0, 0, 0x58);
}

void x86_emit_v512_cvtne2ps2bf16(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 3, 0, 0x72);
}

void x86_emit_v512_cvtneps2bf16(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 2, 0, 0x72, false);
}

void x86_emit_v512_dpbf16ps(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 2, 0, 0x52);
}

void x86_emit_v512_permi2b(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x75);
}

void x86_emit_v512_permt2b(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x7D);
}

void x86_emit_v512_multishiftqb(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x83);
}

void x86_emit_v512_permb(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x8D);
}

void x86_emit_v512_dpwssds(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x53);
}

void x86_emit_v512_dpwssd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x52);
}

void x86_emit_v512_dpbusds(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x51);
}

void x86_emit_v512_dpbusd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x50);
}

void x86_emit_v512_madd52lo(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    (void)mask_mode;
    x86_emit_v512_int_binop(c, dst, src1, src2, 0, 2, 1, 1, 0xB4);
}

void x86_emit_v512_psrlvd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x45);
}

void x86_emit_v512_psravd(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 0, 0x46);
}

void x86_emit_v512_psllvq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x47);
}

void x86_emit_v512_psrlvq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x45);
}

void x86_emit_v512_psravq(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode) {
    x86_emit_v512_int_binop(c, dst, src1, src2, mask_mode, 2, 1, 1, 0x46);
}

void x86_emit_v512_cvtdq2ps(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 1, 0, 0, 0x5B, false);
}

void x86_emit_v512_cvtps2dq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 1, 1, 0, 0x5B, false);
}

void x86_emit_v512_cvttps2dq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 1, 2, 0, 0x5B, false);
}

void x86_emit_v512_sqrtps(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 1, 0, 0, 0x51, false);
}

void x86_emit_v512_sqrtpd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 1, 1, 1, 0x51, false);
}

void x86_emit_v512_pabsd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x1E, false);
}

void x86_emit_v512_pabsq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x1F, false);
}

void x86_emit_v512_sqrtph(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 5, 0, 0, 0x51, false);
}

void x86_emit_v512_cvtps2phx(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 5, 1, 0, 0x1D, false);
}

void x86_emit_v512_cvtph2psx(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 6, 1, 0, 0x13, false);
}

void x86_emit_v512_cvtw2ph(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 5, 2, 0, 0x7D, false);
}

void x86_emit_v512_cvtph2w(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 5, 1, 0, 0x7D, false);
}

void x86_emit_v512_cvttph2w(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 5, 1, 0, 0x7C, false);
}

void x86_emit_v512_compressw(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x63, true);
}

void x86_emit_v512_compressb(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x63, true);
}

void x86_emit_v512_expandw(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x62, false);
}

void x86_emit_v512_expandb(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x62, false);
}

void x86_emit_v512_popcntq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x55, false);
}

void x86_emit_v512_popcntd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x55, false);
}

void x86_emit_v512_expandd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x89, false);
}

void x86_emit_v512_expandq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x89, false);
}

void x86_emit_v512_compressd(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 0, 0x8B, true);
}

void x86_emit_v512_compressq(ZeroCCCompiler *c, int dst, int src, int mask_mode) {
    x86_emit_v512_unop(c, dst, src, mask_mode, 2, 1, 1, 0x8B, true);
}

void x86_emit_v512_gather(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mm = 2, pp = 1;
    int w = (op_type == 2 || op_type == 3) ? 1 : 0;
    uint8_t op = 0x92;
    if (op_type == 1) op = 0x90;
    else if (op_type == 2) op = 0x93;
    else if (op_type == 3) op = 0x91;

    int r = (dst >> 3) & 1;
    int x = (idx >> 3) & 1;
    int b = (base >> 3) & 1;
    int r_prime = (dst >> 4) & 1;
    int r_inv = r ? 0 : 1;
    int x_inv = x ? 0 : 1;
    int b_inv = b ? 0 : 1;
    int r_prime_inv = r_prime ? 0 : 1;

    me_emit_u8(c, 0x62);
    me_emit_u8(c, (uint8_t)((r_inv << 7) | (x_inv << 6) | (b_inv << 5) | (r_prime_inv << 4) | (mm & 3)));
    me_emit_u8(c, (uint8_t)(((w & 1) << 7) | (0x0F << 3) | (1 << 2) | (pp & 3)));
    me_emit_u8(c, (uint8_t)((2 << 5) | (((idx >> 4) & 1) ? 0 : (1 << 3)) | 1));  /* V' (bit 3, inverted) carries index-register bit 4 */
    me_emit_u8(c, op);

    int mod = ((base & 7) == 5) ? 1 : 0;
    me_emit_u8(c, (uint8_t)((mod << 6) | ((dst & 7) << 3) | 4));
    int scale_bits = (scale == 8) ? 3 : ((scale == 4) ? 2 : ((scale == 2) ? 1 : 0));
    me_emit_u8(c, (uint8_t)((scale_bits << 6) | ((idx & 7) << 3) | (base & 7)));
    if (mod == 1) {
        me_emit_u8(c, 0);
    }
}

void x86_emit_v512_scatter(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mm = 2, pp = 1;
    int w = (op_type == 2 || op_type == 3) ? 1 : 0;
    uint8_t op = 0xA2;
    if (op_type == 1) op = 0xA0;
    else if (op_type == 2) op = 0xA3;
    else if (op_type == 3) op = 0xA1;

    int r = (src >> 3) & 1;
    int x = (idx >> 3) & 1;
    int b = (base >> 3) & 1;
    int r_prime = (src >> 4) & 1;
    int r_inv = r ? 0 : 1;
    int x_inv = x ? 0 : 1;
    int b_inv = b ? 0 : 1;
    int r_prime_inv = r_prime ? 0 : 1;

    me_emit_u8(c, 0x62);
    me_emit_u8(c, (uint8_t)((r_inv << 7) | (x_inv << 6) | (b_inv << 5) | (r_prime_inv << 4) | (mm & 3)));
    me_emit_u8(c, (uint8_t)(((w & 1) << 7) | (0x0F << 3) | (1 << 2) | (pp & 3)));
    me_emit_u8(c, (uint8_t)((2 << 5) | (((idx >> 4) & 1) ? 0 : (1 << 3)) | 1));  /* V' (bit 3, inverted) carries index-register bit 4 */
    me_emit_u8(c, op);

    int mod = ((base & 7) == 5) ? 1 : 0;
    me_emit_u8(c, (uint8_t)((mod << 6) | ((src & 7) << 3) | 4));
    int scale_bits = (scale == 8) ? 3 : ((scale == 4) ? 2 : ((scale == 2) ? 1 : 0));
    me_emit_u8(c, (uint8_t)((scale_bits << 6) | ((idx & 7) << 3) | (base & 7)));
    if (mod == 1) {
        me_emit_u8(c, 0);
    }
}

void x86_emit_v512_broadcastss(ZeroCCCompiler *c, int dst, int base) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 2, 1, 0, dst, base, 0, 2, 0, 0);
    me_emit_u8(c, 0x18);
    int mod = ((base & 7) == 5) ? 1 : 0;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == 4) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, 0);
}

void x86_emit_v512_broadcastsd(ZeroCCCompiler *c, int dst, int base) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 2, 1, 1, dst, base, 0, 2, 0, 0);
    me_emit_u8(c, 0x19);
    int mod = ((base & 7) == 5) ? 1 : 0;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == 4) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, 0);
}

void x86_emit_v512_round_ps(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex_ex(c, 1, 0, 0, dst, src2, src1, rc & 3, 1, 0, 0);
    uint8_t opc = (op_type == 1) ? 0x5C : ((op_type == 2) ? 0x59 : ((op_type == 3) ? 0x5E : 0x58));
    me_emit_u8(c, opc);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v512_round_pd(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex_ex(c, 1, 1, 1, dst, src2, src1, rc & 3, 1, 0, 0);
    uint8_t opc = (op_type == 1) ? 0x5C : ((op_type == 2) ? 0x59 : ((op_type == 3) ? 0x5E : 0x58));
    me_emit_u8(c, opc);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vl_mask_arith(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 1, is_double ? 1 : 0, is_double ? 1 : 0, dst, src2, src1, vl, 1, z ? 1 : 0);
    uint8_t opc = (op_type == 1) ? 0x5C : ((op_type == 2) ? 0x59 : ((op_type == 3) ? 0x5E : 0x58));
    me_emit_u8(c, opc);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* AVX-512VL masked integer binop/unop (epi8/epi16/epi32/epi64), EVEX {k1}{z}
 * forms.  alu: 0 add, 1 sub, 2 mul, 4 and, 5 or, 6 xor, 7 andnot, 8 mins,
 * 9 maxs, 10 minu, 11 maxu, 13 abs (unary: src1 only).  Byte/word forms need
 * AVX512BW+VL; esz 1 has no mul (there is no vpmullb). */
void x86_emit_vl_mask_int(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mask = (mask_mode > 0) ? 1 : 0;
    int z = (mask_mode == 2) ? 1 : 0;
    int w = (esz == 8) ? 1 : 0;
    if (alu == 13) {
        static const uint8_t absop[9] = {0, 0x1C, 0x1D, 0, 0x1E, 0, 0, 0, 0x1F};
        x86_evex(c, 2, 1, w, dst, src1, 0, vl, mask, z);
        me_emit_u8(c, absop[esz]);
        x86_modrm(c, 3, dst & 7, src1 & 7);
        return;
    }
    int mm = 1;
    uint8_t op;
    switch (alu) {
        case 0: op = (esz == 1) ? 0xFC : (esz == 2) ? 0xFD : (esz == 8) ? 0xD4 : 0xFE; break;  /* vpaddb/w/d/q */
        case 1: op = (esz == 1) ? 0xF8 : (esz == 2) ? 0xF9 : (esz == 8) ? 0xFB : 0xFA; break;  /* vpsubb/w/d/q */
        case 2: if (esz == 2) { op = 0xD5; break; }    /* vpmullw */
                mm = 2; op = 0x40; break;              /* vpmullq / vpmulld */
        case 4: op = 0xDB; break;                      /* vpandq / vpandd */
        case 5: op = 0xEB; break;                      /* vporq / vpord */
        case 6: op = 0xEF; break;                      /* vpxorq / vpxord */
        case 7: op = 0xDF; break;                      /* vpandnq / vpandnd */
        case 8: if (esz == 2) { op = 0xEA; break; }    /* vpminsw */
                mm = 2; op = (esz == 1) ? 0x38 : 0x39; break;  /* vpminsb / vpminsq / vpminsd */
        case 9: if (esz == 2) { op = 0xEE; break; }    /* vpmaxsw */
                mm = 2; op = (esz == 1) ? 0x3C : 0x3D; break;  /* vpmaxsb / vpmaxsq / vpmaxsd */
        case 10: if (esz == 1) { op = 0xDA; break; }   /* vpminub */
                mm = 2; op = (esz == 2) ? 0x3A : 0x3B; break;  /* vpminuw / vpminuq / vpminud */
        default: if (esz == 1) { op = 0xDE; break; }   /* vpmaxub */
                mm = 2; op = (esz == 2) ? 0x3E : 0x3F; break;  /* vpmaxuw / vpmaxuq / vpmaxud */
    }
    x86_evex(c, mm, 1, w, dst, src2, src1, vl, mask, z);
    me_emit_u8(c, op);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* AVX-512VL masked loads: vmovups/upd (float) or vmovdqu32/64 (int),
 * xmm/ymm, opmask in k1. flags: bit0 zeroing, bit1 64-bit lanes, bit2 int.
 * EVEX disp8 scales with the vector width (16/32 bytes). */
void x86_emit_vl_mask_load(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int z = flags & 1, pd = (flags >> 1) & 1, is_int = (flags >> 2) & 1;
    x86_evex(c, 1, is_int ? 2 : pd, pd, dst, base, 0, vl, 1, z);
    me_emit_u8(c, is_int ? 0x6F : 0x10);
    int scale = (vl == 0) ? 16 : 32;
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % scale == 0) && (offset / scale >= -128) && (offset / scale <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / scale));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* AVX-512VL masked stores. flags: bit0 64-bit lanes, bit1 int. */
void x86_emit_vl_mask_store(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int pd = flags & 1, is_int = (flags >> 1) & 1;
    x86_evex(c, 1, is_int ? 2 : pd, pd, src, base, 0, vl, 1, 0);
    me_emit_u8(c, is_int ? 0x7F : 0x11);
    int scale = (vl == 0) ? 16 : 32;
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) {
        mod = 0;
    } else if ((offset % scale == 0) && (offset / scale >= -128) && (offset / scale <= 127)) {
        mod = 1;
    } else {
        mod = 2;
    }
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)(offset / scale));
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* AVX-512VL compare into k1 (kmov to a gpr follows), mirroring
 * x86_emit_v512_cmp_mask with L = vl (0 = xmm, 1 = ymm). VL masks are at
 * most 8 bits, so the 16-bit kmovw move back is wide enough. */
void x86_emit_vl_cmp_mask(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    int mm = 3, pp = 1, w = (cmp_type >= 4) ? 1 : 0;
    uint8_t op = (cmp_type & 1) ? 0x1E : 0x1F;  /* epi32/64 = 1F, epu32/64 = 1E */
    x86_evex(c, mm, pp, w, 1, src2, src1, vl, 0, 0);
    me_emit_u8(c, op);
    x86_modrm(c, 3, 1, src2 & 7);
    me_emit_u8(c, (uint8_t)imm_predicate);
    x86_vex(c, 1, 0, 0, dst_gpr, 1, 0, 0);
    me_emit_u8(c, 0x93);
    x86_modrm(c, 3, dst_gpr & 7, 1);
}

/* AVX-512VL masked integer blend: vpblendmd/vpblendmq with the opmask in k1. */
void x86_emit_vl_blend(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    x86_evex(c, 2, 1, (esz == 8) ? 1 : 0, dst, src2, src1, vl, 1, 0);
    me_emit_u8(c, 0x64);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vl_bcast_arith(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl) {
    c->tgt.used_avx512 = true;
    c->tgt.used_avx = true;
    if (is_double) x86_evex_ex(c, 1, 1, 1, dst, base, src1, vl, 1, 0, 0);
    else           x86_evex_ex(c, 1, 0, 0, dst, base, src1, vl, 1, 0, 0);
    uint8_t opc = (op_type == 1) ? 0x5C : ((op_type == 2) ? 0x59 : ((op_type == 3) ? 0x5E : 0x58));
    me_emit_u8(c, opc);
    int mod = ((base & 7) == 5) ? 1 : 0;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == 4) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, 0);
}

void x86_emit_v512_bcast_arith(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type) {
    x86_emit_vl_bcast_arith(c, dst, src1, base, is_double, op_type, 2);
}


void x86_emit_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (dst == src2 && dst != src1) {
        /* dst = src1 - dst  ==>  dst = -dst + src1 */
        x86_emit_neg(c, dst, dst);
        x86_alu(c, 0x01, dst, src1);
        return;
    }
    x86_mov_rr(c, dst, src1);
    x86_alu(c, 0x29, dst, src2);  /* sub dst, src2 */
}

void x86_emit_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    static const uint8_t imul[] = {0x0F, 0xAF};  /* imul r64, r/m64 */
    if (dst == src2) { int t = src1; src1 = src2; src2 = t; }
    x86_mov_rr(c, dst, src1);
    x86_rr(c, imul, 2, dst, src2);
}

void x86_emit_cqo(ZeroCCCompiler *c) {
    /* cqo - sign extend rax into rdx:rax */
    me_emit_u8(c, 0x48);
    me_emit_u8(c, 0x99);
}

