/* RISC-V 64-bit raw (machine-code) syscall, trap, semihosting and ASan
 * emitters, split out of riscv64.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv64_internal.h"

/* OS syscall (Linux RISC-V ABI): number in a7, args 1-6 in a0-a5, result
 * in a0 (= VREG_0, no fix-up needed). ecall clobbers the caller-saved set
 * (t0-t6, a0-a7), so every allocatable clobbered register that may hold a
 * live value - t2 (x7), a1-a7 (x11-x17), t3-t4/t6 (x28,x29,x31); t0/t1
 * are scratch, t5 (x30) is the address scratch (Sprint 109), a0 is the
 * result - is saved before and restored after, the
 * same caller-saved-fix idiom the OP_CALL lowering uses for calls. */
void riscv_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    static const int linux_syscall_regs[7] = {17, 10, 11, 12, 13, 14, 15}; /* a7, a0-a5 */
    static const int clobbered_live_regs[] = {7, 11, 12, 13, 14, 15, 16, 17, 28, 29, 31};
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 7) ? arg_count : 7;
    /* Save the live values the kernel would clobber. */
    for (size_t r = 0; r < sizeof(clobbered_live_regs) / sizeof(clobbered_live_regs[0]); r++) {
        if (BE(c)->core.emit_push_reg) BE(c)->core.emit_push_reg(c, clobbered_live_regs[r]);
    }
    int src_regs[8] = {0};
    /* Pass 1: resolve every source (spill reloads into scratch_reg2), push
     * the ones that still need a move. */
    for (int a = 0; a < n; a++) {
        int temp = arg_temps[a];
        int src_reg;
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg2, BE(c)->fp_reg, -off);
            src_reg = BE(c)->scratch_reg2;
        } else {
            src_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        }
        src_regs[a] = src_reg;
        if (src_reg != linux_syscall_regs[a] && BE(c)->core.emit_push_reg) {
            BE(c)->core.emit_push_reg(c, src_reg);
        }
    }
    /* Pass 2: pop into the syscall registers (reverse order - LIFO). */
    for (int a = n - 1; a >= 0; a--) {
        if (src_regs[a] == linux_syscall_regs[a]) continue;
        if (BE(c)->core.emit_pop_reg) BE(c)->core.emit_pop_reg(c, linux_syscall_regs[a]);
    }
    riscv_emit_u32(c, 0x00000073); /* ecall */
    /* Restore the saved registers (reverse order - LIFO). */
    for (size_t r = sizeof(clobbered_live_regs) / sizeof(clobbered_live_regs[0]); r-- > 0; ) {
        if (BE(c)->core.emit_pop_reg) BE(c)->core.emit_pop_reg(c, clobbered_live_regs[r]);
    }
}

/* OS clone (SYS_clone = 220). Arguments: flags, child_sp, ptid, tls, ctid */
void riscv_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    static const int clone_regs[5] = {10, 11, 12, 13, 14}; /* a0-a4 */
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 5) ? arg_count : 5;
    int src_regs[8] = {0};
    for (int a = 0; a < n; a++) {
        int temp = arg_temps[a];
        int src_reg;
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg2, BE(c)->fp_reg, -off);
            src_reg = BE(c)->scratch_reg2;
        } else {
            src_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        }
        src_regs[a] = src_reg;
        if (src_reg != clone_regs[a] && BE(c)->core.emit_push_reg) {
            BE(c)->core.emit_push_reg(c, src_reg);
        }
    }
    for (int a = n - 1; a >= 0; a--) {
        if (src_regs[a] == clone_regs[a]) continue;
        if (BE(c)->core.emit_pop_reg) BE(c)->core.emit_pop_reg(c, clone_regs[a]);
    }
    /* li a7, 220 */
    riscv_emit_u32(c, 0x0dc00893);
    /* ecall */
    riscv_emit_u32(c, 0x00000073);
    /* bnez a0, +36 (jump past the 8 instructions below) */
    riscv_emit_u32(c, 0x02051263);
    /* Child path: */
    /* mv s0, zero */
    riscv_emit_u32(c, 0x00000413);
    if (BE(c)->isa == ISA_RISCV32) {
        /* lw a1, 0(sp) */
        riscv_emit_u32(c, 0x00012583);
        /* lw a0, 4(sp) */
        riscv_emit_u32(c, 0x00412503);
    } else {
        /* ld a1, 0(sp) */
        riscv_emit_u32(c, 0x00013583);
        /* ld a0, 8(sp) */
        riscv_emit_u32(c, 0x00813503);
    }
    /* addi sp, sp, 16 */
    riscv_emit_u32(c, 0x01010113);
    /* jalr a1 */
    riscv_emit_u32(c, 0x000580e7);
    /* li a7, 93 (SYS_exit) */
    riscv_emit_u32(c, 0x05d00893);
    /* ecall */
    riscv_emit_u32(c, 0x00000073);
    /* ebreak */
    riscv_emit_u32(c, 0x00100073);
}

