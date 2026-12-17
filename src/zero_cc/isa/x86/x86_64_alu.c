/* x86-64 integer ALU, shift, extend and setcc emitters (MC + text-asm twins) */
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_64_internal.h"
#include "zero_cc/isa/x86/x86_64_asm_internal.h"
#include "zero_cc/ir/abi_classify.h"

void x86_emit_idiv(ZeroCCCompiler *c, int src) {
    /* idiv r/m64  (F7 /7) */
    x86_rex(c, 1, 0, 0, (src >> 3) & 1);
    me_emit_u8(c, 0xF7);
    x86_modrm(c, 3, 7, src);
}

/* Shared signed division: quotient (want_rem=0) or remainder (want_rem=1) of src1/src2 into dst.
 * Clobbers rax, rdx and r11.  No stack scratch: LRA reserves VREG_0/VREG_2
 * (rax/rdx) at every OP_DIV/OP_MOD, so no user temp is live in rax/rdx here
 * (a push/pop save would write into the red zone and corrupt frame slots in
 * frameless -O0 functions - c-torture pr94412.c). */
void x86_divmod(ZeroCCCompiler *c, int dst, int src1, int src2, int want_rem) {
    int divisor = src2;
    if (divisor == X86_RAX || divisor == X86_RDX) {
        x86_mov_rr(c, X86_R11, divisor);  /* keep divisor out of rax/rdx */
        divisor = X86_R11;
    }

    x86_mov_rr(c, X86_RAX, src1);
    if (c->lowering.div_is_unsigned) {
        /* xor %edx, %edx (31 D2) + div r/m64 (REX.W F7 /6) */
        me_emit_u8(c, 0x31);
        me_emit_u8(c, 0xD2);
        x86_rex(c, 1, 0, 0, (divisor >> 3) & 1);
        me_emit_u8(c, 0xF7);
        x86_modrm(c, 3, 6, divisor);
    } else {
        x86_emit_cqo(c);
        x86_emit_idiv(c, divisor);
    }

    /* Result: quotient in rax (div) or remainder in rdx (mod).  Move it to
     * dst unless dst already IS the result register — dst==rdx for a DIV
     * holds the remainder, and dst==rax for a MOD holds the quotient, so
     * those two cases still need the move (pre-fix bug: `8/4` with the
     * result temp on rdx silently returned 8%4). */
    int result_reg = want_rem ? X86_RDX : X86_RAX;
    if (dst != result_reg) {
        x86_mov_rr(c, dst, result_reg);
    }
}

void x86_emit_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    x86_divmod(c, dst, src1, src2, 0);
}

/* DIV: x86-64 uses rax:rdx for division */
void x86_emit_div_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (src2 == 0 || src2 == 2) {
        fprintf(out, "\tmovq\t%%%s,%%r11\n", src2_name);
        src2_name = "r11";
    }
    if (src1 != 0) {  /* RAX */
        fprintf(out, "\tmovq\t%%%s,%%rax\n", src1_name);
    }
    if (c->lowering.div_is_unsigned) {
        fprintf(out, "\txorl\t%%edx, %%edx\n");
        fprintf(out, "\tdivq\t%%%s\n", src2_name);
    } else {
        fprintf(out, "\tcqo\n");
        fprintf(out, "\tidivq\t%%%s\n", src2_name);
    }
    if (dst != 0) {
        fprintf(out, "\tmovq\t%%rax,%%%s\n", dst_name);
    }
}

void x86_emit_mod(ZeroCCCompiler *c, int dst, int src1, int src2) {
    x86_divmod(c, dst, src1, src2, 1);
}

/* MOD: x86-64 uses rax:rdx for division, remainder is in rdx */
void x86_emit_mod_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (src2 == 0 || src2 == 2) {
        fprintf(out, "\tmovq\t%%%s,%%r11\n", src2_name);
        src2_name = "r11";
    }
    if (src1 != 0) {  /* RAX */
        fprintf(out, "\tmovq\t%%%s,%%rax\n", src1_name);
    }
    if (c->lowering.div_is_unsigned) {
        fprintf(out, "\txorl\t%%edx, %%edx\n");
        fprintf(out, "\tdivq\t%%%s\n", src2_name);
    } else {
        fprintf(out, "\tcqo\n");
        fprintf(out, "\tidivq\t%%%s\n", src2_name);
    }
    if (dst != 2) {  /* RDX */
        fprintf(out, "\tmovq\t%%rdx,%%%s\n", dst_name);
    }
}

void x86_emit_and(ZeroCCCompiler *c, int dst, int src1, int src2) {
    x86_alu3_comm(c, 0x21, dst, src1, src2);
}

