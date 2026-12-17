/* x86-64 128-bit vector helpers (horizontal reductions, lane insert, strided load/store, gather/scatter, select, compare), split out of x86_64.c */
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"

/* Horizontal SIMD Vector Reductions (Sprint 210) */
void x86_emit_haddps_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x7C);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_haddpd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x7C);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_phaddd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x02);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_movd_xmm_to_gpr(ZeroCCCompiler *c, int dst_gpr, int src_xmm) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (src_xmm >> 3) & 1, 0, (dst_gpr >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x7E);
    x86_modrm(c, 3, src_xmm & 7, dst_gpr & 7);
}

void x86_emit_movhlps_rr(ZeroCCCompiler *c, int dst, int src) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x12);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_minps_rr(ZeroCCCompiler *c, int dst, int src) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5D);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_maxps_rr(ZeroCCCompiler *c, int dst, int src) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5F);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_minss_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5D);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_maxss_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5F);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_shufps_rr(ZeroCCCompiler *c, int dst, int src, uint8_t imm) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xC6);
    x86_modrm(c, 3, dst & 7, src & 7);
    me_emit_u8(c, imm);
}

void x86_emit_pshufd_rr(ZeroCCCompiler *c, int dst, int src, uint8_t imm) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x70);
    x86_modrm(c, 3, dst & 7, src & 7);
    me_emit_u8(c, imm);
}

void x86_emit_pminsd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x39);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_pmaxsd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x3D);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_v128_hadd(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (esz == 3) {
            if (dst != src) x86_emit_vmovaps(c, dst, src);
            x86_emit_haddpd_rr(c, dst, dst);
        } else {
            if (dst != src) x86_emit_vmovaps(c, dst, src);
            x86_emit_haddps_rr(c, dst, dst);
            x86_emit_haddps_rr(c, dst, dst);
            x86_emit_fp_cvtss2sd(c, dst, dst);
        }
    } else {
        int scratch = 15; /* xmm15 */
        x86_emit_vmovaps(c, scratch, src);
        x86_emit_phaddd_rr(c, scratch, scratch);
        x86_emit_phaddd_rr(c, scratch, scratch);
        x86_emit_movd_xmm_to_gpr(c, dst, scratch);
        /* Sprint 646: sign-extend like the asm twin's movslq; movd
         * alone zero-extends, corrupting a 64-bit accumulator whose
         * 32-bit lane sum is negative. */
        x86_rex(c, 1, (dst >> 3) & 1, 0, (dst >> 3) & 1);
        me_emit_u8(c, 0x63);
        x86_modrm(c, 3, dst & 7, dst & 7);
    }
}

void x86_emit_v128_hmin(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (dst != src) x86_emit_vmovaps(c, dst, src);
        x86_emit_movhlps_rr(c, 15, dst);
        if (esz == 3) {
            me_emit_u8(c, 0xF2);
            x86_rex(c, 0, (dst >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x5D);
            x86_modrm(c, 3, dst & 7, 15 & 7);
        } else {
            x86_emit_minps_rr(c, dst, 15);
            x86_emit_shufps_rr(c, 15, dst, 1);
            x86_emit_minss_rr(c, dst, 15);
            x86_emit_fp_cvtss2sd(c, dst, dst);
        }
    } else {
        x86_emit_vmovaps(c, 15, src);
        x86_emit_pshufd_rr(c, 14, 15, 0xEE);
        x86_emit_pminsd_rr(c, 15, 14);
        x86_emit_pshufd_rr(c, 14, 15, 0x55);
        x86_emit_pminsd_rr(c, 15, 14);
        x86_emit_movd_xmm_to_gpr(c, dst, 15);
    }
}

