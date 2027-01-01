/* x86-64 packed 128-bit and 256-bit vector raw emitters (SSE and AVX/AVX2), split out of x86_64.c */
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"


void x86_emit_vaddps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* addps xmm_dest, xmm_src - packed single-precision add */
    if (dst == src2 && dst != src1) {
        /* Commutative: swap operands so dst = src2 + src1 */
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x58);  /* addps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vsubps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* subps xmm_dest, xmm_src - packed single-precision subtract */
    if (dst == src2 && dst != src1) {
        /* dst == src2: use scratch register or swap isn't commutative */
        /* If dst != src1, we can copy src1 to dst, but if dst == src2, copy clobbers src2 */
        /* ZeroCC regalloc ensures separate temps or dst == src1 */
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5C);  /* subps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vmulps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* mulps xmm_dest, xmm_src - packed single-precision multiply */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x59);  /* mulps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vdivps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* divps xmm_dest, xmm_src - packed single-precision divide */
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5E);  /* divps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vmovaps(ZeroCCCompiler *c, int dst, int src) {
    /* movaps xmm_dest, xmm_src - aligned packed move */
    if (dst == src) return;
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x28);  /* movaps */
    x86_modrm(c, 3, dst & 7, src & 7);
}

void x86_emit_vaddpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* addpd xmm_dest, xmm_src - packed double-precision add (66 0F 58 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x58);  /* addpd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vsubpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* subpd xmm_dest, xmm_src - packed double-precision subtract (66 0F 5C /r) */
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5C);  /* subpd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vmulpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* mulpd xmm_dest, xmm_src - packed double-precision multiply (66 0F 59 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x59);  /* mulpd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vdivpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* divpd xmm_dest, xmm_src - packed double-precision divide (66 0F 5E /r) */
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5E);  /* divpd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpaddb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* paddb xmm_dest, xmm_src - packed 8-bit int add (66 0F FC /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xFC);  /* paddb */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpsubb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* psubb xmm_dest, xmm_src - packed 8-bit int subtract (66 0F F8 /r) */
    if (dst == src2 && dst != src1) {
        x86_emit_vmovaps(c, 15, src2);
        x86_emit_vmovaps(c, dst, src1);
        src2 = 15;
    } else if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xF8);  /* psubb */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_sse2_pair(ZeroCCCompiler *c, int dst, int a, int b, int kind) {
    static const uint8_t opcode[ZC_SSE2_PAIR_COUNT] = {
        [ZC_SSE2_CMPLT_W] = 0x65, [ZC_SSE2_UNPACKLO_B] = 0x60,
        [ZC_SSE2_MIN_W] = 0xea, [ZC_SSE2_PACKUS_W] = 0x67,
    };
    if (kind <= 0 || kind >= ZC_SSE2_PAIR_COUNT) return;
    if (kind == ZC_SSE2_CMPLT_W) { int swap = a; a = b; b = swap; }
    /* SSE2 has a destructive destination. xmm13 is emitter-only scratch,
     * distinct from the two source/destination spill reload registers. */
    if (dst == b && dst != a) { x86_emit_vmovaps(c, 13, b); b = 13; }
    if (dst != a) x86_emit_vmovaps(c, dst, a);
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (b >> 3) & 1);
    me_emit_u8(c, 0x0f);
    me_emit_u8(c, opcode[kind]);
    x86_modrm(c, 3, dst & 7, b & 7);
}

/* Sprint 1591: AES-NI / PCLMULQDQ (66 0F 38/3A xx /r [ib]).
 * imm = ZcCrypto128Op | imm8<<4. Destructive destination like the
 * SSE2 pair ops; xmm13 is the emitter-only scratch for dst == b. */