/* AND */
void x86_emit_and_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\tandq\t%%%s,%%%s\n", src2_name, dst_name);
}

void x86_emit_or(ZeroCCCompiler *c, int dst, int src1, int src2) {
    x86_alu3_comm(c, 0x09, dst, src1, src2);
}

/* OR */
void x86_emit_or_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\torq\t%%%s,%%%s\n", src2_name, dst_name);
}

void x86_emit_xor(ZeroCCCompiler *c, int dst, int src1, int src2) {
    x86_alu3_comm(c, 0x31, dst, src1, src2);
}

/* XOR */
void x86_emit_xor_asm(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);

    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\txorq\t%%%s,%%%s\n", src2_name, dst_name);
}

/* Register-register shift shared by shl/shr/sar: <op> dst_reg, cl.
 * The x86 shift count must live in RCX (physical register 1).
 * Aliasing-safe: src1 (value) and src2 (count) may alias dst_reg or each
 * other (e.g. compound assignment `x <<= y` lowers to SHL rX, rVal, rX).
 * Strategy: materialize the count into RCX before clobbering anything that
 * may hold it, then place the value at the shift destination, then shift.
 * reg_field: 4 = shl, 5 = shr, 7 = sar. */
void x86_emit_shift(ZeroCCCompiler *c, int dst_reg, int src1, int src2, int reg_field) {
    if (dst_reg == 1) {
        /* Result lands in RCX, which must hold the count at shift time. */
        if (src1 == 1) {
            if (src2 == 1) {
                /* RCX holds both value and count: shift in place. */
                x86_rex(c, 1, 0, 0, 0);
                me_emit_u8(c, 0xd3);
                x86_modrm(c, 3, reg_field, 1); /* shl rcx, cl */
                return;
            }
            /* Value in RCX, count elsewhere: copy value to scratch, move
             * count to RCX, shift scratch, move result back to RCX. */
            int temp_reg = (src2 == 10) ? 11 : 10;  /* r10/r11 scratch, avoid src2 */
            x86_mov_rr(c, temp_reg, 1);
            x86_mov_rr(c, 1, src2);
            x86_rex(c, 1, 0, 0, (temp_reg >> 3) & 1);
            me_emit_u8(c, 0xd3);
            x86_modrm(c, 3, reg_field, temp_reg & 7);
            x86_mov_rr(c, 1, temp_reg);
            return;
        }
        /* Value not in RCX: shift src1 in place (safe, result goes to RCX
         * anyway), then move the result into RCX. */
        if (src2 != 1) {
            x86_mov_rr(c, 1, src2);
        }
        x86_rex(c, 1, 0, 0, (src1 >> 3) & 1);
        me_emit_u8(c, 0xd3);
        x86_modrm(c, 3, reg_field, src1 & 7); /* <op> src1, cl */
        x86_mov_rr(c, 1, src1);
        return;
    }

    /* dst_reg != RCX. */
    if (src1 == 1) {
        if (src2 == 1) {
            /* Self-shift: value == count == RCX. */
            x86_mov_rr(c, dst_reg, 1);
            x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
            me_emit_u8(c, 0xd3);
            x86_modrm(c, 3, reg_field, dst_reg & 7);
            return;
        }
        /* Value in RCX, count elsewhere (src2 may alias dst): copy value out
         * first, then move the count in. */
        int temp_reg = (src2 == 10) ? 11 : 10;  /* r10/r11 scratch, avoid src2 */
        x86_mov_rr(c, temp_reg, 1);
        x86_mov_rr(c, 1, src2);
        x86_mov_rr(c, dst_reg, temp_reg);
        x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
        me_emit_u8(c, 0xd3);
        x86_modrm(c, 3, reg_field, dst_reg & 7);
        return;
    }

    /* src1 != RCX: move count first (dst != RCX, so this cannot destroy the
     * count's source even when src2 == dst_reg), then the value. */
    if (src2 != 1) {
        x86_mov_rr(c, 1, src2);
    }
    if (dst_reg != src1) {
        x86_mov_rr(c, dst_reg, src1);
    }
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    me_emit_u8(c, 0xd3);
    x86_modrm(c, 3, reg_field, dst_reg & 7); /* <op> dst_reg, cl */
}