void x86_emit_v128_hmax(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp) {
    if (is_fp) {
        if (dst != src) x86_emit_vmovaps(c, dst, src);
        x86_emit_movhlps_rr(c, 15, dst);
        if (esz == 3) {
            me_emit_u8(c, 0xF2);
            x86_rex(c, 0, (dst >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x5F);
            x86_modrm(c, 3, dst & 7, 15 & 7);
        } else {
            x86_emit_maxps_rr(c, dst, 15);
            x86_emit_shufps_rr(c, 15, dst, 1);
            x86_emit_maxss_rr(c, dst, 15);
            x86_emit_fp_cvtss2sd(c, dst, dst);
        }
    } else {
        x86_emit_vmovaps(c, 15, src);
        x86_emit_pshufd_rr(c, 14, 15, 0xEE);
        x86_emit_pmaxsd_rr(c, 15, 14);
        x86_emit_pshufd_rr(c, 14, 15, 0x55);
        x86_emit_pmaxsd_rr(c, 15, 14);
        x86_emit_movd_xmm_to_gpr(c, dst, 15);
    }
}

static inline void x86_pinsrd(ZeroCCCompiler *c, int xmm_dst, int base, int32_t disp, uint8_t lane) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (xmm_dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x3A);
    me_emit_u8(c, 0x22);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (disp >= -128 && disp <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, xmm_dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
    me_emit_u8(c, lane);
}

static inline void x86_pinsrq(ZeroCCCompiler *c, int xmm_dst, int base, int32_t disp, uint8_t lane) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 1, (xmm_dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x3A);
    me_emit_u8(c, 0x22);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (disp >= -128 && disp <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, xmm_dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
    me_emit_u8(c, lane);
}

static inline void x86_pextrd(ZeroCCCompiler *c, int xmm_src, int base, int32_t disp, uint8_t lane) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (xmm_src >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x3A);
    me_emit_u8(c, 0x16);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (disp >= -128 && disp <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, xmm_src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
    me_emit_u8(c, lane);
}

static inline void x86_pextrq(ZeroCCCompiler *c, int xmm_src, int base, int32_t disp, uint8_t lane) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 1, (xmm_src >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x3A);
    me_emit_u8(c, 0x16);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (disp >= -128 && disp <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, xmm_src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
    me_emit_u8(c, lane);
}

/* 66 [0F 3A | 0F] op /r ib with a [base + disp] memory operand, for the 1/2-byte
 * strided lane moves (pinsrb 3A/20, pinsrw 0F/C4, pextrb 3A/14, pextrw 3A/15). */
void x86_xmm_lane_mem(ZeroCCCompiler *c, bool three_byte, uint8_t op, int xmm, int base, int32_t disp, uint8_t lane) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (xmm >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    if (three_byte) me_emit_u8(c, 0x3A);
    me_emit_u8(c, op);
    int mod;
    if (disp == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (disp >= -128 && disp <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, xmm & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)disp);
    else if (mod == 2) me_emit_u32(c, (uint32_t)disp);
    me_emit_u8(c, lane);
}

void x86_emit_v128_load_strided(ZeroCCCompiler *c, int dst, int base, int stride, int esz) {
    if (esz == 1 || esz == 2) {
        int lanes = 16 / esz;
        for (int lane = 0; lane < lanes; lane++) {
            if (esz == 2) x86_xmm_lane_mem(c, false, 0xC4, dst, base, lane * stride, (uint8_t)lane);
            else x86_xmm_lane_mem(c, true, 0x20, dst, base, lane * stride, (uint8_t)lane);
        }
        return;
    }
    if (esz == 8) {
        me_emit_u8(c, 0xF2);
        x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x10);
        int mod = (base & 7) == X86_RBP ? 1 : 0;
        x86_modrm(c, mod, dst & 7, base & 7);
        if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
        if (mod == 1) me_emit_u8(c, 0);

        x86_pinsrq(c, dst, base, stride, 1);
    } else {
        me_emit_u8(c, 0xF3);
        x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x10);
        int mod = (base & 7) == X86_RBP ? 1 : 0;
        x86_modrm(c, mod, dst & 7, base & 7);
        if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
        if (mod == 1) me_emit_u8(c, 0);

        for (int lane = 1; lane < 4; lane++) {
            x86_pinsrd(c, dst, base, lane * stride, (uint8_t)lane);
        }
    }
}

