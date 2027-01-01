/* RISC-V 64-bit raw (machine-code) scalar FP and RVV packed-op emitters,
 * split out of riscv64.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv64_internal.h"

/* Floating point operations (D extension; FP register numbers are used as-is) */
void riscv64_emit_load_fp(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset) {
    /* fld fd, offset(base) */
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV_REG(base_reg), 3, (int16_t)offset, 0x07));
    } else {
        int scratch = (base_reg != RV64_T5) ? RV64_T5 : ((base_reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base_reg), scratch, 0, 0));
        riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), scratch, 3, 0, 0x07));
    }
}

void riscv64_emit_store_fp(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset) {
    /* fsd fs, offset(base) */
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_S(RV_REG(base_reg), RV_REG(src_reg), 3, (int16_t)offset, 0x27));
    } else {
        int scratch = (base_reg != RV64_T5) ? RV64_T5 : ((base_reg != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base_reg), scratch, 0, 0));
        riscv_emit_u32(c, rv64_S(scratch, RV_REG(src_reg), 3, 0, 0x27));
    }
}

void riscv64_emit_vloadss(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    /* flw fd, offset(base) */
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 2, (int16_t)offset, 0x07));
    } else {
        int scratch = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base), scratch, 0, 0));
        riscv_emit_u32(c, rv64_I(RV_REG(dst), scratch, 2, 0, 0x07));
    }
    /* fcvt.d.s fd, fd - widen single to double (double FP model; a raw flw
     * leaves the float bit pattern in the low half of the 64-bit register,
     * i.e. a denormalized double - isa_qemu 07_float). */
    riscv64_emit_fp_cvtss2sd(c, dst, dst);
}

/* Sprint 115m: raw 4-byte ABI-float access - the register's low 32 bits ARE
 * the float pattern; no fcvt through the double-width scalar model. flw
 * zero-extends into the 64-bit F register (FLEN=64 on RV64D and RV32D). */

/* flw without the trailing fcvt.d.s widen. */
void riscv64_emit_vloadss_raw(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_I(RV_REG(dst), RV_REG(base), 2, (int16_t)offset, 0x07));
    } else {
        int scratch = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch, offset);
        riscv_emit_u32(c, rv64_R(scratch, RV_REG(base), scratch, 0, 0));
        riscv_emit_u32(c, rv64_I(RV_REG(dst), scratch, 2, 0, 0x07));
    }
}

void riscv64_emit_vstoress(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    /* fcvt.s.d f15, fs then fsw f15, offset(base) - narrow WITH ROUNDING
     * before the 32-bit store (a raw fsw truncates the low 32 bits of the
     * double bit pattern; the low half of the 2.5 double is 0x00000000).
     * f15 is the backend FP scratch (outside the allocatable f0-f7 pool);
     * fcvt.s.d with fs == f15 is a valid in-place narrowing. */
    const int scratch = 15;
    riscv_emit_u32(c, rv64_FP(scratch, RV_REG(src), 1, 0x20, 7));  /* fcvt.s.d f15, fs */
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_S(RV_REG(base), scratch, 2, (int16_t)offset, 0x27));
    } else {
        int scratch_gpr = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch_gpr, offset);
        riscv_emit_u32(c, rv64_R(scratch_gpr, RV_REG(base), scratch_gpr, 0, 0));
        riscv_emit_u32(c, rv64_S(scratch_gpr, scratch, 2, 0, 0x27));
    }
}

/* Sprint 115m: fsw without the leading fcvt.s.d narrow - stores the
 * register's low 32 bits (the ABI float pattern). */
void riscv64_emit_vstoress_raw(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    if (offset >= -2048 && offset <= 2047) {
        riscv_emit_u32(c, rv64_S(RV_REG(base), RV_REG(src), 2, (int16_t)offset, 0x27));
    } else {
        int scratch_gpr = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        riscv64_emit_mov_imm(c, scratch_gpr, offset);
        riscv_emit_u32(c, rv64_R(scratch_gpr, RV_REG(base), scratch_gpr, 0, 0));
        riscv_emit_u32(c, rv64_S(scratch_gpr, RV_REG(src), 2, 0, 0x27));
    }
}

void riscv64_emit_load_fp_rodata(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset) {
    /* auipc t5, 0; fld dst, 0(t5) with a string relocation on the fld
     * (the ELF writer attaches R_RISCV_PCREL_HI20 to the auipc).
     * Note: dst_reg is an FP register; auipc requires an integer register
     * (t5 = reserved address scratch; t0/t1 may hold live reloads). */
    riscv_emit_u32(c, rv64_AUIPC(RV64_T5, 0));
    size_t patch_pos = me_get_offset(c);
    if (zc_rv32_softfp(c))   /* the LO12 reloc needs an I-type at patch_pos */
        riscv_emit_u32(c, rv64_I(RV64_T5, RV64_T5, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(dst_reg), RV64_T5, 3, 0, 0x07));
    if (c->out.str_reloc_count < ZERO_CC_MAX_STR_RELOCS) {
        c->out.str_relocs[c->out.str_reloc_count].text_patch_offset = patch_pos;
        c->out.str_relocs[c->out.str_reloc_count].rodata_offset = rodata_offset;
        c->out.str_relocs[c->out.str_reloc_count].dst_reg = dst_reg;
        c->out.str_reloc_count++;
    }
}

