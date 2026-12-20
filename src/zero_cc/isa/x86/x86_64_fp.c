/* x86-64 scalar FP and SSE load/store emitters (MC + text-asm twins) */
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"
#include "zero_cc/ir/abi_classify.h"

/* Store the live FP environment without touching GPR or FLAGS. */
void x86_emit_stmxcsr(ZeroCCCompiler *c, int base) {
    x86_rex(c, 0, 0, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xAE);
    int mod = (base & 7) == X86_RBP;
    x86_modrm(c, mod, 3, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod) me_emit_u8(c, 0);
}

void x86_emit_stmxcsr_asm(ZeroCCCompiler *c, int base, FILE *out) {
    fprintf(out, "\tstmxcsr\t(%%%s)\n", BE(c)->core.get_hw_reg_name(base));
}

/* Duplicate the low 64-bit bit pattern without quieting signaling NaNs. */
void x86_emit_dup_f64(ZeroCCCompiler *c, int dst, int src) {
    if (dst != src) BE(c)->core.emit_fp_mov(c, dst, src);
    x86_emit_shufps_rr(c, dst, dst, 0x44);
}

void x86_emit_dup_f64_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *d = BE(c)->core.get_vec_reg_name(dst);
    if (dst != src) fprintf(out, "\tmovsd\t%%%s,%%%s\n", BE(c)->core.get_vec_reg_name(src), d);
    fprintf(out, "\tshufps\t$68,%%%s,%%%s\n", d, d);
}

/* Vector operations for JIT binary emission (SSE2) */
void x86_emit_vload(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    /* movups xmm_dest, [base + offset] - unaligned move (works for any alignment) */
    x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movups */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* Vector load (128-bit unaligned) - movups */
void x86_emit_vload_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->core.get_vec_reg_name(dst);
    fprintf(out, "\tmovups\t%d(%%%s),%%%s\n", offset, BE(c)->core.get_hw_reg_name(base), dst_name);
}

void x86_emit_vstore(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    /* movups [base + offset], xmm_src - unaligned move */
    x86_rex(c, 0, (src >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x11);  /* movups */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* Vector store (128-bit unaligned) - movups */
void x86_emit_vstore_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->core.get_vec_reg_name(src);
    fprintf(out, "\tmovups\t%%%s,%d(%%%s)\n", src_name, offset, BE(c)->core.get_hw_reg_name(base));
}

/* Scalar 4-byte float load: movss xmm, [base + offset] - F3 0F 10 /r,
 * followed by in-register cvtss2sd (F3 0F 5A /r) to widen the float to the
 * 64-bit double form used by the rest of the scalar FP pipeline. */
void x86_emit_vloadss(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movss */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
    /* cvtss2sd xmm, xmm (same register) */
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5A);
    x86_modrm(c, 3, dst & 7, dst & 7);
}

/* Scalar 8-byte float load: movsd xmm, [base + offset] - F2 0F 10 /r */
void x86_emit_vloadsd(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movsd */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* movsd xmm, [base + index * scale], with zero displacement. The
 * finalizer rejects RSP as index; R12 uses the distinct REX.X encoding. */
void x86_emit_vloadsd_indexed(ZeroCCCompiler *c, int dst, int base, int index, int scale_bits) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, (index >> 3) & 1, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);
    const int mod = (base & 7) == X86_RBP ? 1 : 0;
    x86_modrm(c, mod, dst, X86_RSP);
    me_emit_u8(c, (scale_bits << 6) | ((index & 7) << 3) | (base & 7));
    if (mod) me_emit_u8(c, 0);
}

/* Scalar 4-byte float store: the register holds a 64-bit double (ZeroCC's
 * scalar FP model), so narrow via the xmm15 scratch (in-register cvttsd2ss,
 * F2 0F 5A /r) without clobbering the source, then movss [base + offset],
 * xmm - F3 0F 11 /r. */