/* mfence - memory fence */
void riscv64_emit_mfence(ZeroCCCompiler *c) {
    /* fence iorw, iorw */
    riscv_emit_u32(c, 0x0000000F);
}

/* __builtin_trap / __builtin_unreachable */
void riscv64_emit_trap(ZeroCCCompiler *c) {
    /* unimp (illegal instruction; verified against riscv64-linux-gnu-as =
     * 0xC0001073 -> SIGILL). The old 0x00002007 was a valid float-load
     * (flw x0,0(x0)) that SIGSEGV'd rather than trapping. */
    riscv_emit_u32(c, 0xC0001073);
}

/* Sprint 539: text twin of the atomic MC emitters (AMO / lr-sc). */
void riscv64_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr,
                             int val, int desired, int width, FILE *out) {
    static int seq = 0;
    int id = seq++;
    const char *w = (width == 8) ? "d" : "w";
    if (op == OP_MFENCE) { fprintf(out, "\tfence\trw, rw\n"); return; }
    if (op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL) {
        if (dst == addr) { fprintf(out, "\tmv\tt6, x%d\n", addr); addr = 31; }
        if (dst == desired) { fprintf(out, "\tmv\tt6, x%d\n", desired); desired = 31; }
        if (dst == val) { fprintf(out, "\tmv\tt6, x%d\n", val); val = 31; }
        fprintf(out, ".Lzc_at%d:\n\tlr.%s.aq\tx%d, (x%d)\n\tbne\tx%d, x%d, .Lzc_at%d_done\n"
                     "\tsc.%s.rl\tt5, x%d, (x%d)\n\tbnez\tt5, .Lzc_at%d\n.Lzc_at%d_done:\n",
                id, w, dst, addr, dst, val, id, w, desired, addr, id, id);
        if (op == OP_ATOMIC_CMPXCHG_BOOL)
            fprintf(out, "\txor\tx%d, x%d, x%d\n\tsltiu\tx%d, x%d, 1\n", dst, dst, val, dst, dst);
        return;
    }
    const char *mn = (op == OP_ATOMIC_XADD) ? "amoadd" : (op == OP_ATOMIC_OR) ? "amoor" :
                     (op == OP_ATOMIC_AND) ? "amoand" : (op == OP_ATOMIC_XOR) ? "amoxor" : "amoswap";
    fprintf(out, "\t%s.%s.aqrl\tx%d, x%d, (x%d)\n", mn, w, dst, val, addr);
    (void)c;
}

void riscv64_emit_trap_asm(ZeroCCCompiler *c, FILE *out) {
    (void)c;
    fprintf(out, "\tunimp\n");
}

void riscv_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg) {
    if (arg_reg == 10) {
        riscv_emit_u32(c, rv64_I(11, 10, 0, 0, 0x13)); /* addi a1, a0, 0 */
        if (op_reg != 10 && op_reg != -1) riscv_emit_u32(c, rv64_I(10, op_reg, 0, 0, 0x13));
    } else {
        if (op_reg != 10 && op_reg != -1) riscv_emit_u32(c, rv64_I(10, op_reg, 0, 0, 0x13));
        if (arg_reg != 11 && arg_reg != -1) riscv_emit_u32(c, rv64_I(11, arg_reg, 0, 0, 0x13));
    }
    riscv_emit_u32(c, 0x01f01013u); /* slli x0, x0, 31 */
    riscv_emit_u32(c, 0x00100073u); /* ebreak */
    riscv_emit_u32(c, 0x40705013u); /* srai x0, x0, 7 */
    if (dst != 10 && dst != -1) {
        riscv_emit_u32(c, rv64_I(dst, 10, 0, 0, 0x13));
    }
}