void riscv64_emit_fp_add(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0x01, 7));   /* fadd.d */
}

void riscv64_emit_fp_sub(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0x05, 7));   /* fsub.d */
}

void riscv64_emit_fp_mul(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0x09, 7));  /* fmul.d */
}

void riscv64_emit_fp_div(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src1), RV_REG(src2), 0x0D, 7));  /* fdiv.d */
}

void riscv64_emit_fp_neg(ZeroCCCompiler *c, int dst, int src) {
    /* fneg.d fd, fs = fsgnjn.d fd, fs, fs (rm=1) */
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src), RV_REG(src), 0x11, 1));
}

/* FP compare: no instruction is emitted - the consumer (cond_set/jcond) */
void riscv64_emit_fp_cmp(ZeroCCCompiler *c, int src1, int src2) {
    (void)c; (void)src1; (void)src2;  /* state recorded by the MC dispatch */
}

void riscv64_emit_fp_cvtsi(ZeroCCCompiler *c, int int_dst, int fp_src) {
    /* fcvt.l.d rd, fs (round toward zero, rm=1) - 64-bit result, matching the
     * IR contract "CVTTSD2SI yields a 64-bit int" (narrower targets are
     * sign/zero-extended afterwards by the width fixup). On RV32 XLEN is 32,
     * so emit fcvt.w.d (rs2=0; fcvt.l.d is an illegal instruction on rv32). */
    int rs2 = (c->tgt.isa == ISA_RISCV32) ? 0 : 2;
    riscv_emit_u32(c, rv64_FP(RV_REG(int_dst), RV_REG(fp_src), rs2, 0x61, 1));
}

void riscv64_emit_fp_cvtsf(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* fcvt.d.l fd, rs on RV64 (64-bit source, like x86 cvtsi2sd with REX.W;
     * IR ints are kept sign-extended to 64 bits, so a 32-bit read would
     * truncate long and zero-extended unsigned values). RV32 has no .l form
     * and keeps fcvt.d.w. Round to nearest even (dynamic rm=7). */
    int rs2 = (c->tgt.isa == ISA_RISCV32) ? 0 : 2;
    riscv_emit_u32(c, rv64_FP(RV_REG(fp_dst), RV_REG(int_src), rs2, 0x69, 7));
}

void riscv64_emit_fp_mov(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    /* fmv.d fd, fs = fsgnj.d fd, fs, fs (rm=0) */
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src), RV_REG(src), 0x11, 0));
}

void riscv64_emit_fp_cvtss2sd(ZeroCCCompiler *c, int dst, int src) {
    /* FCVT.D.S canonicalizes NaNs to positive. Capture the binary32 sign
     * before an in-place widen, then force a negative result's sign without
     * changing payload, class, rounding mode or exception flags. FMV.X.W
     * sign-extends on RV64 and already has the correct sign on RV32. */
    int d = RV_REG(dst), s = RV_REG(src);
    riscv_emit_u32(c, rv64_FP(RV64_T5, s, 0, 0x70, 0));     /* fmv.x.w t5, fs */
    riscv_emit_u32(c, rv64_FP(d, s, 0, 0x21, 0));           /* fcvt.d.s fd, fs */
    if (zc_rv32_softfp(c)) return;   /* __extendsfdf2 keeps the sign; expansion breaks +12 */
    riscv_emit_u32(c, rv64_B(RV64_T5, 0, 5, 12));           /* bgez t5, done */
    riscv_emit_u32(c, rv64_FP(d, d, d, 0x11, 2));           /* fabs.d fd, fd */
    riscv_emit_u32(c, rv64_FP(d, d, d, 0x11, 1));           /* fneg.d fd, fd */
}

void riscv64_emit_fp_cvttsd2ss(ZeroCCCompiler *c, int dst, int src) {
    /* fcvt.s.d fd, fs (rm=7) - model double -> ABI float (in-register
     * narrow; Sprint 115m float return epilogue). */
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src), 1, 0x20, 7));
}



void riscv64_emit_fp_cvtsd2ss(ZeroCCCompiler *c, int dst, int src) {
    /* fcvt.s.d fd, fs (rs2=1, rm=7) - narrow double to single (GNU vector
     * per-lane). Note the encoding is NOT the mirror of fcvt.d.s: the
     * assembler encodes fcvt.s.d as f7=0x20, rs2=1, f3=7. */
    riscv_emit_u32(c, rv64_FP(RV_REG(dst), RV_REG(src), 1, 0x20, 7));
}

void riscv64_emit_fp_cvtsi2ss(ZeroCCCompiler *c, int fp_dst, int int_src) {
    /* fcvt.s.w fd, rs (rm=7) */
    riscv_emit_u32(c, rv64_FP(RV_REG(fp_dst), RV_REG(int_src), 0, 0x68, 7));
}