void x86_emit_vstoress(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    /* xmm15 is the reserved FP scratch (fp_scratch_reg1, as the text
     * emitter uses); xmm7 is in the allocatable pool and a live temp can
     * sit there. */
    const int scratch = 15;
    if (scratch != src) {
        /* movdqa xmm15, xmm_src (0x66 before REX: gas order; REX.R for the
         * scratch, REX.B for src >= xmm8) */
        me_emit_u8(c, 0x66);
        x86_rex(c, 0, (scratch >> 3) & 1, 0, (src >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x6F);  /* movdqa */
        x86_modrm(c, 3, scratch & 7, src & 7);
    }
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (scratch >> 3) & 1, 0, (scratch >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5A);  /* cvttsd2ss xmm, xmm */
    x86_modrm(c, 3, scratch & 7, scratch & 7);
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (scratch >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x11);  /* movss */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, scratch & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* Scalar 4-byte float load WITHOUT widen: movss xmm, [base + offset] */
void x86_emit_vloadss_raw(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movss */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, dst & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* Scalar 4-byte float store WITHOUT narrow: movss [base + offset], xmm */
void x86_emit_vstoress_raw(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (src >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x11);  /* movss (mem <- reg) */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* In-register model double -> ABI float: cvttsd2ss dst, src (F2 0F 5A /r). */
void x86_emit_cvttsd2ss(ZeroCCCompiler *c, int dst, int src) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5A);  /* cvttsd2ss */
    x86_modrm(c, 3, dst & 7, src & 7);
}

/* Scalar 8-byte float store: movsd [base + offset], xmm - F2 0F 11 /r */
void x86_emit_vstoredsd(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (src >> 3) & 1, 0, (base >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x11);  /* movsd */
    int mod;
    if (offset == 0 && (base & 7) != X86_RBP) mod = 0;
    else if (offset >= -128 && offset <= 127) mod = 1;
    else mod = 2;
    x86_modrm(c, mod, src & 7, base & 7);
    if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24);
    if (mod == 1) me_emit_u8(c, (uint8_t)(int8_t)offset);
    else if (mod == 2) me_emit_u32(c, (uint32_t)offset);
}

/* Floating point operations */
void x86_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* movsd xmm, [base + offset] */
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst_reg >> 3) & 1, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);
    x86_modrm(c, 2, dst_reg & 7, base_reg & 7);
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* FP LOAD: movsd offset(%base), %xmm */
void x86_emit_load_fp_asm(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovsd\t%d(%%%s),%%%s\n", offset, base_name, dst_name);
}

void x86_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    /* movsd [base + offset], xmm */
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (src_reg >> 3) & 1, 0, (base_reg >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x11);
    x86_modrm(c, 2, src_reg & 7, base_reg & 7);
    if ((base_reg & 7) == X86_RSP) me_emit_u8(c, 0x24);
    me_emit_u32(c, (uint32_t)offset);
}

/* FP STORE: movsd %xmm, offset(%base) */
void x86_emit_store_fp_asm(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out) {
    const char *src_name = BE(c)->regs->fp_regs[src];
    const char *base_name = BE(c)->core.get_hw_reg_name(base);
    fprintf(out, "\tmovsd\t%%%s,%d(%%%s)\n", src_name, offset, base_name);
}

void x86_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset) {
    /* movsd xmm, [rip + disp32] */
    me_emit_u8(c, 0xF2);
    if (dst_reg >= 8) {
        me_emit_u8(c, 0x44);  /* REX.R for xmm8-xmm15 */
    }
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movsd xmm, m64 */
    x86_modrm(c, 0, dst_reg & 7, 5);  /* Mod=00, rm=5 (RIP-relative) */
    size_t patch_pos = me_get_offset(c);
    me_emit_u32(c, 0);

    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst_reg;
        c->out.str_reloc_count++;
    }
}

void x86_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (dst == src2 && dst != src1) {
        /* Commutative: dst = src1 + dst is the same as dst = dst + src1 */
        me_emit_u8(c, 0xF2);
        x86_rex(c, 0, (dst >> 3) & 1, 0, (src1 >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x58);  /* addsd */
        x86_modrm(c, 3, dst & 7, src1 & 7);
        return;
    }
    if (dst != src1) {
        x86_emit_fp_mov(c, dst, src1);
    }
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x58);  /* addsd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* FP ADD - x86's addsd is 2-operand (dst <- dst + src2); materialize src1
 * into dst first, with alias handling (dst may equal src1 or src2). */
void x86_emit_fp_add_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    if (dst == src1) {
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        /* commutative: dst = src2 + src1 in place */
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\taddsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

void x86_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (dst == src2 && dst != src1) {
        /* Non-commutative: moving src1 to dst would overwrite src2. Use a
         * reserved scratch (xmm15, or xmm14 when src1 sits in xmm15); xmm7
         * is allocatable and may hold a live value. */
        int scratch = (src1 == 15) ? 14 : 15;
        x86_emit_fp_mov(c, scratch, src2);
        x86_emit_fp_mov(c, dst, src1);
        src2 = scratch;
    } else if (dst != src1) {
        x86_emit_fp_mov(c, dst, src1);
    }
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5C);  /* subsd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* FP SUB - non-commutative; when dst aliases src2, stage src1 through the
 * FP scratch (xmm15, outside the allocatable pool). */
void x86_emit_fp_sub_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    const char *scratch = BE(c)->regs->fp_regs[15];
    if (dst == src1) {
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, scratch);
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", dst_name, scratch);
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", scratch, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tsubsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

