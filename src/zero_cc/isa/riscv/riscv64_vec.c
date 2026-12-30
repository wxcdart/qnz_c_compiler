/* RISC-V 64-bit raw (machine-code) RVV, 128-bit vector and __int128 emitters,
 * split out of riscv64.c */
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv_internal.h"

/* =========================================================================
 * RISC-V Vector Extension (RVV 1.0 - Sprint 204)
 * ========================================================================= */
void riscv64_emit_rvv_vsetivli_default(ZeroCCCompiler *c, int esz) {
    if (c && c->tgt.rvv_dynamic_vl) return;
    if (esz == 0)      riscv_emit_u32(c, 0xcc087057u);
    else if (esz == 1) riscv_emit_u32(c, 0xcc847057u);
    else if (esz == 2) riscv_emit_u32(c, 0xcd027057u);
    else               riscv_emit_u32(c, 0xcd817057u);
}

void riscv64_emit_rvv_vsetvli(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul) {
    if (c) c->tgt.rvv_dynamic_vl = true;
    /* vtype LMUL field: mf8=101 mf4=110 mf2=111 m1=000 m2=001 m4=010 m8=011 */
    uint32_t lmul_enc = (lmul < 0) ? (uint32_t)(8 + lmul) : (uint32_t)lmul;
    uint32_t zimm = 0xC0u | (uint32_t)((esz & 3) << 3) | (lmul_enc & 7u);
    uint32_t insn = (zimm << 20) | ((RV_REG(rs1) & 0x1Fu) << 15) | (7u << 12) | ((RV_REG(rd) & 0x1Fu) << 7) | 0x57u;
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vle(ZeroCCCompiler *c, int vd, int rs1, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x02000007u | (w << 12) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vse(ZeroCCCompiler *c, int vs3, int rs1, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x02000027u | (w << 12) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vs3) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

/* Sprint 680: scalable widening load. The loop runs e32/m1 with vl set
 * by vsetvli; vsetvli x0,x0 with the same SEW/LMUL ratio (e8/mf4 or
 * e16/mf2) keeps vl and VLMAX, so the narrow load fills exactly the
 * active lanes into the reserved v31 scratch, then vsext/vzext.vf4/vf2
 * widens to dword lanes and e32/m1 is restored. esz_sign = esz|sign<<8. */
void riscv64_emit_rvv_vle_widen(ZeroCCCompiler *c, int vd, int rs1, int esz_sign) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) {
        /* Sprint 693 FP mix (Zvfhmin opt-in only, gated in analysis):
         * the loop runs e64/m1; e32/mf2 is the same SEW/LMUL ratio,
         * so vsetvli zero,zero keeps vl, vle32 fills exactly the
         * active float lanes into v31, then vfwcvt.f.f.v widens to
         * double lanes under restored e64/m1. */
        riscv_emit_u32(c, 0x0d707057u); /* vsetvli zero,zero,e32,mf2,ta,ma */
        riscv_emit_u32(c, 0x02006007u | ((RV_REG(rs1) & 0x1Fu) << 15) | (31u << 7)); /* vle32.v v31,(rs1) */
        /* vfwcvt SEW is the source width: convert under e32/mf2
         * (dest group m1), then restore the loop e64/m1. Converting
         * under e64 is an illegal f64->f128 widening. */
        riscv_emit_u32(c, 0x4A061057u | (31u << 20) | ((RV_REG(vd) & 0x1Fu) << 7)); /* vfwcvt.f.f.v vd,v31 */
        riscv_emit_u32(c, 0x0d807057u); /* vsetvli zero,zero,e64,m1,ta,ma */
    } else if (esz == 2) {
        riscv_emit_u32(c, 0x0cf07057u); /* vsetvli zero,zero,e16,mf2,ta,ma */
        riscv_emit_u32(c, 0x02005007u | ((RV_REG(rs1) & 0x1Fu) << 15) | (31u << 7)); /* vle16.v v31,(rs1) */
        riscv_emit_u32(c, 0x0d007057u); /* vsetvli zero,zero,e32,m1,ta,ma */
        riscv_emit_u32(c, 0x4A002057u | (31u << 20) | ((sign ? 7u : 6u) << 15) | ((RV_REG(vd) & 0x1Fu) << 7)); /* vsext/vzext.vf2 */
    } else {
        riscv_emit_u32(c, 0x0c607057u); /* vsetvli zero,zero,e8,mf4,ta,ma */
        riscv_emit_u32(c, 0x02000007u | ((RV_REG(rs1) & 0x1Fu) << 15) | (31u << 7)); /* vle8.v v31,(rs1) */
        riscv_emit_u32(c, 0x0d007057u); /* vsetvli zero,zero,e32,m1,ta,ma */
        riscv_emit_u32(c, 0x4A002057u | (31u << 20) | ((sign ? 5u : 4u) << 15) | ((RV_REG(vd) & 0x1Fu) << 7)); /* vsext/vzext.vf4 */
    }
}