void riscv64_emit_vload(ZeroCCCompiler *c, int dst, int base, int32_t offset) {
    int addr_reg = base;
    if (offset != 0) {
        int scratch = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        if (offset >= -2048 && offset <= 2047) {
            riscv_emit_u32(c, rv64_I(scratch, RV_REG(base), 0, (int16_t)offset, 0x13));
        } else {
            riscv64_emit_mov_imm(c, scratch, offset);
            riscv_emit_u32(c, rv64_R(scratch, RV_REG(base), scratch, 0, 0x33));
        }
        addr_reg = scratch;
    }
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x02006007 | ((RV_REG(addr_reg) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vle32.v */
}

void riscv64_emit_vstore(ZeroCCCompiler *c, int src, int base, int32_t offset) {
    int addr_reg = base;
    if (offset != 0) {
        int scratch = (base != RV64_T5) ? RV64_T5 : ((base != RV64_T0) ? RV64_T0 : RV64_T1);
        if (offset >= -2048 && offset <= 2047) {
            riscv_emit_u32(c, rv64_I(scratch, RV_REG(base), 0, (int16_t)offset, 0x13));
        } else {
            riscv64_emit_mov_imm(c, scratch, offset);
            riscv_emit_u32(c, rv64_R(scratch, RV_REG(base), scratch, 0, 0x33));
        }
        addr_reg = scratch;
    }
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x02006027 | ((RV_REG(addr_reg) & 0x1F) << 15) | ((RV_REG(src) & 0x1F) << 7));  /* vse32.v */
}

void riscv64_emit_vaddps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x02001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfadd.vv */
}

void riscv64_emit_vsubps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x0A001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfsub.vv */
}

void riscv64_emit_vmulps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x92001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfmul.vv */
}

void riscv64_emit_vdivps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x82001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfdiv.vv */
}

void riscv64_emit_vaddpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD817057);  /* vsetivli zero, 2, e64, m1, ta, ma */
    riscv_emit_u32(c, 0x02001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfadd.vv */
}

void riscv64_emit_vsubpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD817057);  /* vsetivli zero, 2, e64, m1, ta, ma */
    riscv_emit_u32(c, 0x0A001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfsub.vv */
}

void riscv64_emit_vmulpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD817057);  /* vsetivli zero, 2, e64, m1, ta, ma */
    riscv_emit_u32(c, 0x92001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfmul.vv */
}

void riscv64_emit_vdivpd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD817057);  /* vsetivli zero, 2, e64, m1, ta, ma */
    riscv_emit_u32(c, 0x82001057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vfdiv.vv */
}

void riscv64_emit_vpaddb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xcc087057u);  /* vsetivli zero, 16, e8, m1, ta, ma */
    riscv_emit_u32(c, 0x02000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vadd.vv */
}

void riscv64_emit_vpsubb(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xcc087057u);  /* vsetivli zero, 16, e8, m1, ta, ma */
    riscv_emit_u32(c, 0x0A000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vsub.vv */
}

void riscv64_emit_vpaddw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xcc847057u);  /* vsetivli zero, 8, e16, m1, ta, ma */
    riscv_emit_u32(c, 0x02000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vadd.vv */
}

void riscv64_emit_vpsubw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xcc847057u);  /* vsetivli zero, 8, e16, m1, ta, ma */
    riscv_emit_u32(c, 0x0A000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vsub.vv */
}

void riscv64_emit_vpmullw(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xcc847057u);  /* vsetivli zero, 8, e16, m1, ta, ma */
    riscv_emit_u32(c, 0x96002057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vmul.vv */
}

void riscv64_emit_vpaddd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x02000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vadd.vv */
}

void riscv64_emit_vpsubd(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x0A000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vsub.vv */
}

void riscv64_emit_vpmulld(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x96002057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vmul.vv */
}

void riscv64_emit_vmovaps(ZeroCCCompiler *c, int dst, int src) {
    if (dst == src) return;
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x5E008057 | ((RV_REG(src) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vmv.v.v */
}

void riscv64_emit_vandps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x26000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vand.vv */
}

void riscv64_emit_vorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x2A000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vor.vv */
}

void riscv64_emit_vxorps(ZeroCCCompiler *c, int dst, int src1, int src2) {
    /* Sprint 1418: the zero idiom (dst == src1 == src2, the
     * vectorizer's v_zero / reduction accumulator) must zero every
     * VLMAX lane, not the fixed 4: scalable loops at VLEN > 128
     * read the garbage upper lanes. Restore the fixed config after. */
    if (dst == src1 && dst == src2)
        riscv_emit_u32(c, 0x0D007F57);  /* vsetvli t5, zero, e32, m1, ta, ma (VLMAX) */
    else
        riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
    riscv_emit_u32(c, 0x2E000057 | ((RV_REG(src1) & 0x1F) << 20) | ((RV_REG(src2) & 0x1F) << 15) | ((RV_REG(dst) & 0x1F) << 7));  /* vxor.vv */
    if (dst == src1 && dst == src2)
        riscv_emit_u32(c, 0xCD027057);  /* vsetivli zero, 4, e32, m1, ta, ma */
}