/* Text-asm twin of x86_emit_shift: aliasing-safe shift with RCX (phys reg 1). */
static void x86_emit_shift_asm(ZeroCCCompiler *c, int dst_reg, int src1, int src2,
                               const char *mnem, FILE *out) {
    if (dst_reg == 1) {
        if (src1 == 1) {
            if (src2 == 1) {
                fprintf(out, "\t%s\t%%cl,%%rcx\n", mnem);
                return;
            }
            int temp_reg = (src2 == 10) ? 11 : 10;
            const char *temp_name = BE(c)->core.get_hw_reg_name(temp_reg);
            const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
            fprintf(out, "\tmovq\t%%rcx,%%%s\n", temp_name);
            fprintf(out, "\tmovq\t%%%s,%%rcx\n", src2_name);
            fprintf(out, "\t%s\t%%cl,%%%s\n", mnem, temp_name);
            fprintf(out, "\tmovq\t%%%s,%%rcx\n", temp_name);
            return;
        }
        const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
        if (src2 != 1) {
            fprintf(out, "\tmovq\t%%%s,%%rcx\n", BE(c)->core.get_hw_reg_name(src2));
        }
        fprintf(out, "\t%s\t%%cl,%%%s\n", mnem, src1_name);
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", src1_name);
        return;
    }

    const char *dst_name = BE(c)->core.get_hw_reg_name(dst_reg);
    if (src1 == 1) {
        if (src2 == 1) {
            fprintf(out, "\tmovq\t%%rcx,%%%s\n", dst_name);
            fprintf(out, "\t%s\t%%cl,%%%s\n", mnem, dst_name);
            return;
        }
        int temp_reg = (src2 == 10) ? 11 : 10;
        const char *temp_name = BE(c)->core.get_hw_reg_name(temp_reg);
        const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
        fprintf(out, "\tmovq\t%%rcx,%%%s\n", temp_name);
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", src2_name);
        fprintf(out, "\tmovq\t%%%s,%%%s\n", temp_name, dst_name);
        fprintf(out, "\t%s\t%%cl,%%%s\n", mnem, dst_name);
        return;
    }

    if (src2 != 1) {
        fprintf(out, "\tmovq\t%%%s,%%rcx\n", BE(c)->core.get_hw_reg_name(src2));
    }
    if (dst_reg != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", BE(c)->core.get_hw_reg_name(src1), dst_name);
    }
    fprintf(out, "\t%s\t%%cl,%%%s\n", mnem, dst_name);
}

/* shl dst_reg, cl (dst = src1 << src2) */
void x86_emit_shl(ZeroCCCompiler *c, int dst_reg, int src1, int src2) {
    x86_emit_shift(c, dst_reg, src1, src2, 4);
}

/* SHL */
void x86_emit_shl_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    x86_emit_shift_asm(c, dst, src, shift, "shlq", out);
}

void x86_emit_cmp(ZeroCCCompiler *c, int src1, int src2) {
    /* cmp src1, src2  (flags from src1 - src2) */
    x86_alu(c, 0x39, src1, src2);
}

/* CMP */
void x86_emit_cmp_asm(ZeroCCCompiler *c, int src1, int src2, FILE *out) {
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    const char *src2_name = BE(c)->core.get_hw_reg_name(src2);
    fprintf(out, "\tcmpq\t%%%s,%%%s\n", src2_name, src1_name);
}

void x86_emit_cond_set(ZeroCCCompiler *c, int dst, int cond) {
    /* setcc dst based on condition code (flags set by previous cmp).
     * 6-9 are the float-safe CF/ZF-only variants (C12 remap):
     * 6=setb, 7=setbe, 8=seta, 9=setae.
     * 10=FP_EQ (sete && !parity), 11=FP_NE (setne || parity),
     * 12=FP_UNORD (setp / parity), 13=FP_ORD (setnp / !parity). */
    static const uint8_t setcc_codes[] =
        {0x9C, 0x9E, 0x9F, 0x9D, 0x94, 0x95, 0x92, 0x96, 0x97, 0x93};
    if (cond >= 0 && cond <= 9) {
        x86_emit_setcc(c, dst, setcc_codes[cond]);
    } else if (cond == 10) { /* CC_FP_EQ: sete dst8; jnp skip; movb $0, dst8; skip: movzx dst64, dst8 */
        x86_emit_setcc(c, dst, 0x94);
        me_emit_u8(c, 0x7B); /* jnp */
        size_t p = me_get_offset(c);
        me_emit_u8(c, 0);
        size_t m_start = me_get_offset(c);
        if (dst >= 4) {
            me_emit_u8(c, 0x40 | ((dst >> 3) & 1));
        }
        me_emit_u8(c, 0xB0 | (dst & 7));
        me_emit_u8(c, 0);
        size_t m_end = me_get_offset(c);
        c->out.text_section.data[p] = (uint8_t)(m_end - m_start);
    } else if (cond == 11) { /* CC_FP_NE: setne dst8; jnp skip; movb $1, dst8; skip: movzx dst64, dst8 */
        x86_emit_setcc(c, dst, 0x95);
        me_emit_u8(c, 0x7B); /* jnp */
        size_t p = me_get_offset(c);
        me_emit_u8(c, 0);
        size_t m_start = me_get_offset(c);
        if (dst >= 4) {
            me_emit_u8(c, 0x40 | ((dst >> 3) & 1));
        }
        me_emit_u8(c, 0xB0 | (dst & 7));
        me_emit_u8(c, 1);
        size_t m_end = me_get_offset(c);
        c->out.text_section.data[p] = (uint8_t)(m_end - m_start);
    } else if (cond == 12) { /* CC_FP_UNORD: setp */
        x86_emit_setcc(c, dst, 0x9A);
    } else if (cond == 13) { /* CC_FP_ORD: setnp */
        x86_emit_setcc(c, dst, 0x9B);
    }
}