void x86_emit_crypto128(ZeroCCCompiler *c, int dst, int a, int b, int imm) {
    static const struct { uint8_t escape; uint8_t opcode; } enc[ZC_CRYPTO128_COUNT] = {
        [ZC_CRYPTO_AESENC] = {0x38, 0xdc},
        [ZC_CRYPTO_AESENCLAST] = {0x38, 0xdd},
        [ZC_CRYPTO_AESDEC] = {0x38, 0xde},
        [ZC_CRYPTO_AESDECLAST] = {0x38, 0xdf},
        [ZC_CRYPTO_AESIMC] = {0x38, 0xdb},
        [ZC_CRYPTO_AESKEYGENASSIST] = {0x3a, 0xdf},
        [ZC_CRYPTO_PCLMULQDQ] = {0x3a, 0x44},
    };
    int kind = imm & 0xf;
    if (kind <= 0 || kind >= ZC_CRYPTO128_COUNT) return;
    if (dst == b && dst != a) { x86_emit_vmovaps(c, 13, b); b = 13; }
    if (dst != a) x86_emit_vmovaps(c, dst, a);
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (b >> 3) & 1);
    me_emit_u8(c, 0x0f);
    me_emit_u8(c, enc[kind].escape);
    me_emit_u8(c, enc[kind].opcode);
    x86_modrm(c, 3, dst & 7, b & 7);
    if (enc[kind].escape == 0x3a) me_emit_u8(c, (uint8_t)((imm >> 4) & 0xff));
}

void x86_emit_vpaddw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* paddw xmm_dest, xmm_src - packed 16-bit int add (66 0F FD /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xFD);  /* paddw */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpsubw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* psubw xmm_dest, xmm_src - packed 16-bit int subtract (66 0F F9 /r) */
    if (dst == src2 && dst != src1) {
        x86_emit_vmovaps(c, 15, src2);
        x86_emit_vmovaps(c, dst, src1);
        src2 = 15;
    } else if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xF9);  /* psubw */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpmullw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* pmullw xmm_dest, xmm_src - packed 16-bit int multiply (66 0F D5 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xD5);  /* pmullw */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpaddd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* paddd xmm_dest, xmm_src - packed 32-bit int add (66 0F FE /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xFE);  /* paddd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpsubd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* psubd xmm_dest, xmm_src - packed 32-bit int subtract (66 0F FA /r) */
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xFA);  /* psubd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vpmulld(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* pmulld xmm_dest, xmm_src - packed 32-bit int multiply (66 0F 38 40 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x38);
    me_emit_u8(c, 0x40);  /* pmulld */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vandps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* andps xmm_dest, xmm_src - bitwise AND (0F 54 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x54);  /* andps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* orps xmm_dest, xmm_src - bitwise OR (0F 56 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x56);  /* orps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* xorps xmm_dest, xmm_src - bitwise XOR (0F 57 /r) */
    if (dst == src2 && dst != src1) {
        int tmp = src1; src1 = src2; src2 = tmp;
    }
    if (dst != src1) {
        x86_emit_vmovaps(c, dst, src1);
    }
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x57);  /* xorps */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* 256-bit AVX Vector Emitters (VEX prefix encoded) */
void x86_emit_v256_load(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, base, 0, 1);
    me_emit_u8(c, 0x10);  /* vmovups ymm_dst, [base + offset] */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v256_store(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, src, base, 0, 1);
    me_emit_u8(c, 0x11);  /* vmovups [base + offset], ymm_src */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

void x86_emit_v256_addps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_subps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_mulps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_divps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_addpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x58);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_subpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x5C);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_mulpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x59);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_divpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x5E);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_andps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x54);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_orps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x56);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 0, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x57);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_zeroupper(ZeroCCCompiler *c) {
    (void)c;
    me_emit_u8(c, 0xC5);
    me_emit_u8(c, 0xF8);
    me_emit_u8(c, 0x77);
}

void x86_emit_v256_paddb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xFC);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_psubb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xF8);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_paddw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xFD);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_psubw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xF9);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_pmullw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xD5);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_paddd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xFE);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_psubd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xFA);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_pmulld(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 2, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0x40);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_paddq(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xD4);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_psubq(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xFB);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_pand(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xDB);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_por(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xEB);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

void x86_emit_v256_pxor(ZeroCCCompiler *c, int dst, int src1, int src2) {
    c->tgt.used_avx = true;
    x86_vex(c, 1, 1, 0, dst, src2, src1, 1);
    me_emit_u8(c, 0xEF);
    x86_modrm(c, 3, dst & 7, src2 & 7);
}