void x86_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (dst == src2 && dst != src1) {
        /* Commutative */
        me_emit_u8(c, 0xF2);
        x86_rex(c, 0, (dst >> 3) & 1, 0, (src1 >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x59);  /* mulsd */
        x86_modrm(c, 3, dst & 7, src1 & 7);
        return;
    }
    if (dst != src1) {
        x86_emit_fp_mov(c, dst, src1);
    }
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x59);  /* mulsd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* FP MUL (commutative, same pattern as ADD) */
void x86_emit_fp_mul_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    if (dst == src1) {
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src1_name, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tmulsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

void x86_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    if (dst == src2 && dst != src1) {
        /* Non-commutative: moving src1 to dst would overwrite src2. Use a
         * reserved scratch (xmm15, or xmm14 when src1 sits in xmm15); xmm7
         * is allocatable and may hold a live value. */
        int scratch = (src1 == 15) ? 14 : 15;
        x86_emit_fp_mov(c, scratch, src2);
        x86_emit_fp_mov(c, dst, src1);
        src2 = scratch;
    } else if (dst != src1) {
        x86_emit_fp_mov(c, dst, src1);
    }
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5E);  /* divsd */
    x86_modrm(c, 3, dst & 7, src2 & 7);
}

/* FP DIV (non-commutative, same pattern as SUB) */
void x86_emit_fp_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src1_name = BE(c)->regs->fp_regs[src1];
    const char *src2_name = BE(c)->regs->fp_regs[src2];
    const char *scratch = BE(c)->regs->fp_regs[15];
    if (dst == src1) {
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
    } else if (dst == src2) {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, scratch);
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", dst_name, scratch);
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", scratch, dst_name);
    } else {
        fprintf(out, "\tmovsd\t%%%s,%%%s\n", src1_name, dst_name);
        fprintf(out, "\tdivsd\t%%%s,%%%s\n", src2_name, dst_name);
    }
}

void x86_emit_fp_neg(ZeroCCCompiler *c, int dst, int src) {
    /* xorps with sign bit mask: xorpd dst, [mask] */
    /* First move src to dst if different */
    if (dst != src) {
        /* movsd dst, src (0xF2 before REX: gas order) */
        me_emit_u8(c, 0xF2);
        x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0x10);  /* movsd */
        x86_modrm(c, 3, dst & 7, src & 7);
    }
    /* Use xorpd with sign bit: xorpd xmm_dst, [neg_mask] (RIP-relative) */
    static const double neg_mask = -0.0;
    size_t off = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, (const uint8_t*)&neg_mask, sizeof(neg_mask));
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (dst >> 3) & 1, 0, 0);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x57);  /* xorpd xmm, m128 */
    me_emit_u8(c, 0x05);  /* ModRM: mod=00, reg=dst[0:2], rm=101 (RIP-relative) */
    size_t p = me_get_offset(c);
    me_emit_u32(c, 0);
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = p;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = off;
        c->out.str_reloc_count++;
    }
}

void x86_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2) {
    /* ucomisd xmm1, xmm2/m64: reg=src1 (first operand), rm=src2.
     * C13: src1/src2 may be the FP scratch regs (xmm14/15) when the value
     * was spilled - REX.R/REX.B must encode the high bits separately, and
     * REX must be emitted AFTER the 0x66 operand prefix (gas order:
     * 66 44 0F 2F) or the CPU ignores the extension bits. */
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, (src1 >> 3) & 1, 0, (src2 >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x2E);  /* ucomisd (0x2E is ucomisd; 0x2F is comisd) */
    x86_modrm(c, 3, src1 & 7, src2 & 7);
}

/* FP compare: ucomisd src1, src2 (reg=src1, rm=src2 - matches the MC
 * emitter's operand order). The following OP_COND_SET reuses the standard
 * setcc path; ucomisd sets the same flags as cmp for ordered values. */
void x86_emit_fp_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    fprintf(out, "\tucomisd\t%%%s,%%%s\n",
            BE(c)->regs->fp_regs[src2], BE(c)->regs->fp_regs[src1]);
}