void x86_emit_rol64_imm(ZeroCCCompiler *c, int dst, int src, unsigned count) {
    x86_mov_rr(c, dst, src);
    x86_rex(c, 1, 0, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0xC1);
    x86_modrm(c, 3, 0, dst);
    me_emit_u8(c, (uint8_t)count);
}

void x86_emit_rol64_imm_asm(ZeroCCCompiler *c, int dst, int src, unsigned count, FILE *out) {
    const char *d = BE(c)->core.get_hw_reg_name(dst);
    if (dst != src) fprintf(out, "\tmovq\t%%%s,%%%s\n", BE(c)->core.get_hw_reg_name(src), d);
    fprintf(out, "\trolq\t$%u,%%%s\n", count, d);
}

/* No scratch register and no flag clobber. If the destination already
 * holds the true value, select its opposite with the inverse condition. */
void x86_emit_cmov_gt(ZeroCCCompiler *c, int dst, int no, int yes) {
    bool invert = dst == yes;
    int src = invert ? no : yes;
    if (!invert) x86_mov_rr(c, dst, no);
    if (src == dst) return;
    x86_rex(c, 1, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, invert ? 0x4E : 0x4F);
    x86_modrm(c, 3, dst, src);
}

void x86_emit_cmov_gt_asm(ZeroCCCompiler *c, int dst, int no, int yes, FILE *out) {
    bool invert = dst == yes;
    int src = invert ? no : yes;
    const char *d = BE(c)->core.get_hw_reg_name(dst);
    if (!invert && dst != no) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", BE(c)->core.get_hw_reg_name(no), d);
    }
    if (src != dst) {
        fprintf(out, "\tcmov%s\t%%%s,%%%s\n", invert ? "le" : "g",
                BE(c)->core.get_hw_reg_name(src), d);
    }
}

/* COND_SET: setcc into the low byte of the destination register itself,
 * then zero-extend. Using a fixed scratch (e.g. %al) corrupts any live
 * value held in the scratch register (e.g. a LICM-hoisted operand in RAX). */
void x86_emit_cond_set_asm(ZeroCCCompiler *c, int dst, int cond, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *dst8_name = x86_reg8_name(dst);
    const char *cc[] = {"l", "le", "g", "ge", "e", "ne", "b", "be", "a", "ae"};
    if (cond == 10) { /* CC_FP_EQ: sete dst8; jnp 1f; movb $0, dst8; 1: movzbq */
        uint32_t lbl = c->ir.ovf_label++;
        fprintf(out, "\tsete\t%%%s\n", dst8_name);
        fprintf(out, "\tjnp\t.Lfp_eq_%u\n", lbl);
        fprintf(out, "\tmovb\t$0, %%%s\n", dst8_name);
        fprintf(out, ".Lfp_eq_%u:\n", lbl);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 11) { /* CC_FP_NE: setne dst8; jnp 1f; movb $1, dst8; 1: movzbq */
        uint32_t lbl = c->ir.ovf_label++;
        fprintf(out, "\tsetne\t%%%s\n", dst8_name);
        fprintf(out, "\tjnp\t.Lfp_ne_%u\n", lbl);
        fprintf(out, "\tmovb\t$1, %%%s\n", dst8_name);
        fprintf(out, ".Lfp_ne_%u:\n", lbl);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 12) { /* CC_FP_UNORD: setp dst8; movzbq */
        fprintf(out, "\tsetp\t%%%s\n", dst8_name);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond == 13) { /* CC_FP_ORD: setnp dst8; movzbq */
        fprintf(out, "\tsetnp\t%%%s\n", dst8_name);
        fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
        return;
    }
    if (cond < 0 || cond > 9) return;
    fprintf(out, "\tset%s\t%%%s\n", cc[cond], dst8_name);
    fprintf(out, "\tmovzbq\t%%%s,%%%s\n", dst8_name, dst_name);
}