void x86_emit_v128_store_strided(ZeroCCCompiler *c, int src, int base, int stride, int esz) {
    if (esz == 1 || esz == 2) {
        int lanes = 16 / esz;
        for (int lane = 0; lane < lanes; lane++)
            x86_xmm_lane_mem(c, true, esz == 2 ? 0x15 : 0x14, src, base, lane * stride, (uint8_t)lane);
        return;
    }
    if (esz == 8) {
        me_emit_u8(c, 0xF2);
        x86_rex(c, 0, (src >> 3) & 1, 0, (base >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x11);
        int mod = (base & 7) == X86_RBP ? 1 : 0;
        x86_modrm(c, mod, src & 7, base & 7);
        if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
        if (mod == 1) me_emit_u8(c, 0);

        x86_pextrq(c, src, base, stride, 1);
    } else {
        me_emit_u8(c, 0xF3);
        x86_rex(c, 0, (src >> 3) & 1, 0, (base >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x11);
        int mod = (base & 7) == X86_RBP ? 1 : 0;
        x86_modrm(c, mod, src & 7, base & 7);
        if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
        if (mod == 1) me_emit_u8(c, 0);

        for (int lane = 1; lane < 4; lane++) {
            x86_pextrd(c, src, base, lane * stride, (uint8_t)lane);
        }
    }
}


/* Sprint 619: load 4 narrow elements (esz 1/2, spaced stride) into the low
 * byte/word lanes, then pmovsx/pmovzx to dword lanes. esz_sign = esz | sign<<8. */
void x86_emit_v128_load_widen(ZeroCCCompiler *c, int dst, int base, int stride, int esz_sign) {
    int esz = esz_sign & 0xFF;
    int sign = (esz_sign >> 8) & 1;
    if (esz == 4) { /* Sprint 646 FP: 2 float lanes -> 2 double lanes */
        for (int lane = 0; lane < 2; lane++)
            x86_xmm_lane_mem(c, true, 0x22, dst, base, lane * stride, (uint8_t)lane); /* pinsrd */
        x86_rex(c, 0, (dst >> 3) & 1, 0, (dst >> 3) & 1);
        me_emit_u8(c, 0x0F); me_emit_u8(c, 0x5A); /* cvtps2pd */
        me_emit_u8(c, (uint8_t)(0xC0 | ((dst & 7) << 3) | (dst & 7)));
        return;
    }
    for (int lane = 0; lane < 4; lane++) {
        if (esz == 2) x86_xmm_lane_mem(c, false, 0xC4, dst, base, lane * stride, (uint8_t)lane);
        else x86_xmm_lane_mem(c, true, 0x20, dst, base, lane * stride, (uint8_t)lane);
    }
    /* pmovsxwd/zxwd (23/33) or pmovsxbd/zxbd (21/31): 66 0F 38 op /r */
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, (uint8_t)(esz == 2 ? (sign ? 0x23 : 0x33) : (sign ? 0x21 : 0x31)));
    me_emit_u8(c, (uint8_t)(0xC0 | ((dst & 7) << 3) | (dst & 7)));
}

/* Sprint 619: store the low esz bytes of each dword lane, spaced stride. */
void x86_emit_v128_store_narrow(ZeroCCCompiler *c, int src, int base, int stride, int esz_in) {
    int esz = esz_in & 0xFF;
    if (esz == 4) { /* Sprint 646 FP: 2 double lanes -> 2 float lanes via xmm15 */
        me_emit_u8(c, 0x66);
        x86_rex(c, 0, 1, 0, (src >> 3) & 1);
        me_emit_u8(c, 0x0F); me_emit_u8(c, 0x5A); /* cvtpd2ps xmm15, src */
        me_emit_u8(c, (uint8_t)(0xC0 | (7 << 3) | (src & 7)));
        for (int lane = 0; lane < 2; lane++)
            x86_xmm_lane_mem(c, true, 0x16, 15, base, lane * stride, (uint8_t)lane); /* pextrd */
        return;
    }
    for (int lane = 0; lane < 4; lane++) {
        int sub_lane = (esz == 2) ? lane * 2 : lane * 4;
        x86_xmm_lane_mem(c, true, esz == 2 ? 0x15 : 0x14, src, base, lane * stride, (uint8_t)sub_lane);
    }
}

void x86_emit_v128_gather(ZeroCCCompiler *c, int dst, int base, int idx, int esz) {
    /* r10 is this emitter's address scratch. A spilled base is reloaded into
     * r10 by the caller, so copy it to r11 first or the lane address math
     * below overwrites the base. */
    if (base == 10) {
        me_emit_u8(c, 0x4D); me_emit_u8(c, 0x89); me_emit_u8(c, 0xD3); /* mov r11, r10 */
        base = 11;
    }
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            /* pextrq $k, %xmm_idx, %r10 */
            me_emit_u8(c, 0x66);
            x86_rex(c, 1, (idx >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x3A);
            me_emit_u8(c, 0x16);
            me_emit_u8(c, (uint8_t)(0xC0 | ((idx & 7) << 3) | 2));
            me_emit_u8(c, (uint8_t)k);

            /* shl $3, %r10 */
            me_emit_u8(c, 0x49);
            me_emit_u8(c, 0xC1);
            me_emit_u8(c, 0xE2);
            me_emit_u8(c, 0x03);

            /* add %base, %r10 */
            x86_rex(c, 1, (base >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x01);
            me_emit_u8(c, (uint8_t)(0xC0 | ((base & 7) << 3) | 2));

            /* pinsrq $k, (%r10), %xmm_dst */
            x86_pinsrq(c, dst, 10, 0, (uint8_t)k);
        } else {
            /* pextrd $k, %xmm_idx, %r10d */
            me_emit_u8(c, 0x66);
            x86_rex(c, 0, (idx >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x3A);
            me_emit_u8(c, 0x16);
            me_emit_u8(c, (uint8_t)(0xC0 | ((idx & 7) << 3) | 2));
            me_emit_u8(c, (uint8_t)k);

            /* movslq %r10d, %r10 */
            me_emit_u8(c, 0x4D);
            me_emit_u8(c, 0x63);
            me_emit_u8(c, 0xD2);

            /* shl $2, %r10 */
            me_emit_u8(c, 0x49);
            me_emit_u8(c, 0xC1);
            me_emit_u8(c, 0xE2);
            me_emit_u8(c, 0x02);

            /* add %base, %r10 */
            x86_rex(c, 1, (base >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x01);
            me_emit_u8(c, (uint8_t)(0xC0 | ((base & 7) << 3) | 2));

            /* pinsrd $k, (%r10), %xmm_dst */
            x86_pinsrd(c, dst, 10, 0, (uint8_t)k);
        }
    }
}

void x86_emit_v128_scatter(ZeroCCCompiler *c, int src, int base, int idx, int esz) {
    /* r10 is this emitter's address scratch. A spilled base is reloaded into
     * r10 by the caller, so copy it to r11 first or the lane address math
     * below overwrites the base. */
    if (base == 10) {
        me_emit_u8(c, 0x4D); me_emit_u8(c, 0x89); me_emit_u8(c, 0xD3); /* mov r11, r10 */
        base = 11;
    }
    int lanes = (esz == 8) ? 2 : 4;
    for (int k = 0; k < lanes; k++) {
        if (esz == 8) {
            /* pextrq $k, %xmm_idx, %r10 */
            me_emit_u8(c, 0x66);
            x86_rex(c, 1, (idx >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x3A);
            me_emit_u8(c, 0x16);
            me_emit_u8(c, (uint8_t)(0xC0 | ((idx & 7) << 3) | 2));
            me_emit_u8(c, (uint8_t)k);

            /* shl $3, %r10 */
            me_emit_u8(c, 0x49);
            me_emit_u8(c, 0xC1);
            me_emit_u8(c, 0xE2);
            me_emit_u8(c, 0x03);

            /* add %base, %r10 */
            x86_rex(c, 1, (base >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x01);
            me_emit_u8(c, (uint8_t)(0xC0 | ((base & 7) << 3) | 2));

            /* pextrq $k, %xmm_src, (%r10) */
            x86_pextrq(c, src, 10, 0, (uint8_t)k);
        } else {
            /* pextrd $k, %xmm_idx, %r10d */
            me_emit_u8(c, 0x66);
            x86_rex(c, 0, (idx >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0x3A);
            me_emit_u8(c, 0x16);
            me_emit_u8(c, (uint8_t)(0xC0 | ((idx & 7) << 3) | 2));
            me_emit_u8(c, (uint8_t)k);

            /* movslq %r10d, %r10 */
            me_emit_u8(c, 0x4D);
            me_emit_u8(c, 0x63);
            me_emit_u8(c, 0xD2);

            /* shl $2, %r10 */
            me_emit_u8(c, 0x49);
            me_emit_u8(c, 0xC1);
            me_emit_u8(c, 0xE2);
            me_emit_u8(c, 0x02);

            /* add %base, %r10 */
            x86_rex(c, 1, (base >> 3) & 1, 0, 1);
            me_emit_u8(c, 0x01);
            me_emit_u8(c, (uint8_t)(0xC0 | ((base & 7) << 3) | 2));

            /* pextrd $k, %xmm_src, (%r10) */
            x86_pextrd(c, src, 10, 0, (uint8_t)k);
        }
    }
}

void x86_emit_andnps_rr(ZeroCCCompiler *c, int dst, int src) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x55);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_pcmpeqd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x76);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_pcmpgtd_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x66);
    x86_modrm(c, 3, dst & 7, src & 7);
}

/* Sprint 569: 64-bit lane compares for OP_V128_CMP esz=8 (SSE4.2
 * pcmpeqq/pcmpgtq) and the sign-bit bias shift for unsigned compares
 * (no pcmpgtud before AVX-512: xor both operands with 0x8000... and
 * use the signed compare). */
static void x86_emit_pcmpeqq_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x29);
    x86_modrm(c, 3, dst & 7, src & 7);
}