/* Sprint 680: scalable narrowing store. Copy the dword lanes to the
 * reserved even v16 (vnsrl source group), narrow through v31 with
 * vsetvli x0,x0 ratio-preserving vtype changes (vl kept), store the
 * narrow elements, restore e32/m1. Byte stores narrow twice. */
void riscv64_emit_rvv_vse_narrow(ZeroCCCompiler *c, int vs3, int rs1, int esz_in) {
    int esz = esz_in & 0xFF;
    if (esz == 4) {
        /* Sprint 693 FP mix (Zvfhmin opt-in only): narrow the e64/m1
         * double lanes through v31 with vfncvt.f.f.w, store the
         * active float lanes at the ratio-preserving e32/mf2 (vl
         * kept by vsetvli zero,zero), restore e64/m1. */
        /* vfncvt SEW is the destination width: switch to e32/mf2
         * first (source group m1), narrow, store, restore e64/m1. */
        riscv_emit_u32(c, 0x0d707057u); /* vsetvli zero,zero,e32,mf2,ta,ma */
        riscv_emit_u32(c, 0x4A0A1057u | ((RV_REG(vs3) & 0x1Fu) << 20) | (31u << 7)); /* vfncvt.f.f.w v31,vs3 */
        riscv_emit_u32(c, 0x02006027u | ((RV_REG(rs1) & 0x1Fu) << 15) | (31u << 7)); /* vse32.v v31,(rs1) */
        riscv_emit_u32(c, 0x0d807057u); /* vsetvli zero,zero,e64,m1,ta,ma */
        return;
    }
    riscv_emit_u32(c, 0x2A000057u | ((RV_REG(vs3) & 0x1Fu) << 20) | ((RV_REG(vs3) & 0x1Fu) << 15) | (16u << 7)); /* vor.vv v16,vs3,vs3 */
    riscv_emit_u32(c, 0x0cf07057u); /* vsetvli zero,zero,e16,mf2,ta,ma */
    riscv_emit_u32(c, 0xB2003057u | (16u << 20) | (31u << 7)); /* vnsrl.wi v31,v16,0 */
    if (esz == 2) {
        riscv_emit_u32(c, 0x02005027u | ((RV_REG(rs1) & 0x1Fu) << 15) | (31u << 7)); /* vse16.v v31,(rs1) */
    } else {
        riscv_emit_u32(c, 0x0c607057u); /* vsetvli zero,zero,e8,mf4,ta,ma */
        riscv_emit_u32(c, 0xB2003057u | (31u << 20) | (16u << 7)); /* vnsrl.wi v16,v31,0 */
        riscv_emit_u32(c, 0x02000027u | ((RV_REG(rs1) & 0x1Fu) << 15) | (16u << 7)); /* vse8.v v16,(rs1) */
    }
    riscv_emit_u32(c, 0x0d007057u); /* vsetvli zero,zero,e32,m1,ta,ma */
}