void x86_emit_neg(ZeroCCCompiler *c, int dst, int src) {
    x86_mov_rr(c, dst, src);
    x86_rex(c, 1, 0, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0xF7);                /* neg r/m64 (F7 /3) */
    x86_modrm(c, 3, 3, dst);
}

/* NEG */
void x86_emit_neg_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src_name = BE(c)->core.get_hw_reg_name(src);
    fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
    fprintf(out, "\tnegq\t%%%s\n", dst_name);
}

/* In-place width extension (dst == src expected). Verified encodings:
 * zext32: mov r32, r32 (0x89) - any 32-bit write clears the upper 32 bits
 *         (x86-64 has no MOVZX r64, r/m32!)
 * zext16: movzx r64, r/m16 (REX.W 0F B7)
 * zext8:  movzx r64, r/m8  (REX.W 0F B6)
 * sext32: movsxd r64, r/m32 (REX.W 63)
 * sext16: movsx r32, r/m16 (0F BF) then movsxd r64, r32 (REX.W 63)
 * sext8:  movsx r32, r/m8  (0F BE) then movsxd r64, r32 (REX.W 63) */
void x86_emit_extend(ZeroCCCompiler *c, int dst, int src, int width, int sign) {
    if (width >= 8 || width == 0) {
        /* Not a narrow extension: width 0 means "no mark" per the
         * Instr.width encoding (ir.h) and 8+ the zero-extend flag; the
         * value already fills the register, so at most a move is needed
         * (they previously fell through to the 16-bit path and truncated
         * the value). */
        if (dst != src) {
            x86_rex(c, 1, (src >> 3) & 1, 0, (dst >> 3) & 1);
            me_emit_u8(c, 0x89);
            x86_modrm(c, 3, src, dst);
        }
        return;
    }
    if (width == 4) {
        if (sign) {
            /* MOVSXD r64, r/m32: destination in the REG field, source in the
             * RM field. Using dst for the RM field mis-encodes whenever
             * dst >= 8 and src < 8 (REX.B stays clear but the rm nibble comes
             * from dst) - e.g. r12 <- sext(rdx) emitted as "movslq %esp,%r12". */
            x86_rex(c, 1, (dst >> 3) & 1, 0, (src >> 3) & 1);
            me_emit_u8(c, 0x63);
            x86_modrm(c, 3, dst, src);
        } else {
            /* MOV r/m32, r32 (clears upper 32 bits of dst): destination in
             * the RM field, source in the REG field. */
            x86_rex(c, 0, (src >> 3) & 1, 0, (dst >> 3) & 1);
            me_emit_u8(c, 0x89);
            x86_modrm(c, 3, src, dst);
        }
        return;
    }
    if (width == 1) {
        /* Byte register r/m8 encoding (verified against the GNU assembler:
         * movzbl %bl -> 0F B6 C3, %dh -> 0F B6 C6, %sil -> 40 0F B6 C6,
         * %dil -> 40 0F B6 C7, %bpl -> 40 0F B6 C5, %spl -> 40 0F B6 C4).
         * The modrm 0-7 field is NOT 1:1 with the register index:
         * phys 4-7 (rsp/rbp/rsi/rdi) need the REX X-bit, 8-15 the B-bit. */
        static const int byte_rex_x[] = {0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0};
        static const int byte_rex_b[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1};
        int rm = src & 7;
        int rex_x = byte_rex_x[src];
        int rex_b = byte_rex_b[src];
        int rex_r = (dst >> 3) & 1;
        if (sign && c->opts.opt_level >= OPT_LEVEL_O2) {
            /* REX.W selects the low-byte register and extends directly to qword. */
            x86_rex(c, 1, rex_r, 0, rex_b);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0xBE);
            x86_modrm(c, 3, dst, rm);
        } else if (sign) {
            /* movsx r32, r/m8 (byte-mapped rm), then movsxd r64, r32
             * (32-bit register operand: normal modrm index). */
            x86_rex(c, 0, rex_r, rex_x, rex_b);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0xBE);
            x86_modrm(c, 3, dst, rm);
            x86_rex(c, 1, rex_r, 0, (dst >> 3) & 1);
            me_emit_u8(c, 0x63);
            x86_modrm(c, 3, dst, dst);
        } else {
            /* movzx r64, r/m8 */
            x86_rex(c, 1, rex_r, rex_x, rex_b);
            me_emit_u8(c, 0x0F);
            me_emit_u8(c, 0xB6);
            x86_modrm(c, 3, dst, rm);
        }
        return;
    }
    /* width 2 */
    if (!sign) {
        /* movzx r64, r/m16 - single instruction (dest = REG, src = RM) */
        x86_rex(c, 1, (dst >> 3) & 1, 0, (src >> 3) & 1);
        me_emit_u8(c, 0x0F);
        me_emit_u8(c, 0xB7);
        x86_modrm(c, 3, dst, src);
        return;
    }
    /* sext8/16: movsx r32, src then movsxd r64, r32.
     * 0F BE = MOVSX r32,r/m8 (byte); 0F BF = MOVSX r32,r/m16 (word). */
    x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0xBF);
    x86_modrm(c, 3, dst, src);
    x86_rex(c, 1, (dst >> 3) & 1, 0, (dst >> 3) & 1);
    me_emit_u8(c, 0x63);
    x86_modrm(c, 3, dst, dst);
}