static void x86_emit_pcmpgtq_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x37);
    x86_modrm(c, 3, dst & 7, src & 7);
}

static void x86_emit_psll_imm(ZeroCCCompiler *c, int dst, int is_q, uint8_t imm) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, 0, 0, (dst >> 3) & 1); /* dst is the r/m field */
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, is_q ? 0x73 : 0x72);
    x86_modrm(c, 3, 6, dst & 7);
    me_emit_u8(c, imm);
}

static void x86_emit_v128_cmp_eq(ZeroCCCompiler *c, int dst, int src, int is_q) {
    if (is_q) x86_emit_pcmpeqq_rr(c, dst, src);
    else x86_emit_pcmpeqd_rr(c, dst, src);
}

static void x86_emit_v128_cmp_gt(ZeroCCCompiler *c, int dst, int src, int is_q) {
    if (is_q) x86_emit_pcmpgtq_rr(c, dst, src);
    else x86_emit_pcmpgtd_rr(c, dst, src);
}

void x86_emit_cmpps_rr(ZeroCCCompiler *c, int dst, int src, uint8_t pred) {
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xC2);
    x86_modrm(c, 3, dst & 7, src & 7);
    me_emit_u8(c, pred);
}

void x86_emit_cmppd_rr(ZeroCCCompiler *c, int dst, int src, uint8_t pred) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xC2);
    x86_modrm(c, 3, dst & 7, src & 7);
    me_emit_u8(c, pred);
}