void x86_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src) {
    /* cvttsd2si reg, xmm: F2 REX.W 0F 2C /r */
    me_emit_u8(c, 0xF2);
    x86_rex(c, 1, (int_dst >> 3) & 1, 0, (fp_src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x2C);
    x86_modrm(c, 3, int_dst & 7, fp_src & 7);
}

/* FP CVTSI: cvttsd2si %xmm, %reg (double -> int, truncate) */
void x86_emit_fp_cvtsi_asm(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(int_dst);
    const char *src_name = BE(c)->regs->fp_regs[fp_src];
    fprintf(out, "\tcvttsd2si\t%%%s,%%%s\n", src_name, dst_name);
}

void x86_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* cvtsi2sd xmm, reg: F2 REX.W 0F 2A /r */
    me_emit_u8(c, 0xF2);
    x86_rex(c, 1, (fp_dst >> 3) & 1, 0, (int_src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x2A);
    x86_modrm(c, 3, fp_dst & 7, int_src & 7);
}

/* FP CVTSF: cvtsi2sd %reg, %xmm (int -> double) */
void x86_emit_fp_cvtsf_asm(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[fp_dst];
    const char *src_name = BE(c)->core.get_hw_reg_name(int_src);
    fprintf(out, "\tcvtsi2sd\t%%%s,%%%s\n", src_name, dst_name);
}

void x86_emit_fp_mov(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x10);  /* movsd */
    x86_modrm(c, 3, dst & 7, src & 7);
}

/* FP MOV */
void x86_emit_fp_mov_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->regs->fp_regs[dst];
    const char *src_name = BE(c)->regs->fp_regs[src];
    fprintf(out, "\tmovsd\t%%%s,%%%s\n", src_name, dst_name);
}

/* cvtss2sd xmm, xmm: F3 0F 5A /r (dest <- (double)src, low single).
 * NOTE: F3 0F 2A /r is CVTSI2SS (integer -> single), NOT cvtss2sd. */
void x86_emit_fp_cvtss2sd(ZeroCCCompiler *c, int fp_dst, int fp_src) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (fp_dst >> 3) & 1, 0, (fp_src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5A);
    x86_modrm(c, 3, fp_dst & 7, fp_src & 7);
}

/* cvtsi2ss xmm, r64: F3 REX.W 0F 2A /r. The GPR already holds the
 * sign- or zero-extended C integer, as in the text emitter. A signed
 * r32 source would reinterpret high-bit unsigned int operands. */
void x86_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int fp_dst, int int_src) {
    me_emit_u8(c, 0xF3);
    x86_rex(c, 1, (fp_dst >> 3) & 1, 0, (int_src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x2A);
    x86_modrm(c, 3, fp_dst & 7, int_src & 7);
}

/* cvtsd2ss xmm, xmm: F2 0F 5A /r (dest <- (float)src, low double).
 * NOTE: F3 0F 5A is cvtss2sd; the F2 prefix selects cvtsd2ss. */
void x86_emit_fp_cvtsd2ss(ZeroCCCompiler *c, int fp_dst, int fp_src) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, (fp_dst >> 3) & 1, 0, (fp_src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x5A);
    x86_modrm(c, 3, fp_dst & 7, fp_src & 7);
}

/* _Float16 <-> double (F16C), xmm15 scratch (fp_scratch_reg1).
 *   half->double: movd xmm15,r32 ; vcvtph2ps xmm15,xmm15 ; cvtss2sd dst,xmm15
 *   double->half: cvtsd2ss xmm15,src ; vcvtps2ph xmm15,xmm15,0 ; movd r32,xmm15 */
void x86_emit_fp_cvth2d(ZeroCCCompiler *c, int fp_dst, int int_src) {
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, 1, 0, (int_src >> 3) & 1);
    me_emit_u8(c, 0x0F); me_emit_u8(c, 0x6E);
    x86_modrm(c, 3, 15 & 7, int_src & 7);
    const uint8_t cvt[] = {0xC4, 0x42, 0x79, 0x13, 0xFF};   /* vcvtph2ps xmm15,xmm15 */
    for (size_t i = 0; i < sizeof(cvt); i++) me_emit_u8(c, cvt[i]);
    me_emit_u8(c, 0xF3);
    x86_rex(c, 0, (fp_dst >> 3) & 1, 0, 1);
    me_emit_u8(c, 0x0F); me_emit_u8(c, 0x5A);
    x86_modrm(c, 3, fp_dst & 7, 15 & 7);
}

void x86_emit_fp_cvtd2h(ZeroCCCompiler *c, int int_dst, int fp_src) {
    me_emit_u8(c, 0xF2);
    x86_rex(c, 0, 1, 0, (fp_src >> 3) & 1);
    me_emit_u8(c, 0x0F); me_emit_u8(c, 0x5A);
    x86_modrm(c, 3, 15 & 7, fp_src & 7);
    const uint8_t cvt[] = {0xC4, 0x43, 0x79, 0x1D, 0xFF, 0x00}; /* vcvtps2ph xmm15,xmm15,0 */
    for (size_t i = 0; i < sizeof(cvt); i++) me_emit_u8(c, cvt[i]);
    me_emit_u8(c, 0x66);
    x86_rex(c, 0, 1, 0, (int_dst >> 3) & 1);
    me_emit_u8(c, 0x0F); me_emit_u8(c, 0x7E);
    x86_modrm(c, 3, 15 & 7, int_dst & 7);
}