/* Width extension. src is the value register, dst the destination;
 * they coincide only for in-place extensions. */
void x86_emit_extend_asm(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (width >= 8 || width == 0) {
        /* Not a narrow extension (width 0 = "no mark" per the Instr.width
         * encoding; 8+ = zero-extend flag): at most a move is needed. */
        if (dst != src)
            fprintf(out, "\tmovq\t%%%s,%%%s\n", BE(c)->core.get_hw_reg_name(src), dst_name);
        return;
    }
    if (width == 4) {
        if (sign) fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(src), dst_name);
        else fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(src), x86_reg32_name(dst));
        return;
    }
    if (width == 1) {
        if (sign && c->opts.opt_level >= OPT_LEVEL_O2) {
            fprintf(out, "\tmovsbq\t%%%s,%%%s\n", x86_reg8_name(src), dst_name);
        } else if (sign) {
            fprintf(out, "\tmovsbl\t%%%s,%%%s\n", x86_reg8_name(src), x86_reg32_name(dst));
            fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), dst_name);
        } else {
            /* No 64-bit-destination form of movzbl is accepted by GAS; use a
             * 32-bit destination (which zeroes the upper half). */
            fprintf(out, "\tmovzbl\t%%%s,%%%s\n", x86_reg8_name(src), x86_reg32_name(dst));
            fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst));
        }
        return;
    }
    /* width 2 */
    if (!sign) {
        /* No 64-bit-destination form exists for movzwl; use two 32-bit ops
         * (the 32-bit write clears the upper half). */
        fprintf(out, "\tmovzwl\t%%%s,%%%s\n", x86_reg16_name(src), x86_reg32_name(dst));
        fprintf(out, "\tmovl\t%%%s,%%%s\n", x86_reg32_name(dst), x86_reg32_name(dst));
        return;
    }
    fprintf(out, "\tmovswl\t%%%s,%%%s\n", x86_reg16_name(src), x86_reg32_name(dst));
    fprintf(out, "\tmovslq\t%%%s,%%%s\n", x86_reg32_name(dst), dst_name);
}

/* add dst_reg, imm */
void x86_emit_add_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    if (imm >= -128 && imm <= 127) {
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, 0, dst_reg & 7);
        me_emit_u8(c, (uint8_t)imm);
    } else {
        me_emit_u8(c, 0x81);
        x86_modrm(c, 3, 0, dst_reg & 7);
        me_emit_u32(c, (uint32_t)(int32_t)imm);
    }
}

/* ADD_IMM: addq $imm, dst (Sprint 40: was missing from -S) */
void x86_emit_add_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\taddq\t$%ld,%%%s\n", (long)imm, dst_name);
}

/* sub dst_reg, imm */
void x86_emit_sub_imm(ZeroCCCompiler *c, int dst_reg, int16_t imm) {
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    if (imm >= -128 && imm <= 127) {
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, 5, dst_reg & 7);
        me_emit_u8(c, (uint8_t)imm);
    } else {
        me_emit_u8(c, 0x81);
        x86_modrm(c, 3, 5, dst_reg & 7);
        me_emit_u32(c, (uint32_t)(int32_t)imm);
    }
}

/* SUB_IMM: subq $imm, dst */
void x86_emit_sub_imm_asm(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tsubq\t$%ld,%%%s\n", (long)imm, dst_name);
}

/* inc dst_reg */
void x86_emit_inc(ZeroCCCompiler *c, int dst_reg) {
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    me_emit_u8(c, 0xff);
    x86_modrm(c, 3, 0, dst_reg & 7);
}