void x86_emit_v128_select(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz) {
    (void)esz;
    int scratch = 15; /* xmm15 */
    x86_emit_vmovaps(c, scratch, mask);
    x86_emit_andnps_rr(c, scratch, src_false);
    if (dst != mask) x86_emit_vmovaps(c, dst, mask);
    x86_emit_vandps(c, dst, dst, src_true);
    x86_emit_vorps(c, dst, dst, scratch);
}

void x86_emit_v128_cmp(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp) {
    if (is_fp) {
        uint8_t pred = 0;
        int s1 = src1, s2 = src2;
        switch (cond) {
            case CC_EQ: pred = 0; break;
            case CC_LT: case CC_FLT_LT: pred = 1; break;
            case CC_LE: case CC_FLT_LE: pred = 2; break;
            case CC_NE: pred = 4; break;
            case CC_GE: case CC_FLT_GE: pred = 2; s1 = src2; s2 = src1; break;
            case CC_GT: case CC_FLT_GT: pred = 1; s1 = src2; s2 = src1; break;
            default: pred = 0; break;
        }
        if (dst != s1) x86_emit_vmovaps(c, dst, s1);
        if (esz == 8 || esz == 3) {
            x86_emit_cmppd_rr(c, dst, s2, pred);
        } else {
            x86_emit_cmpps_rr(c, dst, s2, pred);
        }
    } else {
        int scratch = 15;
        int is_q = (esz == 8 || esz == 3);
        switch (cond) {
            case CC_EQ:
                if (dst != src1) x86_emit_vmovaps(c, dst, src1);
                x86_emit_v128_cmp_eq(c, dst, src2, is_q);
                break;
            case CC_NE:
                if (dst != src1) x86_emit_vmovaps(c, dst, src1);
                x86_emit_v128_cmp_eq(c, dst, src2, is_q);
                x86_emit_pcmpeqd_rr(c, scratch, scratch);
                x86_emit_vxorps(c, dst, dst, scratch);
                break;
            case CC_GT:
                if (dst != src1) x86_emit_vmovaps(c, dst, src1);
                x86_emit_v128_cmp_gt(c, dst, src2, is_q);
                break;
            case CC_LT:
                if (dst != src2) x86_emit_vmovaps(c, dst, src2);
                x86_emit_v128_cmp_gt(c, dst, src1, is_q);
                break;
            case CC_GE:
                if (dst != src2) x86_emit_vmovaps(c, dst, src2);
                x86_emit_v128_cmp_gt(c, dst, src1, is_q);
                x86_emit_pcmpeqd_rr(c, scratch, scratch);
                x86_emit_vxorps(c, dst, dst, scratch);
                break;
            case CC_LE:
                if (dst != src1) x86_emit_vmovaps(c, dst, src1);
                x86_emit_v128_cmp_gt(c, dst, src2, is_q);
                x86_emit_pcmpeqd_rr(c, scratch, scratch);
                x86_emit_vxorps(c, dst, dst, scratch);
                break;
            case CC_FLT_LT: case CC_FLT_LE: case CC_FLT_GT: case CC_FLT_GE: {
                /* Unsigned conds (signed+6): previously emitted nothing,
                 * leaving the mask temp unwritten. Bias both operands by
                 * the sign bit and use the signed compare. tmp holds the
                 * biased second operand, bias the sign-bit vector; both
                 * are picked outside {dst, first} so operand copies
                 * cannot clobber a live operand (spill reloads may put
                 * src1/src2 in xmm15/xmm14). */
                int first = src1, second = src2, invert = 0;
                if (cond == CC_FLT_LT) { first = src2; second = src1; }
                if (cond == CC_FLT_LE) { invert = 1; }
                if (cond == CC_FLT_GE) { first = src2; second = src1; invert = 1; }
                int cand[3] = {13, 14, 15};
                int tmp = -1, bias = -1;
                for (int i = 0; i < 3; i++)
                    if (cand[i] != dst && cand[i] != first) { tmp = cand[i]; break; }
                for (int i = 2; i >= 0; i--)
                    if (cand[i] != dst && cand[i] != tmp) { bias = cand[i]; break; }
                if (tmp != second) x86_emit_vmovaps(c, tmp, second);
                if (dst != first) x86_emit_vmovaps(c, dst, first);
                x86_emit_pcmpeqd_rr(c, bias, bias);
                x86_emit_psll_imm(c, bias, is_q, is_q ? 63 : 31);
                x86_emit_vxorps(c, dst, dst, bias);
                x86_emit_vxorps(c, tmp, tmp, bias);
                x86_emit_v128_cmp_gt(c, dst, tmp, is_q);
                if (invert) {
                    x86_emit_pcmpeqd_rr(c, bias, bias);
                    x86_emit_vxorps(c, dst, dst, bias);
                }
                break;
            }
        }
    }
}