void riscv_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out) {
    const char *dst_name = (dst >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(dst) : "a0";
    const char *op_name = (op_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(op_reg) : "a0";
    const char *arg_name = (arg_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(arg_reg) : "a1";
    if (arg_reg == 10) {
        fprintf(out, "\tmv a1, a0\n");
        if (op_reg != 10 && op_reg != -1) fprintf(out, "\tmv a0, %s\n", op_name);
    } else {
        if (op_reg != 10 && op_reg != -1) fprintf(out, "\tmv a0, %s\n", op_name);
        if (arg_reg != 11 && arg_reg != -1) fprintf(out, "\tmv a1, %s\n", arg_name);
    }
    fprintf(out, "\t.balign 16\n\t.option push\n\t.option norvc\n\tslli x0, x0, 0x1f\n\tebreak\n\tsrai x0, x0, 0x7\n\t.option pop\n");
    if (dst != 10 && dst != -1) {
        fprintf(out, "\tmv %s, a0\n", dst_name);
    }
}

/* zero_san (Sprint 163): compare-based signed-overflow check + unimp.
 * `res` = raw result of the preceding add/sub/mul; `a`, `b` = the two
 * operands. Encodings verified against riscv64-linux-gnu-as (Sprint 163):
 *   slli=rv64_I(rd,rs,1,sh,0x13)  srai=rv64_I(rd,rs,5,0x400|sh,0x13)
 *   mulh=rv64_R(rd,rs1,rs2,1,1)  xor/and=rv64_R(rd,rs1,rs2,4/7,0)
 *   beq/bge=rv64_B(rs1,rs2,0/5,off)  unimp=0xC0001073
 * RV64 width 4 uses the sign-extension round-trip (result fits in 32 bits);
 * RV32 width 4 (int is the natural word) uses the operand overflow formula
 * (the round-trip is a no-op there). Width 8 (RV64) uses the operand formula
 * too. The branch skips the unimp (offset +8) or, with -fsanitize-trap
 * (Sprint 167), the 4-instruction report block + unimp (offset +24).
 * Follow-on (Sprint 166): div-by-zero / shift-count checks. They test `res`
 * (temp_dest = divisor/count; src1/src2 are TEMP_NONE) directly and must
 * run before the width<8 RV64 round-trip early-return (which is
 * ADD/SUB/MUL-only).
 * Scratch discipline (Sprint 168 - f64loop fix): the check temporaries live
 * in t3/t4 (28/29 - never allocated to temps by LRA; reserved for 128-bit
 * spill scratch in the regalloc pool), NEVER in `a`/`b`. The original
 * "dead, clobbered in place" design miscompiled whenever the optimizer kept
 * an operand live across the check: -O2 LICM hoists a loop-invariant addend
 * out of `s = s + C`, and the check's `xor b, b, res` then destroyed the
 * hoisted constant every iteration (f64loop returned 3440441 instead of
 * 123450 at -O2/-O3 on aarch64/riscv64, 61725 on riscv32). t3/t4 are also
 * guaranteed distinct from {res,a,b}: those can only be allocated regs or
 * scratch_reg1/2 (t0/t1) when a source/dest was spill-reloaded - which is
 * also why the shift-count bound is materialized in t4, not t0 (a spilled
 * count sits in t0). */
void riscv64_emit_san_report_block(ZeroCCCompiler *c, int res,
                                   int width, int op) {
    /* The value move comes first: `res` may be a0/a1, which the li's write.
     * mv a2, res = addi a2, res, 0; li a0, op = addi a0, zero, op. */
    riscv_emit_u32(c, rv64_I(RV_REG(12), RV_REG(res), 0, 0, 0x13));   /* mv a2, res */
    riscv_emit_u32(c, rv64_I(RV_REG(10), 0, 0, op, 0x13));            /* li a0, op */
    riscv_emit_u32(c, rv64_I(RV_REG(11), 0, 0, width, 0x13));         /* li a1, width */
    riscv64_emit_call(c, "__zerocsan_report");
}

void riscv64_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b,
                                  int width, int op) {
    bool is64 = (c->tgt.isa == ISA_RISCV64);
    int skip = c->opts.sanitize_report ? 24 : 8;  /* -fsanitize-trap block + unimp */
    /* Follow-on (Sprint 166): div-by-zero / shift-count checks.
     * The divisor/count temp is carried in temp_dest (`res`; src1 is
     * TEMP_NONE for these ops); the check precedes the div/shift, so `res`
     * still holds the value. Must run before the width<8 result
     * round-trip below. */
    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        /* bne res, zero, skip; unimp  (trap if divisor/ptr == 0) */
        riscv_emit_u32(c, rv64_B(RV_REG(res), 0, 1, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        /* blt zero, res, skip: res > 0 (bgt res, zero) */
        riscv_emit_u32(c, rv64_B(0, RV_REG(res), 4, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        /* li t4, 1; bgeu t4, res, skip: res <= 1 (bleu res, t4) */
        riscv_emit_u32(c, rv64_I(RV_REG(29), 0, 0, 1, 0x13));
        riscv_emit_u32(c, rv64_B(RV_REG(29), RV_REG(res), 7, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        /* li t4, W; bge res, zero, skip; unimp; blt res, t4, skip; unimp
         * (W = width*8 bits; t4 is the check scratch - never t0, which may
         * hold the spill-reloaded count).
         * Branch funct3: BEQ=0 BNE=1 BLT=4 BGE=5. */
        riscv_emit_u32(c, rv64_I(RV_REG(29), 0, 0, width * 8, 0x13));     /* li t4, W */
        riscv_emit_u32(c, rv64_B(RV_REG(res), 0, 5, skip));               /* bge res, zero: res >= 0 */
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);                                    /* unimp: res < 0 */
        riscv_emit_u32(c, rv64_B(RV_REG(res), RV_REG(29), 4, skip));       /* blt res, t4: res < W */
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);                                    /* unimp: res >= W */
        return;
    }
    if (width < 8 && is64) {
        /* RV64: sign-extension round-trip (result-only); t3 is the scratch. */
        riscv_emit_u32(c, rv64_I(RV_REG(28), RV_REG(res), 1, 32, 0x13));     /* slli t3, res, 32 */
        riscv_emit_u32(c, rv64_I(RV_REG(28), RV_REG(28), 5, 0x400 | 32, 0x13)); /* srai t3, t3, 32 */
        riscv_emit_u32(c, rv64_B(RV_REG(res), RV_REG(28), 0, skip));        /* beq res, t3: fits */
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);                                     /* unimp */
        return;
    }
    /* width 8 (RV64) or width 4 (RV32): operand-based overflow formula,
     * computed in t3/t4 so live operands are left intact. */
    int asr_sh = is64 ? 63 : 31;
    if (op == ZC_OVF_OP_MUL) {
        /* ovf = (mulh(a,b) != asr(res,sh)): t3 = high(a*b); t4 = signext(res). */
        riscv_emit_u32(c, rv64_R(RV_REG(28), RV_REG(a), RV_REG(b), 1, 1));            /* mulh t3, a, b */
        riscv_emit_u32(c, rv64_I(RV_REG(29), RV_REG(res), 5, 0x400 | asr_sh, 0x13));  /* srai t4, res, sh */
        riscv_emit_u32(c, rv64_B(RV_REG(28), RV_REG(29), 0, skip));                   /* beq t3, t4: equal */
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
        riscv_emit_u32(c, 0xC0001073u);                                              /* unimp */
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        /* ovf = signbit((a^res) & (a^b)); t3/t4 are the temporaries. */
        riscv_emit_u32(c, rv64_R(RV_REG(28), RV_REG(res), RV_REG(a), 4, 0));          /* xor t3, res, a */
        riscv_emit_u32(c, rv64_R(RV_REG(29), RV_REG(a), RV_REG(b), 4, 0));            /* xor t4, a, b */
    } else { /* ADD: ovf = signbit((a^res) & (b^res)) */
        riscv_emit_u32(c, rv64_R(RV_REG(28), RV_REG(a), RV_REG(res), 4, 0));          /* xor t3, a, res */
        riscv_emit_u32(c, rv64_R(RV_REG(29), RV_REG(b), RV_REG(res), 4, 0));          /* xor t4, b, res */
    }
    riscv_emit_u32(c, rv64_R(RV_REG(28), RV_REG(28), RV_REG(29), 7, 0));              /* and t3, t3, t4 */
    riscv_emit_u32(c, rv64_B(RV_REG(28), 0, 5, skip));                                /* bge t3, zero: no overflow */
    if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, res, width, op);
    riscv_emit_u32(c, 0xC0001073u);                                                  /* unimp */
}

void riscv64_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write) {
    /* 1. srli t3, phys, 3 */
    riscv_emit_u32(c, rv64_I(RV_REG(28), RV_REG(phys), 5, 3, 0x13));
    /* 2. auipc t4, 0; addi t4, t4, 0 with reloc __asan_shadow_offset */
    uint32_t auipc = (uint32_t)(((uint32_t)RV_REG(29) << 7) | 0x17u);
    uint32_t addi  = (uint32_t)(((uint32_t)RV_REG(29) << 15) | ((uint32_t)RV_REG(29) << 7) | 0x13u);
    riscv_emit_u32(c, auipc);
    riscv_emit_u32(c, addi);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
        r->is_call = false;
        r->is_abs_call = false;
        r->is_tls = false;
    }
    riscv_emit_u32(c, rv64_I(RV_REG(29), RV_REG(29), 3, 0, 0x03)); /* ld t4, 0(t4) */
    /* 3. add t3, t4, t3 */
    riscv_emit_u32(c, rv64_R(RV_REG(28), RV_REG(29), RV_REG(28), 0, 0));
    /* 4. lbu t4, 0(t3) */
    riscv_emit_u32(c, rv64_I(RV_REG(29), RV_REG(28), 4, 0, 0x03));
    /* 5. beqz t4, .ok (+44 bytes) */
    riscv_emit_u32(c, rv64_B(RV_REG(29), 0, 0, 44));
    /* 6. li t3, 7 */
    riscv_emit_u32(c, rv64_I(RV_REG(28), 0, 0, 7, 0x13));
    /* 7. bltu t3, t4, .fail (+16 bytes) */
    riscv_emit_u32(c, rv64_B(RV_REG(28), RV_REG(29), 6, 16));
    /* 8. andi t3, phys, 7 */
    riscv_emit_u32(c, rv64_I(RV_REG(28), RV_REG(phys), 7, 7, 0x13));
    /* 9. addi t3, t3, size */
    riscv_emit_u32(c, rv64_I(RV_REG(28), RV_REG(28), 0, size, 0x13));
    /* 10. bgeu t4, t3, .ok (+24 bytes) */
    riscv_emit_u32(c, rv64_B(RV_REG(29), RV_REG(28), 7, 24));
    /* .fail: */
    /* 11. mv a0, phys */
    riscv_emit_u32(c, rv64_I(RV_REG(10), RV_REG(phys), 0, 0, 0x13));
    /* 12. li a1, size */
    riscv_emit_u32(c, rv64_I(RV_REG(11), 0, 0, size, 0x13));
    /* 13. li a2, is_write */
    riscv_emit_u32(c, rv64_I(RV_REG(12), 0, 0, is_write, 0x13));
    /* 14. mv a3, t4 */
    riscv_emit_u32(c, rv64_I(RV_REG(13), RV_REG(29), 0, 0, 0x13));
    /* 15. call __asan_report_error */
    riscv64_emit_call(c, "__asan_report_error");
    /* .ok: */
}