/* INC: incq dst */
void x86_emit_inc_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tincq\t%%%s\n", dst_name);
}

/* dec dst_reg */
void x86_emit_dec(ZeroCCCompiler *c, int dst_reg) {
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    me_emit_u8(c, 0xff);
    x86_modrm(c, 3, 1, dst_reg & 7);
}

/* DEC: decq dst */
void x86_emit_dec_asm(ZeroCCCompiler *c, int dst, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    fprintf(out, "\tdecq\t%%%s\n", dst_name);
}

/* sar dst_reg, cl (arithmetic shift right) */
void x86_emit_sar(ZeroCCCompiler *c, int dst_reg, int src1, int src2) {
    x86_emit_shift(c, dst_reg, src1, src2, 7);
}

/* SAR */
void x86_emit_sar_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    x86_emit_shift_asm(c, dst, src, shift, "sarq", out);
}

/* shr dst_reg, cl (dst = src1 >> src2) */
void x86_emit_shr(ZeroCCCompiler *c, int dst_reg, int src1, int src2) {
    x86_emit_shift(c, dst_reg, src1, src2, 5);
}

/* SHR */
void x86_emit_shr_asm(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out) {
    x86_emit_shift_asm(c, dst, src, shift, "shrq", out);
}

/* Generic condition code setting into dst_reg (zero-extended to 64-bit) */
void x86_emit_setcc(ZeroCCCompiler *c, int dst_reg, uint8_t cond_byte) {
    /* setcc dst8 */
    me_emit_u8(c, 0x40 | ((dst_reg >> 3) & 1));
    me_emit_u8(c, 0x0f);
    me_emit_u8(c, cond_byte);
    x86_modrm(c, 3, 0, dst_reg & 7);
    /* movzx dst64, dst8 */
    x86_rex(c, 1, (dst_reg >> 3) & 1, 0, (dst_reg >> 3) & 1);
    me_emit_u8(c, 0x0f);
    me_emit_u8(c, 0xb6);
    x86_modrm(c, 3, dst_reg & 7, dst_reg & 7);
}

/* setl dst_reg */
void x86_emit_setl(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x9c);
}

/* setle dst_reg */
void x86_emit_setle(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x9e);
}

/* setg dst_reg */
void x86_emit_setg(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x9f);
}

/* setge dst_reg */
void x86_emit_setge(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x9d);
}

/* sete dst_reg */
void x86_emit_sete(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x94);
}

/* setne dst_reg */
void x86_emit_setne(ZeroCCCompiler *c, int dst_reg) {
    x86_emit_setcc(c, dst_reg, 0x95);
}

/* not dst_reg */
void x86_emit_not(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    if (dst_reg != src_reg) {
        x86_mov_rr(c, dst_reg, src_reg);
    }
    x86_rex(c, 1, 0, 0, (dst_reg >> 3) & 1);
    me_emit_u8(c, 0xf7);
    x86_modrm(c, 3, 2, dst_reg & 7);
}

/* NOT: not dst (in-place bitwise NOT; copy src first when distinct,
 * mirroring the MC emitter) */
void x86_emit_not_asm(ZeroCCCompiler *c, int dst, int src, FILE *out) {
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    if (dst != src) {
        const char *src_name = BE(c)->core.get_hw_reg_name(src);
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src_name, dst_name);
    }
    fprintf(out, "\tnotq\t%%%s\n", dst_name);
}

/* lnot: !src_reg */
void x86_emit_lnot(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    x86_alu(c, 0x85, src_reg, src_reg);  /* test src_reg, src_reg */
    x86_emit_sete(c, dst_reg);
}

/* Sprint 492 (S-D): dst = src1 OP $imm and cmp $imm, src1 (folded MOV_IMM). */
void x86_emit_alu_imm_asm(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm, FILE *out) {
    const char *mnem;
    switch (op) {
    case OP_ADD: mnem = "addq"; break;
    case OP_SUB: mnem = "subq"; break;
    case OP_AND: mnem = "andq"; break;
    case OP_OR:  mnem = "orq";  break;
    case OP_XOR: mnem = "xorq"; break;
    case OP_SHL: mnem = "shlq"; break;
    case OP_SHR: mnem = "shrq"; break;
    case OP_SAR: mnem = "sarq"; break;
    default: return;
    }
    const char *dst_name = BE(c)->core.get_hw_reg_name(dst);
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    if (dst != src1) {
        fprintf(out, "\tmovq\t%%%s,%%%s\n", src1_name, dst_name);
    }
    fprintf(out, "\t%s\t$%ld,%%%s\n", mnem, (long)imm, dst_name);
}