/* Sprint 657: dword-lane multiply-high / shift-right-immediate.
 * xmm13 is reserved emitter scratch (target_traits); xmm14/15 are the
 * spill-reload regs, so one of them is free once dst is excluded. */
static void x86_emit_pmul_dq_rr(ZeroCCCompiler *c, int dst, int src, int is_unsigned) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    if (is_unsigned) {
        me_emit_u8(c, 0xF4); /* pmuludq */
    } else {
        me_emit_u8(c, 0x38);
        me_emit_u8(c, 0x28); /* pmuldq */
    }
    x86_modrm(c, 3, dst & 7, src & 7);
}

static void x86_emit_punpckldq_rr(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x62);
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_v128_mulhi(ZeroCCCompiler *c, int dst, int src1, int src2, int is_unsigned) {
    int t1 = 13;
    int t2 = (dst == 14) ? 15 : 14;
    if (src1 == src2) {
        x86_emit_pshufd_rr(c, t1, src1, 0xB1);
        if (dst != src1) x86_emit_vmovaps(c, dst, src1);
        x86_emit_pmul_dq_rr(c, dst, src1, is_unsigned);
        x86_emit_pmul_dq_rr(c, t1, t1, is_unsigned);
    } else if (dst == src1 || dst == src2) {
        int other = (dst == src1) ? src2 : src1;
        x86_emit_pshufd_rr(c, t1, dst, 0xB1);
        x86_emit_pshufd_rr(c, t2, other, 0xB1);
        x86_emit_pmul_dq_rr(c, dst, other, is_unsigned);
        x86_emit_pmul_dq_rr(c, t1, t2, is_unsigned);
    } else {
        x86_emit_pshufd_rr(c, t1, src1, 0xB1);
        x86_emit_pshufd_rr(c, t2, src2, 0xB1);
        x86_emit_vmovaps(c, dst, src1);
        x86_emit_pmul_dq_rr(c, dst, src2, is_unsigned);
        x86_emit_pmul_dq_rr(c, t1, t2, is_unsigned);
    }
    x86_emit_pshufd_rr(c, dst, dst, 0x0D);
    x86_emit_pshufd_rr(c, t1, t1, 0x0D);
    x86_emit_punpckldq_rr(c, dst, t1);
}

void x86_emit_v128_shr_imm(ZeroCCCompiler *c, int dst, int src, int shift, int is_arith) {
    if (dst != src) x86_emit_vmovaps(c, dst, src);
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, 0, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x72);
    x86_modrm(c, 3, is_arith ? 4 : 2, dst & 7); /* psrad / psrld */
    me_emit_u8(c, (uint8_t)shift);
}