void riscv64_emit_rvv_vlse(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x0A000007u | (w << 12) | ((RV_REG(rs2) & 0x1Fu) << 20) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vsse(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x0A000027u | (w << 12) | ((RV_REG(rs2) & 0x1Fu) << 20) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vs3) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

/* Sprint 1418: esz bit 4 (auto-vectorizer indexed access) marks
 * element indices; vluxei/vsuxei take byte offsets, so scale by
 * 1<<esz into the reserved v31 scratch first. The explicit
 * __riscv_vluxei* intrinsics pass byte offsets with the bit clear. */
static int riscv64_rvv_index_reg(ZeroCCCompiler *c, int vs2, int esz) {
    if ((esz & 0x10) && (esz & 3)) {
        /* vsll.vi v31, vs2, esz&3 */
        riscv_emit_u32(c, 0x96003057u | ((RV_REG(vs2) & 0x1Fu) << 20) |
                              ((uint32_t)(esz & 3) << 15) | (31u << 7));
        return 31;
    }
    return vs2;
}

void riscv64_emit_rvv_vluxei(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz & 3);
    vs2 = riscv64_rvv_index_reg(c, vs2, esz);
    esz &= 3;
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x06000007u | (w << 12) | ((RV_REG(vs2) & 0x1Fu) << 20) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vsuxei(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz & 3);
    vs2 = riscv64_rvv_index_reg(c, vs2, esz);
    esz &= 3;
    uint32_t w = (esz == 0) ? 0 : (esz == 1) ? 5 : (esz == 2) ? 6 : 7;
    uint32_t insn = 0x06000027u | (w << 12) | ((RV_REG(vs2) & 0x1Fu) << 20) | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vs3) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vadd(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base = is_fp ? 0x02001057u : 0x02000057u;
    uint32_t insn = base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vsub(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base = is_fp ? 0x0A001057u : 0x0A000057u;
    uint32_t insn = base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vmul(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base = is_fp ? 0x92001057u : 0x96002057u;
    uint32_t insn = base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vdiv(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    /* is_fp: 1 = vfdiv, 2 = vdivu (Sprint 619), else vdiv */
    uint32_t base = (is_fp == 1) ? 0x82001057u : (is_fp == 2) ? 0x82002057u : 0x86002057u;
    uint32_t insn = base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}


/* Sprint 619: vrem (is_fp 0) / vremu (is_fp 2). */
void riscv64_emit_rvv_vrem(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base = (is_fp == 2) ? 0x8A002057u : 0x8E002057u;
    uint32_t insn = base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7);
    riscv_emit_u32(c, insn);
}

void riscv64_emit_rvv_vand(ZeroCCCompiler *c, int vd, int vs1, int vs2) {
    riscv64_emit_rvv_vsetivli_default(c, 2);
    riscv_emit_u32(c, 0x26000057u | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vor(ZeroCCCompiler *c, int vd, int vs1, int vs2) {
    riscv64_emit_rvv_vsetivli_default(c, 2);
    riscv_emit_u32(c, 0x2A000057u | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vxor(ZeroCCCompiler *c, int vd, int vs1, int vs2) {
    riscv64_emit_rvv_vsetivli_default(c, 2);
    riscv_emit_u32(c, 0x2E000057u | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vcmp(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base;
    if (is_fp) base = (cond == 0) ? 0x62001057u : 0x6E001057u;
    else       base = (cond == 0) ? 0x62000057u : 0x6E000057u;
    riscv_emit_u32(c, base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vredsum(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    uint32_t base = is_fp ? 0x06001057u : 0x02002057u;
    riscv_emit_u32(c, base | ((RV_REG(vs1) & 0x1Fu) << 20) | ((RV_REG(vs2) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vmv_v_x(ZeroCCCompiler *c, int vd, int rs1, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    riscv_emit_u32(c, 0x5E004057u | ((RV_REG(rs1) & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vfmv_v_f(ZeroCCCompiler *c, int vd, int fs1, int esz) {
    int src = RV_REG(fs1);
    if (esz == 2) {
        /* fcvt.s.d f15, fs1 — narrow via backend FP scratch f15 (fa5) so fs1 stays intact. */
        const int scratch = 15;
        riscv_emit_u32(c, rv64_FP(scratch, src, 1, 0x20, 7));
        src = scratch;
    }
    riscv64_emit_rvv_vsetivli_default(c, esz);
    riscv_emit_u32(c, 0x5E005057u | ((src & 0x1Fu) << 15) | ((RV_REG(vd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vmv_x_s(ZeroCCCompiler *c, int rd, int vs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    riscv_emit_u32(c, 0x42002057u | ((RV_REG(vs2) & 0x1Fu) << 20) | ((RV_REG(rd) & 0x1Fu) << 7));
}

void riscv64_emit_rvv_vfmv_f_s(ZeroCCCompiler *c, int fd, int vs2, int esz) {
    riscv64_emit_rvv_vsetivli_default(c, esz);
    riscv_emit_u32(c, 0x42001057u | ((RV_REG(vs2) & 0x1Fu) << 20) | ((RV_REG(fd) & 0x1Fu) << 7));
    if (esz == 2) {
        /* fcvt.d.s fd, fd */
        riscv_emit_u32(c, 0x42000053u | ((RV_REG(fd) & 0x1Fu) << 15) | ((RV_REG(fd) & 0x1Fu) << 7));
    }
}

void riscv64_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (esz & 0x10) {
        /* Sprint 1418: scalable accumulator (imm bit 4): reduce every
         * VLMAX lane. The ambient vl at loop exit is the tail
         * stripmine width, so a plain vredsum dropped the upper
         * accumulator lanes. */
        esz &= 3;
        uint32_t zimm = 0xC0u | ((uint32_t)esz << 3); /* e{8,16,32,64}, m1, ta, ma */
        riscv_emit_u32(c, (zimm << 20) | (7u << 12) | (30u << 7) | 0x57u); /* vsetvli t5, zero */
    } else {
        riscv64_emit_rvv_vsetivli_default(c, esz);
    }
    int v_scratch = 16;
    int v_zero = 31;
    /* vredsum/vfredusum add the seed register's lane 0 to the lane sum;
     * seeding with src itself counted lane 0 twice (Sprint 564). v16/v31
     * are reserved emitter scratch (target_traits reserved_vec_mask). */
    riscv64_emit_rvv_vxor(c, v_zero, v_zero, v_zero);
    riscv64_emit_rvv_vredsum(c, v_scratch, src, v_zero, esz, is_fp);
    if (is_fp) {
        riscv64_emit_rvv_vfmv_f_s(c, dst, v_scratch, esz);
    } else {
        riscv64_emit_rvv_vmv_x_s(c, dst, v_scratch, esz);
    }
}

/* Sprint 1418: esz is element size in bytes (1/2/4/8); the old
 * (esz == 8 ? 3 : 2) mapping loaded/stored e32 lanes for byte and
 * short elements, so a stride-0 runtime splat repeated the scalar's
 * 4-byte pattern (only every fourth byte got the addend). Map to
 * the esz code so vlse8/vlse16 fill all 16 byte / 8 short lanes. */
static int riscv64_v128_strided_esz_code(int esz) {
    return esz == 1 ? 0 : esz == 2 ? 1 : esz == 8 ? 3 : 2;
}

void riscv64_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz) {
    riscv64_emit_mov_imm(c, 30, stride);  /* x30 = t5 */
    riscv64_emit_rvv_vlse(c, dst, base, 30, riscv64_v128_strided_esz_code(esz));
}

void riscv64_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz) {
    riscv64_emit_mov_imm(c, 30, stride);  /* x30 = t5 */
    riscv64_emit_rvv_vsse(c, src, base, 30, riscv64_v128_strided_esz_code(esz));
}


/* Sprint 619: unit-stride narrow load widened to 4 dword lanes via the
 * reserved v31 scratch (widening dest must not overlap the narrow source
 * group). esz_sign = esz | sign<<8. */
void riscv64_emit_v128_load_widen(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) { /* Sprint 646 FP: vfwcvt 2 float -> 2 double via v31 */
        if (stride != 4) riscv64_emit_mov_imm(c, 30, stride);
        riscv_emit_u32(c, 0xcd717057u); /* vsetivli zero,2,e32,mf2 */
        if (stride != 4)
            riscv_emit_u32(c, 0x0A006007u | (30u << 20) | ((base & 0x1Fu) << 15) | (31u << 7)); /* vlse32 */
        else
            riscv_emit_u32(c, 0x02006007u | ((base & 0x1Fu) << 15) | (31u << 7)); /* vle32 */
        /* Sprint 693: vfwcvt SEW is the source width, so convert
         * under the e32/mf2 set above (the old e64 switch made it
         * an illegal f64->f128 widening; unreachable before 693). */
        riscv_emit_u32(c, 0x4A061057u | (31u << 20) | ((RV_REG(dst) & 0x1Fu) << 7)); /* vfwcvt.f.f.v */
        riscv64_emit_rvv_vsetivli_default(c, 2);
        return;
    }
    if (stride != esz) riscv64_emit_mov_imm(c, 30, stride); /* x30 = t5, vlse stride */
    if (esz == 2) {
        riscv_emit_u32(c, 0xcc847057u); /* vsetivli zero,4,e16,m1 */
        if (stride != esz)
            riscv_emit_u32(c, 0x0A005007u | (30u << 20) | ((base & 0x1Fu) << 15) | (31u << 7)); /* vlse16.v v31,(base),x30 */
        else
            riscv_emit_u32(c, 0x02005007u | ((base & 0x1Fu) << 15) | (31u << 7)); /* vle16.v v31,(base) */
        riscv64_emit_rvv_vsetivli_default(c, 2);
        riscv_emit_u32(c, 0x4A002057u | (31u << 20) | ((sign ? 7u : 6u) << 15) | ((RV_REG(dst) & 0x1Fu) << 7)); /* vsext/vzext.vf2 v31 */
    } else {
        riscv_emit_u32(c, 0xcc027057u); /* vsetivli zero,4,e8,m1 */
        if (stride != esz)
            riscv_emit_u32(c, 0x0A000007u | (30u << 20) | ((base & 0x1Fu) << 15) | (31u << 7)); /* vlse8.v v31,(base),x30 */
        else
            riscv_emit_u32(c, 0x02000007u | ((base & 0x1Fu) << 15) | (31u << 7)); /* vle8.v v31,(base) */
        riscv64_emit_rvv_vsetivli_default(c, 2);
        riscv_emit_u32(c, 0x4A002057u | (31u << 20) | ((sign ? 5u : 4u) << 15) | ((RV_REG(dst) & 0x1Fu) << 7)); /* vsext/vzext.vf4 v31 */
    }
    riscv64_emit_rvv_vsetivli_default(c, 2);
}

/* Sprint 619: truncating store of the low esz bytes per dword lane.
 * vsse16/vsse8 would store the register's narrow-element layout, not
 * truncated dword lanes, and vnsrl narrowing needs an even source
 * register group; extract each lane through the reserved v31/x30
 * scratch instead. */
void riscv64_emit_v128_store_narrow(ZeroCCCompiler *c, int src, int base, int stride, int esz_in) {
    int esz = esz_in & 0xFF;
    if (esz == 4) { /* Sprint 646 FP: vfncvt via v31 */
        if (stride != 4) riscv64_emit_mov_imm(c, 30, stride);
        /* Sprint 693: vfncvt SEW is the destination width (e32/mf2,
         * source group m1); the old e64-first order was illegal. */
        riscv_emit_u32(c, 0xcd717057u); /* vsetivli zero,2,e32,mf2 */
        riscv_emit_u32(c, 0x4A0A1057u | ((RV_REG(src) & 0x1Fu) << 20) | (31u << 7)); /* vfncvt.f.f.w v31,src */
        if (stride != 4)
            riscv_emit_u32(c, 0x0A006027u | (30u << 20) | ((base & 0x1Fu) << 15) | (31u << 7)); /* vsse32 */
        else
            riscv_emit_u32(c, 0x02006027u | ((base & 0x1Fu) << 15) | (31u << 7)); /* vse32 */
        riscv64_emit_rvv_vsetivli_default(c, 2);
        return;
    }
    riscv64_emit_rvv_vsetivli_default(c, 2);
    for (int lane = 0; lane < 4; lane++) {
        if (lane > 0) {
            /* vslidedown.vi v31, src, lane */
            riscv_emit_u32(c, 0x3E003057u | ((RV_REG(src) & 0x1Fu) << 20) |
                              ((uint32_t)lane << 15) | (31u << 7));
            /* vmv.x.s x30, v31 */
            riscv_emit_u32(c, 0x42002057u | (31u << 20) | (30u << 7));
        } else {
            riscv_emit_u32(c, 0x42002057u | ((RV_REG(src) & 0x1Fu) << 20) | (30u << 7));
        }
        int32_t off = lane * stride;
        uint32_t f3 = (esz == 2) ? 1u : 0u; /* sh / sb */
        riscv_emit_u32(c, (((uint32_t)off >> 5) << 25) | (30u << 20) |
                          ((base & 0x1Fu) << 15) | (f3 << 12) |
                          (((uint32_t)off & 0x1Fu) << 7) | 0x23u);
    }
}

void riscv64_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz) {
    /* OP_V128_GATHER indices are element indices (Sprint 1418). */
    int rvv_esz = ((esz == 8) ? 3 : 2) | 0x10;
    riscv64_emit_rvv_vluxei(c, dst, base, idx, rvv_esz);
}

void riscv64_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz) {
    int rvv_esz = ((esz == 8) ? 3 : 2) | 0x10;
    riscv64_emit_rvv_vsuxei(c, src, base, idx, rvv_esz);
}

void riscv64_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz) {
    (void)esz;
    int scratch = 31; /* v31 */
    riscv64_emit_rvv_vand(c, dst, src_true, mask);
    /* vnot.v v31, mask (vxor.vi with -1); the old vxor.vv against
     * register -1 read v31 itself. */
    riscv64_emit_rvv_vsetivli_default(c, 2);
    riscv_emit_u32(c, 0x2E003057u | ((uint32_t)(31 & 0x1F) << 15) |
                      ((RV_REG(mask) & 0x1Fu) << 20) | ((uint32_t)scratch << 7));
    riscv64_emit_rvv_vand(c, scratch, src_false, scratch);
    riscv64_emit_rvv_vor(c, dst, dst, scratch);
}

void riscv64_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp) {
    /* Sprint 569: OP_V128_CMP cond is a CC_* code (unsigned = signed+6)
     * and the result is an all-ones lane mask for OP_V128_SELECT. The
     * old path forwarded the CC code to riscv64_emit_rvv_vcmp, whose
     * cond convention is 0=eq/1=lt (the __riscv_vms* builtin), and left
     * packed mask bits in dst. Compare into v0 (reserved mask reg),
     * then expand bits to lane masks: dst = 0 + (1 masked by v0),
     * negated. v16 is reserved emitter scratch. */
    int rvv_esz = (esz == 8 || esz == 3) ? 3 : 2;
    int first = src1, second = src2;
    uint32_t base;
    if (is_fp) {
        switch (cond) {
            case CC_EQ: base = 0x62001057u; break; /* vmfeq */
            case CC_NE: base = 0x72001057u; break; /* vmfne */
            case CC_GT: case CC_FLT_GT: base = 0x6E001057u; first = src2; second = src1; break;
            case CC_GE: case CC_FLT_GE: base = 0x66001057u; first = src2; second = src1; break;
            case CC_LE: case CC_FLT_LE: base = 0x66001057u; break; /* vmfle */
            default: base = 0x6E001057u; break; /* vmflt */
        }
    } else {
        switch (cond) {
            case CC_EQ: base = 0x62000057u; break; /* vmseq */
            case CC_NE: base = 0x66000057u; break; /* vmsne */
            case CC_GT: base = 0x6E000057u; first = src2; second = src1; break;
            case CC_GE: base = 0x76000057u; first = src2; second = src1; break;
            case CC_LE: base = 0x76000057u; break; /* vmsle */
            case CC_FLT_GT: base = 0x6A000057u; first = src2; second = src1; break;
            case CC_FLT_GE: base = 0x72000057u; first = src2; second = src1; break;
            case CC_FLT_LT: base = 0x6A000057u; break; /* vmsltu */
            case CC_FLT_LE: base = 0x72000057u; break; /* vmsleu */
            default: base = 0x6E000057u; break; /* vmslt */
        }
    }
    riscv64_emit_rvv_vsetivli_default(c, rvv_esz);
    riscv_emit_u32(c, base | ((RV_REG(first) & 0x1Fu) << 20) |
                      ((RV_REG(second) & 0x1Fu) << 15));
    riscv_emit_u32(c, 0x5E003057u | ((RV_REG(dst) & 0x1Fu) << 7)); /* vmv.v.i dst, 0 */
    riscv_emit_u32(c, 0x5E003057u | (1u << 15) | (16u << 7));      /* vmv.v.i v16, 1 */
    riscv_emit_u32(c, 0x00000057u | ((RV_REG(dst) & 0x1Fu) << 20) |
                      (16u << 15) | ((RV_REG(dst) & 0x1Fu) << 7)); /* vadd.vv dst, dst, v16, v0.t */
    riscv_emit_u32(c, 0x0E004057u | ((RV_REG(dst) & 0x1Fu) << 20) |
                      ((RV_REG(dst) & 0x1Fu) << 7));               /* vneg.v dst, dst */
}



/* ---- GNU __int128 (Sprint 109): (lo,hi) GPR-pair decompositions ----
 * On RISC-V a REG_CLASS_GPR128 value always spills (regalloc returns -1)
 * and no current test exercises 128-bit integers on this ISA, so these are
 * best-effort (lo,hi) decompositions built from the 64-bit M/D-ext
 * primitives (RISC-V has no carry-flag add, so carry/borrow are computed
 * with sltu). mul128 uses the t0/t1 scratch regs (assumed free - the
 * spill-only path never keeps them live as 128-bit operand halves). */
void riscv64_emit_add128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    if (dlo == alo) {
        riscv64_emit_mov_reg(c, 5, alo);                 /* t0 = alo */
        riscv64_emit_add(c, dlo, alo, blo);              /* dlo = alo + blo */
        riscv_emit_u32(c, rv64_R(RV_REG(5), RV_REG(dlo), RV_REG(5), 3, 0)); /* sltu t0, dlo, t0 (carry: sum < addend) */
    } else {
        riscv64_emit_add(c, dlo, alo, blo);              /* dlo = alo + blo */
        riscv_emit_u32(c, rv64_R(RV_REG(5), RV_REG(dlo), RV_REG(alo), 3, 0)); /* sltu t0, dlo, alo (carry: sum < addend; funct3=3 = SLTU, NOT 2=SLT) */
    }
    riscv64_emit_add(c, dhi, ahi, bhi);
    riscv64_emit_add(c, dhi, dhi, 5);                 /* dhi += carry */
}
void riscv64_emit_sub128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv_emit_u32(c, rv64_R(RV_REG(5), RV_REG(alo), RV_REG(blo), 3, 0)); /* sltu t0, alo, blo (borrow: minuend < subtrahend; must precede sub in case dlo == alo) */
    riscv64_emit_sub(c, dlo, alo, blo);              /* dlo = alo - blo */
    riscv64_emit_sub(c, dhi, ahi, bhi);
    riscv64_emit_sub(c, dhi, dhi, 5);                 /* dhi -= borrow */
}
void riscv64_emit_mul128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    /* low 128 bits of a 128x128 product (unsigned): */
    riscv64_emit_mul(c, dlo, alo, blo);              /* dlo = lo(alo*blo) */
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(alo), RV_REG(blo), 3, 1)); /* mulhu dhi, alo, blo */
    riscv64_emit_mul(c, 5, alo, bhi);                /* t0 = lo(alo*bhi) */
    riscv64_emit_add(c, dhi, dhi, 5);
    riscv64_emit_mul(c, 5, ahi, blo);                /* t0 = lo(ahi*blo) */
    riscv64_emit_add(c, dhi, dhi, 5);
}

void riscv64_emit_mul128_spilled(ZeroCCCompiler *c,
                                        int32_t d_lo, int32_t d_hi,
                                        int32_t a_lo, int32_t a_hi,
                                        int32_t b_lo, int32_t b_hi) {
    /* Spilled MUL128 (Sprint 109): all operands live in frame slots. Uses
     * only the reserved 128-bit scratch registers (never hold a live
     * value): pair0 (plo,phi) and pair1.lo (b1). */
    int base = zero_cc_frame_base_reg(c);
    int plo = BE(c)->g128_scratch_lo[0], phi = BE(c)->g128_scratch_hi[0];
    int b1 = BE(c)->g128_scratch_lo[1];
    /* P0 = a_lo * b_lo */
    BE(c)->core.emit_load(c, plo, base, a_lo);
    BE(c)->core.emit_load(c, b1, base, b_lo);
    riscv_emit_u32(c, rv64_R(RV_REG(phi), RV_REG(plo), RV_REG(b1), 3, 1)); /* mulhu phi, plo, b1 */
    riscv64_emit_mul(c, b1, plo, b1);                    /* b1 = P0.lo */
    BE(c)->core.emit_store(c, b1, base, d_lo);
    BE(c)->core.emit_store(c, phi, base, d_hi);
    /* P1 = a_lo * b_hi; dhi += P1.lo */
    BE(c)->core.emit_load(c, b1, base, b_hi);
    riscv64_emit_mul(c, phi, plo, b1);                   /* phi = P1.lo */
    BE(c)->core.emit_load(c, b1, base, d_hi);
    riscv64_emit_add(c, b1, b1, phi);
    BE(c)->core.emit_store(c, b1, base, d_hi);
    /* P2 = a_hi * b_lo; dhi += P2.lo */
    BE(c)->core.emit_load(c, plo, base, a_hi);
    BE(c)->core.emit_load(c, b1, base, b_lo);
    riscv64_emit_mul(c, phi, plo, b1);                   /* phi = P2.lo */
    BE(c)->core.emit_load(c, b1, base, d_hi);
    riscv64_emit_add(c, b1, b1, phi);
    BE(c)->core.emit_store(c, b1, base, d_hi);
}
/* MUL128 with an arbitrary mix of register-pair / frame-slot operands
 * (Sprint 109 1-scratch-pair fix). Uses only the reserved 128-bit scratch
 * registers (t1=pair0.lo, t3=pair0.hi, t4=pair1.lo, t5=pair1.hi); d is
 * written from scratch, so d may alias a or b. */
void riscv64_emit_mul128_mixed(ZeroCCCompiler *c,
                                      int d_mem, int d_lo, int d_hi,
                                      int a_mem, int a_lo, int a_hi,
                                      int b_mem, int b_lo, int b_hi) {
    int base = zero_cc_frame_base_reg(c);
    int t1 = BE(c)->g128_scratch_lo[0], t3 = BE(c)->g128_scratch_hi[0];
    int t4 = BE(c)->g128_scratch_lo[1], t5 = BE(c)->g128_scratch_hi[1];
    /* mv dst, src (add rd, rs, x0) */
    #define RV_MV(dst, src) riscv_emit_u32(c, rv64_R(RV_REG(dst), 0, RV_REG(src), 0, 0))
    #define RV_LOAD(reg, home, is_mem) \
        do { if (is_mem) BE(c)->core.emit_load(c, (reg), base, (home)); \
             else RV_MV(reg, home); } while (0)
    /* P0 = a_lo * b_lo */
    RV_LOAD(t1, a_lo, a_mem);
    RV_LOAD(t4, b_lo, b_mem);
    riscv_emit_u32(c, rv64_R(RV_REG(t3), RV_REG(t1), RV_REG(t4), 3, 1)); /* mulhu t3, t1, t4 */
    riscv64_emit_mul(c, t5, t1, t4);                    /* t5 = P0.lo */
    if (d_mem) {
        BE(c)->core.emit_store(c, t5, base, d_lo);
        BE(c)->core.emit_store(c, t3, base, d_hi);
    } else {
        RV_MV(d_lo, t5);
        RV_MV(d_hi, t3);
    }
    /* P1 = a_lo * b_hi; d_hi += P1.lo (t1 still holds a_lo) */
    RV_LOAD(t4, b_hi, b_mem);
    riscv64_emit_mul(c, t3, t1, t4);                    /* t3 = P1.lo */
    if (d_mem) {
        BE(c)->core.emit_load(c, t4, base, d_hi);
        riscv64_emit_add(c, t4, t4, t3);
        BE(c)->core.emit_store(c, t4, base, d_hi);
    } else {
        riscv64_emit_add(c, d_hi, d_hi, t3);
    }
    /* P2 = a_hi * b_lo; d_hi += P2.lo */
    RV_LOAD(t1, a_hi, a_mem);
    RV_LOAD(t4, b_lo, b_mem);
    riscv64_emit_mul(c, t3, t1, t4);                    /* t3 = P2.lo */
    if (d_mem) {
        BE(c)->core.emit_load(c, t4, base, d_hi);
        riscv64_emit_add(c, t4, t4, t3);
        BE(c)->core.emit_store(c, t4, base, d_hi);
    } else {
        riscv64_emit_add(c, d_hi, d_hi, t3);
    }
    #undef RV_MV
    #undef RV_LOAD
}
void riscv64_emit_and128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_and(c, dlo, alo, blo); riscv64_emit_and(c, dhi, ahi, bhi);
}
void riscv64_emit_or128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_or(c, dlo, alo, blo); riscv64_emit_or(c, dhi, ahi, bhi);
}
void riscv64_emit_xor128(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_xor(c, dlo, alo, blo); riscv64_emit_xor(c, dhi, ahi, bhi);
}
void riscv64_emit_not128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), RV_REG(slo), 4, -1, 0x13));  /* xori dlo, slo, -1 */
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(shi), 4, -1, 0x13));  /* xori dhi, shi, -1 */
}
void riscv64_emit_neg128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv_emit_u32(c, rv64_R(RV_REG(5), RV_REG(0), RV_REG(slo), 3, 0)); /* sltu t0, 0, slo (borrow of 0-slo = slo!=0; funct3=3 = SLTU; must precede sub) */
    riscv64_emit_sub(c, dlo, 0, slo);                /* dlo = 0 - slo */
    riscv64_emit_sub(c, dhi, 0, shi);
    riscv64_emit_sub(c, dhi, dhi, 5);                /* dhi -= borrow */
}
void riscv64_emit_mov128(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv64_emit_mov_reg(c, dlo, slo); riscv64_emit_mov_reg(c, dhi, shi);
}
void riscv64_emit_load128(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset) {
    /* Aliasing: if dlo == base, load the hi half first; the self-referential
     * lo load `ld dlo, 0(base)` is safe on RISC-V. */
    if (dlo == base) {
        riscv64_emit_load(c, dhi, base, offset + 8);
        riscv64_emit_load(c, dlo, base, offset);
    } else {
        riscv64_emit_load(c, dlo, base, offset);
        riscv64_emit_load(c, dhi, base, offset + 8);
    }
}
void riscv64_emit_store128(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset) {
    riscv64_emit_store(c, slo, base, offset);
    riscv64_emit_store(c, shi, base, offset + 8);
}
void riscv64_emit_zext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    riscv64_emit_mov_reg(c, dlo, src);
    riscv64_emit_mov_imm(c, dhi, 0);
}
void riscv64_emit_sext64_128(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    riscv64_emit_mov_reg(c, dlo, src);
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(src), 5, 63, 0x13) | (1u << 30)); /* srai dhi, src, 63 */
}
void riscv64_emit_trunc128_64(ZeroCCCompiler *c, int dst, int slo) {
    riscv64_emit_mov_reg(c, dst, slo);
}
void riscv64_emit_mov128_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm) {
    riscv64_emit_mov_imm(c, dlo, imm);
    riscv64_emit_mov_imm(c, dhi, 0);
}


/* Sprint 657: dword-lane multiply-high / shift-right-immediate (RVV). */
void riscv64_emit_v128_mulhi(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned) {
    riscv64_emit_rvv_vsetivli_default(c, 2);
    uint32_t base = is_unsigned ? 0x92002057u : 0x9E002057u; /* vmulhu.vv / vmulh.vv */
    riscv_emit_u32(c, base | ((RV_REG(src1) & 0x1Fu) << 20) |
                      ((RV_REG(src2) & 0x1Fu) << 15) | ((uint32_t)(dst & 0x1F) << 7));
}

void riscv64_emit_v128_shr_imm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith) {
    riscv64_emit_rvv_vsetivli_default(c, 2);
    uint32_t base = is_arith ? 0xA6003057u : 0xA2003057u; /* vsra.vi / vsrl.vi */
    riscv_emit_u32(c, base | ((RV_REG(src) & 0x1Fu) << 20) |
                      ((uint32_t)(shift & 31) << 15) | ((uint32_t)(dst & 0x1F) << 7));
}