void x86_emit_cmp_imm_asm(ZeroCCCompiler *c, int src1, int64_t imm, FILE *out) {
    const char *src1_name = BE(c)->core.get_hw_reg_name(src1);
    fprintf(out, "\tcmpq\t$%ld,%%%s\n", (long)imm, src1_name);
}

/* Sprint 492 (S-D): MC forms. dst = src1 OP $imm / cmp src1, $imm. */
void x86_emit_alu_imm(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm) {
    uint8_t grp;
    switch (op) {
    case OP_ADD: grp = 0; break;
    case OP_OR:  grp = 1; break;
    case OP_AND: grp = 4; break;
    case OP_SUB: grp = 5; break;
    case OP_XOR: grp = 6; break;
    case OP_SHL: case OP_SHR: case OP_SAR: {
        x86_mov_rr(c, dst, src1);
        x86_rex(c, 1, 0, 0, (dst >> 3) & 1);
        uint8_t sgrp = (op == OP_SHL) ? 4 : (op == OP_SHR) ? 5 : 7;
        if (imm == 1) {
            me_emit_u8(c, 0xD1);
            x86_modrm(c, 3, sgrp, dst & 7);
        } else {
            me_emit_u8(c, 0xC1);
            x86_modrm(c, 3, sgrp, dst & 7);
            me_emit_u8(c, (uint8_t)imm);
        }
        return;
    }
    default: return;
    }
    x86_mov_rr(c, dst, src1);
    x86_rex(c, 1, 0, 0, (dst >> 3) & 1);
    if (imm >= -128 && imm <= 127) {
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, grp, dst & 7);
        me_emit_u8(c, (uint8_t)(int8_t)imm);
    } else {
        me_emit_u8(c, 0x81);
        x86_modrm(c, 3, grp, dst & 7);
        me_emit_u32(c, (uint32_t)(int32_t)imm);
    }
}

void x86_emit_cmp_imm(ZeroCCCompiler *c, int src1, int64_t imm) {
    x86_rex(c, 1, 0, 0, (src1 >> 3) & 1);
    if (imm >= -128 && imm <= 127) {
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, 7, src1 & 7);
        me_emit_u8(c, (uint8_t)(int8_t)imm);
    } else {
        me_emit_u8(c, 0x81);
        x86_modrm(c, 3, 7, src1 & 7);
        me_emit_u32(c, (uint32_t)(int32_t)imm);
    }
}

/* Sprint 538: fold-gate range predicate (Sprint 492 ranges). */
bool x86_alu_imm_encodable(ZeroCCCompiler *c, uint16_t op, int64_t imm) {
    (void)c;
    switch (op) {
    case OP_ADD: case OP_SUB: case OP_AND: case OP_OR: case OP_XOR:
    case OP_CMP:
        return imm >= -2147483648LL && imm <= 2147483647LL;
    case OP_SHL: case OP_SHR: case OP_SAR:
        return imm >= 0 && imm <= 63;
    default:
        return false;
    }
}

/* Sprint 650: movl with a scale-four SIB and no displacement. */
void x86_emit_movl_indexed(ZeroCCCompiler *c, int reg, int base, int index, bool store) {
    x86_rex(c, 0, (reg >> 3) & 1, (index >> 3) & 1, (base >> 3) & 1);
    me_emit_u8(c, store ? 0x89 : 0x8b);
    const int mod = (base & 7) == X86_RBP ? 1 : 0;
    x86_modrm(c, mod, reg, X86_RSP);
    me_emit_u8(c, 0x80 | ((index & 7) << 3) | (base & 7));
    if (mod) me_emit_u8(c, 0);
}

void x86_emit_copy_low32(ZeroCCCompiler *c, int dst, int src, bool mul) {
    if (mul) {
        x86_rex(c, 0, (dst >> 3) & 1, 0, (src >> 3) & 1);
        me_emit_u8(c, 0x0f);
        me_emit_u8(c, 0xaf);
        x86_modrm(c, 3, dst, src);
    } else {
        x86_rex(c, 0, 0, 0, (dst >> 3) & 1);
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, 0, dst);
        me_emit_u8(c, 1);
    }
}

void x86_emit_copy_low32_asm(int dst, int src, bool mul, FILE *out) {
    if (mul) fprintf(out, "\timull\t%%%s,%%%s\n", x86_reg32_name(src), x86_reg32_name(dst));
    else fprintf(out, "\taddl\t$1,%%%s\n", x86_reg32_name(dst));
}
