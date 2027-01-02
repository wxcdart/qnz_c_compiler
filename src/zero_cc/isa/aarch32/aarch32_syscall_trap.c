/* AArch32 raw (machine-code) syscall, trap, overflow, ASan, stack and
 * nested-function trampoline emitters, split out of aarch32.c */
#include <stdlib.h>
#include "zero_cc/isa/aarch32/aarch32_internal.h"

/* =========================================================================
 * Syscall / Clone (Linux ARM 32-bit syscall numbers)
 * ========================================================================= */
void aarch32_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    static const int syscall_regs[7] = {7, 0, 1, 2, 3, 4, 5};
    int n = (arg_count < 7) ? arg_count : 7;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;

    int save_regs[4];
    int n_save = 0;
    save_regs[n_save++] = 7;
    if (n >= 6) save_regs[n_save++] = 4;
    if (n >= 7) save_regs[n_save++] = 5;

    for (int r = 0; r < n_save; r++) {
        aarch32_emit_push_reg(c, save_regs[r]);
    }
    int32_t extra_sp = n_save * 4;

    /* Pass 1: resolve each source (spill reloads into scratch_reg1 = r12),
     * push the ones that need a move. */
    int src_regs[8] = {0};
    for (int a = 0; a < n; a++) {
        int temp = arg_temps[a];
        int src_reg;
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            aarch32_emit_load(c, 12 /* r12 */, zero_cc_frame_base_reg(c),
                              zero_cc_frame_disp_at(c, -off, extra_sp));
            src_reg = 12;
        } else {
            src_reg = regalloc_get_reg_for_temp(&c->regalloc, temp);
        }
        src_regs[a] = src_reg;
        if (src_reg != syscall_regs[a]) {
            aarch32_emit_push_reg(c, src_reg);
            extra_sp += 4;
        }
    }
    /* Pass 2: pop into the syscall registers (reverse order - LIFO). */
    for (int a = n - 1; a >= 0; a--) {
        if (src_regs[a] == syscall_regs[a]) continue;
        aarch32_emit_pop_reg(c, syscall_regs[a]);
        extra_sp -= 4;
    }

    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xEF000000u);  /* SVC #0 */

    /* Restore callee-saved registers (reverse order - LIFO). */
    for (int r = n_save - 1; r >= 0; r--) {
        aarch32_emit_pop_reg(c, save_regs[r]);
    }
}
/* OS clone (ARM SYS_clone = 120): flags, child_sp, ptid, tls, ctid in r0-r4.
 * The child starts on the new stack with fn at [sp] and arg at [sp, #4]
 * (zeroc_rt_clone layout), calls fn(arg) and exits. */
void aarch32_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    int n = (arg_count < 5) ? arg_count : 5;
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int32_t extra_sp = 8;
    aarch32_emit_push_reg(c, 7);
    aarch32_emit_push_reg(c, 4);
    int src_regs[5] = {0};
    for (int a = 0; a < n; a++) {
        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[a]);
        int src_reg;
        if (sp >= 0) {
            int32_t off = spill_base_offset + (sp + 1) * 8;
            aarch32_emit_load(c, 12, zero_cc_frame_base_reg(c),
                              zero_cc_frame_disp_at(c, -off, extra_sp));
            src_reg = 12;
        } else {
            src_reg = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[a]);
        }
        src_regs[a] = src_reg;
        if (src_reg != a) {
            aarch32_emit_push_reg(c, src_reg);
            extra_sp += 4;
        }
    }
    for (int a = n - 1; a >= 0; a--) {
        if (src_regs[a] != a) aarch32_emit_pop_reg(c, a);
    }
    if (c->tgt.is_thumb) {
        thumb_emit_u16(c, 0x2778);          /* movs r7, #120 */
        thumb_emit_u16(c, 0xDF00);          /* svc #0 */
        thumb_emit_u16(c, 0x2800);          /* cmp r0, #0 */
        thumb_emit_u16(c, 0xD108);          /* bne parent */
        thumb_emit_u32(c, 0xF04F, 0x0B00);  /* mov r11, #0 */
        thumb_emit_u16(c, 0x9900);          /* ldr r1, [sp] */
        thumb_emit_u16(c, 0x9801);          /* ldr r0, [sp, #4] */
        thumb_emit_u16(c, 0xB004);          /* add sp, #16 */
        thumb_emit_u16(c, 0x4788);          /* blx r1 */
        thumb_emit_u16(c, 0x2701);          /* movs r7, #1 */
        thumb_emit_u16(c, 0xDF00);          /* svc #0 */
        thumb_emit_u16(c, 0xDE00);          /* udf */
    } else {
        static const uint32_t seq[] = {
            0xE3A07078u, /* mov r7, #120 */
            0xEF000000u, /* svc #0 */
            0xE3500000u, /* cmp r0, #0 */
            0x1A000007u, /* bne parent */
            0xE3A0B000u, /* mov r11, #0 */
            0xE59D1000u, /* ldr r1, [sp] */
            0xE59D0004u, /* ldr r0, [sp, #4] */
            0xE28DD010u, /* add sp, sp, #16 */
            0xE12FFF31u, /* blx r1 */
            0xE3A07001u, /* mov r7, #1 (SYS_exit) */
            0xEF000000u, /* svc #0 */
            0xE7F000F0u, /* udf */
        };
        for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) arm32_emit_u32(c, seq[i]);
    }
    aarch32_emit_pop_reg(c, 4);
    aarch32_emit_pop_reg(c, 7);
}

void aarch32_emit_cmp_zero(ZeroCCCompiler *c, int src_reg) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_CMP) |
                   ARM_S_BIT | ARM_RN(src_reg) | 0);
}
void aarch32_emit_lnot(ZeroCCCompiler *c, int dst_reg, int src_reg) {
    aarch32_emit_cmp_zero(c, src_reg);
    arm32_emit_u32(c, ARM_COND(ARM_CC_EQ) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dst_reg) | 1);
    arm32_emit_u32(c, ARM_COND(ARM_CC_NE) | ARM_DP_I_IMM | ARM_OPCODE(ARM_OP_MOV) |
                   ARM_RD(dst_reg) | 0);
}

/* =========================================================================
 * Atomic operations (Sprint 539): ldrex/strex retry loops with DMB ISH
 * barriers (seq-cst). Widths 1/2/4; 64-bit atomics on aarch32 keep the
 * plain load/compute/store lowering (no ldrexd pair allocation).
 * Scratch: r0-r3, r9 and r12, all pushed around the loop.
 * ========================================================================= */
static void aarch32_emit_dmb(ZeroCCCompiler *c) {
    if (c->tgt.is_thumb) thumb_emit_u32(c, 0xF3BF, 0x8F5B);
    else arm32_emit_u32(c, 0xF57FF05Fu);
}
static void aarch32_emit_ldrex(ZeroCCCompiler *c, int dst, int addr, int width) {
    if (c->tgt.is_thumb) {
        if (width == 4) thumb_emit_u32(c, (uint16_t)(0xE850 | addr), (uint16_t)((dst << 12) | 0x0F00));
        else if (width == 2) thumb_emit_u32(c, (uint16_t)(0xE8D0 | addr), (uint16_t)((dst << 12) | 0x0F5F));
        else thumb_emit_u32(c, (uint16_t)(0xE8D0 | addr), (uint16_t)((dst << 12) | 0x0F4F));
    } else {
        uint32_t base = (width == 4) ? 0xE1900F9Fu : (width == 2) ? 0xE1F00F9Fu : 0xE1D00F9Fu;
        arm32_emit_u32(c, base | ((uint32_t)addr << 16) | ((uint32_t)dst << 12));
    }
}
static void aarch32_emit_strex(ZeroCCCompiler *c, int status, int src, int addr, int width) {
    if (c->tgt.is_thumb) {
        if (width == 4) thumb_emit_u32(c, (uint16_t)(0xE840 | addr), (uint16_t)((src << 12) | (status << 8)));
        else if (width == 2) thumb_emit_u32(c, (uint16_t)(0xE8C0 | addr), (uint16_t)((src << 12) | 0x0F50 | status));
        else thumb_emit_u32(c, (uint16_t)(0xE8C0 | addr), (uint16_t)((src << 12) | 0x0F40 | status));
    } else {
        uint32_t base = (width == 4) ? 0xE1800F90u : (width == 2) ? 0xE1E00F90u : 0xE1C00F90u;
        arm32_emit_u32(c, base | ((uint32_t)addr << 16) | ((uint32_t)status << 12) | (uint32_t)src);
    }
}
/* bne over/back `insns` 4-byte instructions from this branch. */
static void aarch32_emit_bne_skip(ZeroCCCompiler *c, int insns) {
    if (c->tgt.is_thumb) {
        /* bne.n: target = pc + 4 + imm8*2; skip insns*4 bytes past pc+4 */
        thumb_emit_u16(c, (uint16_t)(0xD100 | ((insns * 2) & 0xFF)));
    } else {
        /* bne: target = pc + 8 + imm24*4 */
        int32_t imm = insns - 1;
        arm32_emit_u32(c, ARM_COND(ARM_CC_NE) | 0x0A000000u | ((uint32_t)imm & 0xFFFFFFu));
    }
}
static void aarch32_emit_dp_reg(ZeroCCCompiler *c, int opcode, int dst, int rn, int rm) {
    if (c->tgt.is_thumb) {
        /* Thumb-2 data processing (register): hw1 1110 1011 op4 S Rn,
         * hw2 imm3 Rd imm2 type Rm; op4: AND=0000 ORR=0010 ADD=1000
         * EOR=0100 SUB=1101. */
        static const int t2op[16] = {0};
        int op4 = (opcode == ARM_OP_ADD) ? 8 : (opcode == ARM_OP_SUB) ? 13 :
                  (opcode == ARM_OP_AND) ? 0 : (opcode == ARM_OP_ORR) ? 2 : 4;
        (void)t2op;
        thumb_emit_u32(c, (uint16_t)(0xEA00 | (op4 << 5) | rn),
                       (uint16_t)((dst << 8) | rm));
    } else {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | ARM_OPCODE(opcode) |
                       ARM_RN(rn) | ARM_RD(dst) | ARM_RM(rm));
    }
}
/* Working set: r9/r12 are allocatable temps on aarch32, so the loops
 * push a private register set (r0-r3, r9, r12) and copy operands in:
 * r0=addr, r1=val/expected, r2=desired, r3=old, r9=compute, r12=status.
 * Result (old value) returns in r3, moved to dst after the pops. */
static void aarch32_atomic_push_work(ZeroCCCompiler *c) {
    aarch32_emit_push_reg(c, 0); aarch32_emit_push_reg(c, 1);
    aarch32_emit_push_reg(c, 2); aarch32_emit_push_reg(c, 3);
    aarch32_emit_push_reg(c, 9); aarch32_emit_push_reg(c, 12);
}
/* Sprint 1392: every operand is copied in ascending order and reloaded
 * from its pushed slot when an earlier copy overwrote it; the result goes
 * straight to dst (or its slot) so r12 keeps the caller's value. */
static int aarch32_atomic_work_offset(int reg) {
    if (reg >= 0 && reg <= 3) return 20 - 4 * reg;
    if (reg == 9) return 4;
    return reg == 12 ? 0 : -1;
}

static void aarch32_atomic_cas_input(ZeroCCCompiler *c, int dst, int src) {
    if (src < dst) aarch32_emit_load(c, dst, 13, aarch32_atomic_work_offset(src));
    else if (src != dst) aarch32_emit_dp_reg(c, ARM_OP_ORR, dst, src, src);
}

static void aarch32_atomic_result(ZeroCCCompiler *c, int dst, bool as_bool) {
    if (as_bool) {
        aarch32_emit_dp_reg(c, ARM_OP_EOR, 3, 3, 1);
        if (c->tgt.is_thumb) {
            thumb_emit_u32(c, 0xF1B3, 0x0F00);
            thumb_emit_u16(c, 0xBF0C); /* ite eq */
            thumb_emit_u32(c, 0xF04F, 0x0301);
            thumb_emit_u32(c, 0xF04F, 0x0300);
        } else {
            aarch32_emit_lnot(c, 3, 3);
        }
    }
    int offset = aarch32_atomic_work_offset(dst);
    if (offset >= 0) aarch32_emit_store(c, 3, 13, offset);
    else aarch32_emit_dp_reg(c, ARM_OP_ORR, dst, 3, 3);
    aarch32_emit_pop_reg(c, 12); aarch32_emit_pop_reg(c, 9);
    aarch32_emit_pop_reg(c, 3); aarch32_emit_pop_reg(c, 2);
    aarch32_emit_pop_reg(c, 1); aarch32_emit_pop_reg(c, 0);
}

static void aarch32_emit_atomic_fetch(ZeroCCCompiler *c, int dst, int addr, int val, int width, int opcode) {
    aarch32_atomic_push_work(c);
    aarch32_atomic_cas_input(c, 0, addr);
    aarch32_atomic_cas_input(c, 1, val);
    aarch32_emit_dmb(c);
    aarch32_emit_ldrex(c, 3, 0, width);
    aarch32_emit_dp_reg(c, opcode, 9, 3, 1);
    aarch32_emit_strex(c, 12, 9, 0, width);
    if (c->tgt.is_thumb) thumb_emit_u32(c, 0xF1BC, 0x0F00);
    else aarch32_emit_cmp_zero(c, 12);
    aarch32_emit_bne_skip(c, -5);
    aarch32_emit_dmb(c);
    aarch32_atomic_result(c, dst, false);
}
void aarch32_emit_atomic_xadd(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    aarch32_emit_atomic_fetch(c, dst, addr, val, width, ARM_OP_ADD);
}
void aarch32_emit_atomic_or(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    aarch32_emit_atomic_fetch(c, dst, addr, val, width, ARM_OP_ORR);
}
void aarch32_emit_atomic_and(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    aarch32_emit_atomic_fetch(c, dst, addr, val, width, ARM_OP_AND);
}
void aarch32_emit_atomic_xor(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    aarch32_emit_atomic_fetch(c, dst, addr, val, width, ARM_OP_EOR);
}
void aarch32_emit_atomic_xchg(ZeroCCCompiler *c, int dst, int addr, int val, int width) {
    aarch32_atomic_push_work(c);
    aarch32_atomic_cas_input(c, 0, addr);
    aarch32_atomic_cas_input(c, 1, val);
    aarch32_emit_dmb(c);
    aarch32_emit_ldrex(c, 3, 0, width);
    aarch32_emit_strex(c, 12, 1, 0, width);
    if (c->tgt.is_thumb) thumb_emit_u32(c, 0xF1BC, 0x0F00);
    else aarch32_emit_cmp_zero(c, 12);
    aarch32_emit_bne_skip(c, -4);
    aarch32_emit_dmb(c);
    aarch32_atomic_result(c, dst, false);
}
static void aarch32_emit_atomic_cas(ZeroCCCompiler *c, int dst, int addr,
                                    int expected, int desired, int width, bool as_bool) {
    aarch32_atomic_push_work(c);
    aarch32_atomic_cas_input(c, 0, addr);
    aarch32_atomic_cas_input(c, 1, expected);
    aarch32_atomic_cas_input(c, 2, desired);
    aarch32_emit_dmb(c);
    aarch32_emit_ldrex(c, 3, 0, width);
    aarch32_emit_cmp(c, 3, 1);
    aarch32_emit_bne_skip(c, 3);
    aarch32_emit_strex(c, 12, 2, 0, width);
    if (c->tgt.is_thumb) thumb_emit_u32(c, 0xF1BC, 0x0F00);
    else aarch32_emit_cmp_zero(c, 12);
    aarch32_emit_bne_skip(c, -6);
    aarch32_emit_dmb(c);
    aarch32_atomic_result(c, dst, as_bool);
}

void aarch32_emit_atomic_cmpxchg(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    aarch32_emit_atomic_cas(c, dst, addr, expected, desired, width, false);
}
void aarch32_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, int dst, int addr, int expected, int desired, int width) {
    aarch32_emit_atomic_cas(c, dst, addr, expected, desired, width, true);
}
void aarch32_emit_mfence(ZeroCCCompiler *c) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xF57FF05Fu);  /* DMB ISH */
}

/* =========================================================================
 * Trap / Overflow checks (zero_san)
 * ========================================================================= */
void aarch32_emit_trap(ZeroCCCompiler *c) {
    arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0xE7F000F0u);  /* UDF #0 */
}
/* Sprint 539: text twin of the atomic MC emitters. Same pushed working
 * set as the MC path (r0=addr, r1=val/expected, r2=desired, r3=old,
 * r9=compute, r12=status); result returns in r3. */
void aarch32_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr,
                             int val, int desired, int width, FILE *out) {
    static int seq = 0;
    int id = seq++;
    const char *sz = (width == 1) ? "b" : (width == 2) ? "h" : "";
    if (op == OP_MFENCE) { fprintf(out, "\tdmb\tish\n"); return; }
    fprintf(out, "\tpush\t{r0}\n\tpush\t{r1}\n\tpush\t{r2}\n\tpush\t{r3}\n\tpush\t{r9}\n\tpush\t{r12}\n");
    bool is_cas = op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL;
    const int src[] = {addr, val, desired};
    for (int i = 0; i < (is_cas ? 3 : 2); i++) {
        if (src[i] < i) fprintf(out, "\tldr\tr%d, [sp, #%d]\n", i, aarch32_atomic_work_offset(src[i]));
        else if (src[i] != i) fprintf(out, "\tmov\tr%d, r%d\n", i, src[i]);
    }
    fprintf(out, "\tdmb\tish\n.Lzc_at%d:\n\tldrex%s\tr3, [r0]\n", id, sz);
    if (op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL) {
        fprintf(out, "\tcmp\tr3, r1\n\tbne\t.Lzc_at%d_done\n\tstrex%s\tr12, r2, [r0]\n", id, sz);
    } else if (op == OP_ATOMIC_XCHG) {
        fprintf(out, "\tstrex%s\tr12, r1, [r0]\n", sz);
    } else {
        const char *mn = (op == OP_ATOMIC_XADD) ? "add" : (op == OP_ATOMIC_OR) ? "orr" :
                         (op == OP_ATOMIC_AND) ? "and" : "eor";
        fprintf(out, "\t%s\tr9, r3, r1\n\tstrex%s\tr12, r9, [r0]\n", mn, sz);
    }
    fprintf(out, "\tcmp\tr12, #0\n\tbne\t.Lzc_at%d\n", id);
    if (op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL)
        fprintf(out, ".Lzc_at%d_done:\n", id);
    fprintf(out, "\tdmb\tish\n");
    if (op == OP_ATOMIC_CMPXCHG_BOOL) {
        fprintf(out, "\teor\tr3, r3, r1\n\tcmp\tr3, #0\n");
        if (c->tgt.is_thumb) fprintf(out, "\tite\teq\n");
        fprintf(out, "\tmoveq\tr3, #1\n\tmovne\tr3, #0\n");
    }
    int offset = aarch32_atomic_work_offset(dst);
    if (offset >= 0) fprintf(out, "\tstr\tr3, [sp, #%d]\n", offset);
    else fprintf(out, "\tmov\tr%d, r3\n", dst);
    fprintf(out, "\tpop\t{r12}\n\tpop\t{r9}\n\tpop\t{r3}\n\tpop\t{r2}\n\tpop\t{r1}\n\tpop\t{r0}\n");
}

void aarch32_emit_trap_asm(ZeroCCCompiler *c, FILE *out) {
    (void)c;
    fprintf(out, "\tudf #0\n");
}

void aarch32_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg) {
    if (arg_reg == 0) {
        aarch32_emit_mov_reg(c, 1, 0);
        if (op_reg != 0 && op_reg != -1) aarch32_emit_mov_reg(c, 0, op_reg);
    } else {
        if (op_reg != 0 && op_reg != -1) aarch32_emit_mov_reg(c, 0, op_reg);
        if (arg_reg != 1 && arg_reg != -1) aarch32_emit_mov_reg(c, 1, arg_reg);
    }
    if (c->tgt.is_thumb || c->tgt.is_v6m) {
        thumb_emit_u16(c, 0xBEABu); /* bkpt 0xab */
    } else {
        arm32_emit_u32(c, ARM_COND(ARM_CC_AL) | 0x0F123456u); /* svc 0x123456 */
    }
    if (dst != 0 && dst != -1) {
        aarch32_emit_mov_reg(c, dst, 0);
    }
}

void aarch32_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out) {
    const char *dst_name = (dst >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(dst) : "r0";
    const char *op_name = (op_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(op_reg) : "r0";
    const char *arg_name = (arg_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(arg_reg) : "r1";
    if (arg_reg == 0) {
        fprintf(out, "\tmov r1, r0\n");
        if (op_reg != 0 && op_reg != -1) fprintf(out, "\tmov r0, %s\n", op_name);
    } else {
        if (op_reg != 0 && op_reg != -1) fprintf(out, "\tmov r0, %s\n", op_name);
        if (arg_reg != 1 && arg_reg != -1) fprintf(out, "\tmov r1, %s\n", arg_name);
    }
    if (c->tgt.is_thumb) {
        fprintf(out, "\tbkpt #0xab\n");
    } else {
        fprintf(out, "\tsvc #0x123456\n");
    }
    if (dst != 0 && dst != -1) {
        fprintf(out, "\tmov %s, r0\n", dst_name);
    }
}

void aarch32_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b, int width, int op) {
    int t = BE(c)->scratch_reg1;
    if (op == ZC_OVF_OP_ADD || op == ZC_OVF_OP_SUB) {
        aarch32_emit_xor(c, t, res, a);
        int t2 = BE(c)->scratch_reg2;
        aarch32_emit_xor(c, t2, res, b);
        aarch32_emit_and(c, t, t, t2);
        if (width == 4) {
            aarch32_emit_cmp_zero(c, t);
            size_t br = c->out.text_section.length;
            arm32_emit_u32(c, ARM_COND(ARM_CC_GE) | 0x0A000000u);
            aarch32_emit_trap(c);
            aarch32_patch_jmp(c, br, c->out.text_section.length);
        }
    }
    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        aarch32_emit_cmp_zero(c, res);
        size_t br = c->out.text_section.length;
        arm32_emit_u32(c, ARM_COND(ARM_CC_NE) | 0x0A000000u);
        aarch32_emit_trap(c);
        aarch32_patch_jmp(c, br, c->out.text_section.length);
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        aarch32_emit_cmp_zero(c, res);
        size_t br = c->out.text_section.length;
        arm32_emit_u32(c, ARM_COND(ARM_CC_GT) | 0x0A000000u);
        aarch32_emit_trap(c);
        aarch32_patch_jmp(c, br, c->out.text_section.length);
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        int t = BE(c)->scratch_reg1;
        aarch32_emit_mov_imm(c, t, 1);
        aarch32_emit_cmp(c, res, t);
        size_t br = c->out.text_section.length;
        arm32_emit_u32(c, ARM_COND(ARM_CC_LS) | 0x0A000000u);
        aarch32_emit_trap(c);
        aarch32_patch_jmp(c, br, c->out.text_section.length);
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        int t = BE(c)->scratch_reg1;
        aarch32_emit_mov_imm(c, t, width * 8);
        aarch32_emit_cmp(c, res, t);  /* count >= width*8 */
        size_t br1 = c->out.text_section.length;
        arm32_emit_u32(c, ARM_COND(ARM_CC_CC) | 0x0A000000u);
        aarch32_emit_trap(c);
        aarch32_patch_jmp(c, br1, c->out.text_section.length);
    }
}
void aarch32_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b, int width, int op, FILE *out) {
    uint32_t check_id = c->asm_st.san_check_seq++;
    if (op == ZC_OVF_OP_ADD || op == ZC_OVF_OP_SUB) {
        fprintf(out, "\teor\tr12, %s, %s\n", aarch32_get_hw_reg_name(res), aarch32_get_hw_reg_name(a));
        fprintf(out, "\teor\tr9, %s, %s\n", aarch32_get_hw_reg_name(res), aarch32_get_hw_reg_name(b));
        fprintf(out, "\tand\tr12, r12, r9\n");
        if (width == 4) {
            fprintf(out, "\tcmp\tr12, #0\n");
            fprintf(out, "\tbge\t.Lovf_ok_%u\n", check_id);
            fprintf(out, "\tudf\t#0\n");
            fprintf(out, ".Lovf_ok_%u:\n", check_id);
        }
    } else if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
               op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        fprintf(out, "\tcmp\t%s, #0\n", aarch32_get_hw_reg_name(res));
        fprintf(out, "\tbne\t.Lovf_ok_%u\n", check_id);
        fprintf(out, "\tudf\t#0\n");
        fprintf(out, ".Lovf_ok_%u:\n", check_id);
    } else if (op == ZC_OVF_OP_VLA_BOUND) {
        fprintf(out, "\tcmp\t%s, #0\n", aarch32_get_hw_reg_name(res));
        fprintf(out, "\tbgt\t.Lovf_ok_%u\n", check_id);
        fprintf(out, "\tudf\t#0\n");
        fprintf(out, ".Lovf_ok_%u:\n", check_id);
    } else if (op == ZC_OVF_OP_BOOL_ENUM) {
        fprintf(out, "\tcmp\t%s, #1\n", aarch32_get_hw_reg_name(res));
        fprintf(out, "\tbls\t.Lovf_ok_%u\n", check_id);
        fprintf(out, "\tudf\t#0\n");
        fprintf(out, ".Lovf_ok_%u:\n", check_id);
    } else if (op == ZC_OVF_OP_SHIFT_COUNT) {
        fprintf(out, "\tcmp\t%s, #%d\n", aarch32_get_hw_reg_name(res), width * 8);
        fprintf(out, "\tblo\t.Lovf_ok_%u\n", check_id);
        fprintf(out, "\tudf\t#0\n");
        fprintf(out, ".Lovf_ok_%u:\n", check_id);
    }
}

void aarch32_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write) {
    /* 1. lsr r12, phys, #3 (mov r12, phys, lsr #3) */
    arm32_emit_u32(c, 0xE1A0C1A0u | (uint32_t)(phys & 0xF));
    /* 2. movw r9, #0; movt r9, #0; reloc __asan_shadow_offset */
    arm32_emit_u32(c, 0xE3009000u);
    arm32_emit_u32(c, 0xE3409000u);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
        r->is_call = false;
        r->is_abs_call = false;
        r->is_tls = false;
    }
    /* 3. ldr r9, [r9] */
    arm32_emit_u32(c, 0xE5999000u);
    /* 4. ldrb r9, [r9, r12] */
    arm32_emit_u32(c, 0xE7D9900Cu);
    /* 5. cmp r9, #0 */
    arm32_emit_u32(c, 0xE3590000u);
    /* beq .ok */
    size_t br_ok1 = c->out.text_section.length;
    arm32_emit_u32(c, ARM_COND(ARM_CC_EQ) | 0x0A000000u);
    /* 6. cmp r9, #7 */
    arm32_emit_u32(c, 0xE3590007u);
    /* bhi .fail */
    size_t br_fail = c->out.text_section.length;
    arm32_emit_u32(c, ARM_COND(ARM_CC_HI) | 0x0A000000u);
    /* 7. and r12, phys, #7 */
    arm32_emit_u32(c, 0xE200C007u | ((uint32_t)(phys & 0xF) << 16));
    /* 8. add r12, r12, #size */
    arm32_emit_u32(c, 0xE28CC000u | (uint32_t)(size & 0xFF));
    /* 9. cmp r12, r9 */
    arm32_emit_u32(c, 0xE15C0009u);
    /* bls .ok */
    size_t br_ok2 = c->out.text_section.length;
    arm32_emit_u32(c, ARM_COND(ARM_CC_LS) | 0x0A000000u);
    /* .fail: */
    aarch32_patch_jmp(c, br_fail, c->out.text_section.length);
    /* mov r0, phys */
    arm32_emit_u32(c, 0xE1A00000u | (uint32_t)(phys & 0xF));
    /* mov r1, #size */
    arm32_emit_u32(c, 0xE3A01000u | (uint32_t)(size & 0xFF));
    /* mov r2, #is_write */
    arm32_emit_u32(c, 0xE3A02000u | (uint32_t)(is_write & 0xFF));
    /* mov r3, r9 */
    arm32_emit_u32(c, 0xE1A03009u);
    /* bl __asan_report_error */
    aarch32_emit_call(c, "__asan_report_error");
    /* udf #0 */
    arm32_emit_u32(c, 0xE7F001F0u);
    /* .ok: */
    aarch32_patch_jmp(c, br_ok1, c->out.text_section.length);
    aarch32_patch_jmp(c, br_ok2, c->out.text_section.length);
}

void aarch32_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out) {
    const char *reg = aarch32_get_hw_reg_name(phys);
    uint32_t check_id = c->asm_st.san_check_seq++;
    fprintf(out, "\t@ AddressSanitizer memory access check\n");
    fprintf(out, "\tlsr\tr12, %s, #3\n", reg);
    fprintf(out, "\tmovw\tr9, #:lower16:__asan_shadow_offset\n");
    fprintf(out, "\tmovt\tr9, #:upper16:__asan_shadow_offset\n");
    fprintf(out, "\tldr\tr9, [r9]\n");
    fprintf(out, "\tldrb\tr9, [r9, r12]\n");
    fprintf(out, "\tcmp\tr9, #0\n");
    fprintf(out, "\tbeq\t.Lasan_ok_%u\n", check_id);
    fprintf(out, "\tcmp\tr9, #7\n");
    fprintf(out, "\tbhi\t.Lasan_fail_%u\n", check_id);
    fprintf(out, "\tand\tr12, %s, #7\n", reg);
    fprintf(out, "\tadd\tr12, r12, #%d\n", size);
    fprintf(out, "\tcmp\tr12, r9\n");
    fprintf(out, "\tbls\t.Lasan_ok_%u\n", check_id);
    fprintf(out, ".Lasan_fail_%u:\n", check_id);
    fprintf(out, "\tmov\tr0, %s\n", reg);
    fprintf(out, "\tmov\tr1, #%d\n", size);
    fprintf(out, "\tmov\tr2, #%d\n", is_write);
    fprintf(out, "\tmov\tr3, r9\n");
    fprintf(out, "\tbl\t__asan_report_error\n");
    fprintf(out, ".Lasan_ok_%u:\n", check_id);
}

void aarch32_emit_push_reg(ZeroCCCompiler *c, int reg) {
    if (c->tgt.is_thumb) {
        if (reg < 8) {
            thumb_emit_u16(c, (uint16_t)(0xB400 | (1 << reg)));
        } else {
            thumb_emit_u32(c, 0xE92D, (uint16_t)(1 << reg));
        }
        return;
    }
    arm32_emit_u32(c, 0xE52D0004u | ((uint32_t)(reg & 0xF) << 12));
}

void aarch32_emit_pop_reg(ZeroCCCompiler *c, int reg) {
    if (c->tgt.is_thumb) {
        if (reg < 8) {
            thumb_emit_u16(c, (uint16_t)(0xBC00 | (1 << reg)));
        } else {
            thumb_emit_u32(c, 0xE8BD, (uint16_t)(1 << reg));
        }
        return;
    }
    arm32_emit_u32(c, 0xE49D0004u | ((uint32_t)(reg & 0xF) << 12));
}

void aarch32_emit_add_imm(ZeroCCCompiler *c, int dst, int16_t offset) {
    aarch32_emit_lea(c, dst, dst, offset);
}

void aarch32_emit_sub_imm(ZeroCCCompiler *c, int dst, int16_t offset) {
    aarch32_emit_lea(c, dst, dst, -(int32_t)offset);
}

void aarch32_emit_inc(ZeroCCCompiler *c, int dst) {
    aarch32_emit_lea(c, dst, dst, 1);
}

void aarch32_emit_dec(ZeroCCCompiler *c, int dst) {
    aarch32_emit_lea(c, dst, dst, -1);
}


/* Unconditional B/BL to an already emitted text offset. Thumb code is only
 * halfword aligned, so the distance cannot go through an A32 word offset. */
static void aarch32_emit_branch_to(ZeroCCCompiler *c, size_t target, bool link) {
    int64_t pos = (int64_t)me_get_offset(c);
    if (c->tgt.is_v6m) {
        (void)link; /* both are BL: LR is saved in every ARMv6-M function */
        aarch32_v6m_slot(c, 14, (int64_t)target - pos);
        return;
    }
    if (!c->tgt.is_thumb) {
        uint32_t imm24 = (uint32_t)(((int64_t)target - (pos + 8)) >> 2) & 0x00FFFFFFu;
        arm32_emit_u32(c, (link ? 0xEB000000u : 0xEA000000u) | imm24);
        return;
    }
    int32_t off = (int32_t)((int64_t)target - (pos + 4));
    uint32_t s = (off >> 24) & 1u, i1 = (off >> 23) & 1u, i2 = (off >> 22) & 1u;
    uint32_t j1 = (i1 ^ s) ^ 1u, j2 = (i2 ^ s) ^ 1u;
    thumb_emit_u32(c, (uint16_t)(0xF000u | (s << 10) | (((uint32_t)off >> 12) & 0x3FFu)),
                   (uint16_t)((link ? 0xD000u : 0x9000u) | (j1 << 13) | (j2 << 11) |
                              (((uint32_t)off >> 1) & 0x7FFu)));
}

/* =====================================================================
 * Trampoline stub for a capturing nested function on AArch32 (ARMv7-A)
 *
 * Calling convention:
 *   GPR units: r0..r3 (4 registers)
 *   FP units: d0..d7 (8 registers)
 *   Overflow units: shared stack stream [entry_sp + 4*s]
 *
 * Frame layout (r11 = entry_sp - 8, after `push {r11, lr}; mov r11, sp`):
 *   [r11 + 4]           saved lr
 *   [r11 + 0]           saved r11
 *   [r11 + 8 + 4*s]     entry stack unit s (the caller's stack args)
 *   [r11 - 4 - 4*g]     entry GPR arg saves (r0..r3)
 *   [r11 - 24 - 8*f]    entry FP arg saves (d0..d7, 8-byte aligned)
 *   [r11 - 88 - 4*s]    entry stack unit saves
 *
 * Scratch registers:
 *   r12 (IP): scratch temp
 *   r14 (LR): saved in frame, free to use as ctx base pointer
 * ===================================================================== */

void zero_cc_aarch32_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf) {
    if (nf->has_variadic_chain) {
        size_t patch;
        if (c->opts.pic_mode) {
            patch = zc_arm_emit_pic_pool_reg(c, 12, false, c->tgt.is_thumb ? -8 : -12);
        } else {
            arm32_emit_u32(c, 0xE300C000u); /* movw ip, #0 */
            arm32_emit_u32(c, 0xE340C000u); /* movt ip, #0 */
            patch = me_get_offset(c) - 4;
        }
        if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            r->text_patch_offset = patch;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", nf->tramp_ctx_name);
            r->is_call = false;
            r->addr_mat_kind = c->opts.pic_mode ? 1 : 0; /* RIP_REL */
        } else zero_cc_reloc_overflow_note(c);
        aarch32_emit_branch_to(c, nf->text_offset, false); /* b */
        return;
    }
    if (c->tgt.isa != ISA_AARCH32) return;
    size_t C = nf->nested_captured_count;
    size_t U = nf->param_count - C;
    int entry_gpr_off = 4;
    int entry_fp_off = 24;
    int entry_st_off = 88;
    /* Sprint 750: VFP-group signatures re-marshal at word level. */
    bool has_sret = zc_tramp_ilp32_sret(c, nf);
    ZeroCCTrampPlan32 group_plan;
    bool group = zero_cc_tramp_a32_group_build(nf, has_sret, entry_gpr_off,
                                               entry_fp_off, entry_st_off, &group_plan);
    ZeroCCTrampUnit u[ZERO_CC_TRAMP_MAX_UNITS];
    int n = 0, copy_words = 0, entry_stack_n = 0, fin_stack_n = 0;
    memset(u, 0, sizeof(u));
    if (group) {
        memcpy(u, group_plan.u, sizeof(u));
        n = group_plan.n;
        entry_stack_n = group_plan.entry_stack_n;
        fin_stack_n = group_plan.fin_stack_n;
        goto tramp_frame;
    }

    /* ---- pass 1: entry geometry of USER call's units ---- */
    bool ue_isfp[ZERO_CC_TRAMP_MAX_UNITS];
    int  ue_reg[ZERO_CC_TRAMP_MAX_UNITS];
    int  ue_stk[ZERO_CC_TRAMP_MAX_UNITS];
    int ue_n = 0, e_gpr = has_sret, e_fp = 0, e_shared = 0;
    for (size_t ui = 0; ui < U && ue_n < ZERO_CC_TRAMP_MAX_UNITS; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        for (int w = 0; w < slots; w++) {
            int sidx = isfp ? e_fp : e_gpr;
            ue_isfp[ue_n] = isfp;
            if (isfp) {
                if (sidx < 8) { ue_reg[ue_n] = sidx; ue_stk[ue_n] = -1; }
                else          { ue_reg[ue_n] = -1;  ue_stk[ue_n] = e_shared++; }
                e_fp++;
            } else {
                if (sidx < 4) { ue_reg[ue_n] = sidx; ue_stk[ue_n] = -1; }
                else          { ue_reg[ue_n] = -1;  ue_stk[ue_n] = e_shared++; }
                e_gpr++;
            }
            ue_n++;
        }
    }
    entry_stack_n = e_shared;

    /* ---- pass 2: final unit list (captures first, then user params) ---- */
    int gpr_run = has_sret, fp_run = 0, decl_stack_run = 0;
    if (has_sret)
        u[n++] = (ZeroCCTrampUnit){.fin_slot = 0, .fin_stack = -1,
                                 .src = 1, .src_off = entry_gpr_off};

    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = false;
            u[n].fin_slot = gpr_run < 4 ? gpr_run++ : -1;
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            u[n].src = 0;
            u[n].src_off = (int)(32 * ci);
            n++;
            continue;
        }
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > 8;
        int words = (int)((t->size + 3) / 4);
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 4 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (big_struct) {
                if (w == 0) {
                    u[n].src = 5;
                    u[n].src_off = 88 + 4 * entry_stack_n + 32 * (int)ci;
                    copy_words += words;
                }
            } else {
                u[n].src = 0;
                u[n].src_off = (int)(32 * ci) + 4 * w;
            }
            n++;
        }
    }
    for (int pi = 0; pi < nf->goto_pair_count; pi++) {
        for (int w = 0; w < 2; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = false;
            u[n].fin_slot = gpr_run < 4 ? gpr_run++ : -1;
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            u[n].src = 0;
            u[n].src_off = (int)(32 * C + 16 * pi) + 4 * w;
            n++;
        }
    }
    int j = 0;
    for (size_t ui = 0; ui < U; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 4 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (ue_isfp[j]) {
                if (ue_reg[j] >= 0) {
                    u[n].src = 2;
                    u[n].src_off = entry_fp_off + 8 * ue_reg[j];
                } else {
                    u[n].src = 3;
                    u[n].src_off = entry_st_off + 4 * ue_stk[j];
                }
            } else if (ue_reg[j] >= 0) {
                u[n].src = 1;
                u[n].src_off = entry_gpr_off + 4 * ue_reg[j];
            } else {
                u[n].src = 3;
                u[n].src_off = entry_st_off + 4 * ue_stk[j];
            }
            n++;
            j++;
        }
    }
    fin_stack_n = decl_stack_run;

tramp_frame:;
    size_t D = 88 + 4 * (size_t)entry_stack_n + 4 * (size_t)copy_words;
    int stack_bytes = 0;
    for (int i = 0; i < n; i++) {
        if (u[i].fin_stack >= 0)
            stack_bytes += u[i].word ? 4 : u[i].is_fp ? 8 : 4;
    }
    D = zc_tramp_pre_push_frame(D, stack_bytes, 8);

    /* ---- prologue ---- */
    arm32_emit_u32(c, 0xE92D4800u); /* STMDB sp!, {r11, lr} */
    arm32_emit_u32(c, 0xE28DB000u); /* ADD r11, sp, #0 */
    if (D > 0) {
        uint32_t enc = arm32_encode_imm((int64_t)D);
        if (enc != 0xFFFFFFFFu) {
            arm32_emit_u32(c, 0xE24DD000u | enc); /* SUB sp, sp, #D */
        } else {
            aarch32_emit_mov_imm(c, 12, (int64_t)D);
            arm32_emit_u32(c, 0xE04DD00Cu); /* SUB sp, sp, r12 */
        }
    }

    /* Save entry GPRs r0..r3 */
    for (int g = 0; g < 4; g++)
        aarch32_emit_store(c, g, 11, -(int32_t)(entry_gpr_off + 4 * g));
    /* Save entry FPs d0..d7 */
    for (int f = 0; f < 8 && zc_hard_float(c); f++)
        aarch32_emit_store_fp(c, f, 11, -(int32_t)(entry_fp_off + 8 * f));
    /* Save entry stack units: [r11+8+4s] -> [r11-entry_st_off-4s] */
    for (int s = 0; s < entry_stack_n; s++) {
        aarch32_emit_load(c, 12, 11, 8 + 4 * s);
        aarch32_emit_store(c, 12, 11, -(int32_t)(entry_st_off + 4 * s));
    }

    /* Load ctx base into r14 (lr): REL32 pool under PIC, else movw/movt */
    size_t ctx_patch;
    if (c->opts.pic_mode) {
        ctx_patch = zc_arm_emit_pic_pool_reg(c, 14, false, c->tgt.is_thumb ? -8 : -12);
    } else {
        arm32_emit_u32(c, 0xE300E000u); /* movw lr, #0 */
        arm32_emit_u32(c, 0xE340E000u); /* movt lr, #0 */
        ctx_patch = me_get_offset(c) - 4;
    }
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = ctx_patch;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", nf->tramp_ctx_name);
        r->is_call = false;
        r->addr_mat_kind = c->opts.pic_mode ? 1 : 0; /* RIP_REL */
    } else {
        zero_cc_reloc_overflow_note(c);
    }

    /* Copy big struct captures if any */
    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > 8;
        if (!big_struct) continue;
        int words = (int)((t->size + 3) / 4);
        for (int w = 0; w < words; w++) {
            aarch32_emit_load(c, 12, 14, 32 * (int)ci + 4 * w);
            aarch32_emit_store(c, 12, 11,
                               -(int32_t)(entry_st_off + 4 * entry_stack_n + 32 * (int)ci + 4 * w));
        }
    }

    /* ---- place final REGISTER units ---- */
    for (int i = 0; i < n; i++) {
        ZeroCCTrampUnit *a = &u[i];
        if (a->fin_slot < 0) continue;
        if (a->word && a->is_fp) {
            /* S-lane destination (64+lane selects VLDR.32). */
            if (a->src == 0) aarch32_emit_load_fp(c, 64 + a->fin_slot, 14, a->src_off);
            else aarch32_emit_load_fp(c, 64 + a->fin_slot, 11, -a->src_off);
        } else if (a->is_fp) {
            int dst = a->fin_slot;
            switch (a->src) {
            case 0:
                aarch32_emit_load_fp(c, dst, 14, a->src_off);
                break;
            case 2:
            case 3:
                aarch32_emit_load_fp(c, dst, 11, -a->src_off);
                break;
            default: break;
            }
        } else {
            int dst = a->fin_slot;
            switch (a->src) {
            case 0:
                aarch32_emit_load(c, dst, 14, a->src_off);
                break;
            case 1:
            case 2:
            case 3:
                aarch32_emit_load(c, dst, 11, -a->src_off);
                break;
            case 5:
                aarch32_emit_lea(c, dst, 11, -a->src_off);
                break;
            default: break;
            }
        }
    }

    /* ---- place final STACK units (descending order) ---- */
    for (int idx = fin_stack_n - 1; idx >= 0; idx--) {
        for (int i = 0; i < n; i++) {
            ZeroCCTrampUnit *a = &u[i];
            if (a->fin_stack != idx) continue;
            if (a->word) {
                if (a->src == 6) aarch32_emit_mov_imm(c, 12, 0);
                else if (a->src == 0) aarch32_emit_load(c, 12, 14, a->src_off);
                else aarch32_emit_load(c, 12, 11, -a->src_off);
                arm32_emit_u32(c, 0xE24DD004u); /* SUB sp, sp, #4 */
                arm32_emit_u32(c, 0xE58DC000u); /* STR r12, [sp, #0] */
            } else if (a->is_fp) {
                switch (a->src) {
                case 0:
                    aarch32_emit_load_fp(c, 7, 14, a->src_off);
                    break;
                case 2:
                case 3:
                    aarch32_emit_load_fp(c, 7, 11, -a->src_off);
                    break;
                default: break;
                }
                arm32_emit_u32(c, 0xE24DD008u); /* SUB sp, sp, #8 */
                aarch32_emit_store_fp(c, 7, 13, 0); /* VSTR.64 d7, [sp] */
            } else {
                switch (a->src) {
                case 0:
                    aarch32_emit_load(c, 12, 14, a->src_off);
                    break;
                case 1:
                case 3:
                    aarch32_emit_load(c, 12, 11, -a->src_off);
                    break;
                case 5:
                    aarch32_emit_lea(c, 12, 11, -a->src_off);
                    break;
                default: break;
                }
                arm32_emit_u32(c, 0xE24DD004u); /* SUB sp, sp, #4 */
                arm32_emit_u32(c, 0xE58DC000u); /* STR r12, [sp, #0] */
            }
        }
    }

    /* Call real nested function */
    aarch32_emit_branch_to(c, nf->text_offset, true); /* BL nf */

    /* Epilogue */
    arm32_emit_u32(c, 0xE28BD000u); /* ADD sp, r11, #0 */
    arm32_emit_u32(c, 0xE8BD4800u); /* LDMIA sp!, {r11, lr} */
    arm32_emit_u32(c, 0xE12FFF1Eu); /* BX lr */
}


/* =========================================================================
 * Thumb-2 re-encoding (Sprint 1407). Most emitters here build A32 words; a
 * -mthumb object needs the T32 form of each. arm32_emit_u32 routes every
 * word through aarch32_emit_as_thumb, so the two cannot drift. Only the
 * instruction classes the backend emits are handled; anything else is a
 * hard error rather than a wrong object.
 * ========================================================================= */
static void a32t_pair(ZeroCCCompiler *c, uint32_t hw1, uint32_t hw2) {
    thumb_emit_u16(c, (uint16_t)hw1);
    thumb_emit_u16(c, (uint16_t)hw2);
}

/* ThumbExpandImm inverse: i:imm3:imm8, or -1 when not encodable. */
static int a32t_modimm(uint32_t v) {
    if (v < 256u) return (int)v;
    for (int rot = 8; rot < 32; rot++) {
        uint32_t x = (v << rot) | (v >> (32 - rot)); /* rol by rot */
        if (x >= 128u && x < 256u) return (rot << 7) | (int)(x & 0x7Fu);
    }
    return -1;
}

static bool a32t_dp(ZeroCCCompiler *c, uint32_t w) {
    /* A32 opcode -> T32 opcode (TST/TEQ/CMP/CMN reuse AND/EOR/SUB/ADD). */
    static const int8_t t_op[16] = {0, 4, 13, 14, 8, 10, 11, -1, 0, 4, 13, 8, 2, 2, 1, 3};
    uint32_t op = (w >> 21) & 15u, s = (w >> 20) & 1u;
    uint32_t rn = (w >> 16) & 15u, rd = (w >> 12) & 15u;
    bool imm = (w >> 25) & 1u;
    uint32_t value = 0;
    if (imm) {
        uint32_t rot = ((w >> 8) & 15u) * 2u, v8 = w & 255u;
        value = rot ? (v8 >> rot) | (v8 << (32 - rot)) : v8;
    } else if (w & 0x10u) {
        return false; /* register-shifted register: not emitted */
    }
    if (op == 7) { /* RSC Rd, Rn, #0 == ~Rn + C */
        if (!imm || value != 0 || s) return false;
        a32t_pair(c, 0xEA6Fu, (rd << 8) | rn);          /* mvn.w rd, rn */
        a32t_pair(c, 0xF140u | rd, rd << 8);             /* adc.w rd, rd, #0 */
        return true;
    }
    if (op >= 8 && op <= 11) rd = 15;                     /* compare forms */
    if (op == 13 || op == 15) rn = 15;                    /* MOV / MVN */
    uint32_t top = (uint32_t)t_op[op];
    if (!imm) {
        uint32_t sh = (w >> 7) & 31u, type = (w >> 5) & 3u, rm = w & 15u;
        a32t_pair(c, 0xEA00u | (top << 5) | (s << 4) | rn,
                  ((sh >> 2) << 12) | (rd << 8) | ((sh & 3u) << 6) | (type << 4) | rm);
        return true;
    }
    int m = a32t_modimm(value);
    if (m >= 0) {
        a32t_pair(c, 0xF000u | ((uint32_t)(m >> 11) << 10) | (top << 5) | (s << 4) | rn,
                  ((uint32_t)((m >> 8) & 7) << 12) | (rd << 8) | (uint32_t)(m & 255));
        return true;
    }
    if (!s && value < 4096u && (op == 4 || op == 2)) { /* ADDW / SUBW */
        a32t_pair(c, (op == 4 ? 0xF200u : 0xF2A0u) | ((value >> 11) << 10) | rn,
                  (((value >> 8) & 7u) << 12) | (rd << 8) | (value & 255u));
        return true;
    }
    return false;
}

/* B / BL: the A32 offset is from pc+8, the T32 one from pc+4. */
static void a32t_branch(ZeroCCCompiler *c, uint32_t w) {
    int32_t imm24 = (int32_t)(w << 8) >> 8;
    int32_t off = imm24 * 4 + 4;
    uint32_t s = (off >> 24) & 1u, i1 = (off >> 23) & 1u, i2 = (off >> 22) & 1u;
    uint32_t j1 = (i1 ^ s) ^ 1u, j2 = (i2 ^ s) ^ 1u;
    a32t_pair(c, 0xF000u | (s << 10) | (((uint32_t)off >> 12) & 0x3FFu),
              ((w & 0x01000000u) ? 0xD000u : 0x9000u) | (j1 << 13) | (j2 << 11) |
              (((uint32_t)off >> 1) & 0x7FFu));
}

static bool a32t_insn(ZeroCCCompiler *c, uint32_t w) {
    uint32_t rn = (w >> 16) & 15u, rd = (w >> 12) & 15u, rm = w & 15u;
    if (w == 0xF57FF05Fu) { a32t_pair(c, 0xF3BFu, 0x8F5Fu); return true; } /* dmb */
    if ((w >> 28) == 0xFu) return false;
    if ((w & 0x0FFF0FFFu) == 0x010F0000u) { a32t_pair(c, 0xF3EFu, 0x8000u | (rd << 8)); return true; } /* mrs apsr */
    if ((w & 0x0FFFFFF0u) == 0x0128F000u) { a32t_pair(c, 0xF380u | rm, 0x8800u); return true; } /* msr APSR_nzcvq */
    /* VFP (coprocessor 10/11): same bits, stored as two halfwords. */
    if (((w >> 9) & 7u) == 5u && ((w >> 24) & 15u) >= 0xCu && ((w >> 24) & 15u) <= 0xEu) {
        a32t_pair(c, (w >> 16) | 0xE000u, w & 0xFFFFu);
        return true;
    }
    w &= 0x0FFFFFFFu;
    if ((w & 0x0F000000u) == 0x0F000000u) { thumb_emit_u16(c, 0xDF00); return true; } /* svc */
    if ((w & 0x0E000000u) == 0x0A000000u) { a32t_branch(c, w); return true; }
    if ((w & 0x0FFFFFF0u) == 0x012FFF10u) { thumb_emit_u16(c, (uint16_t)(0x4700 | (rm << 3))); return true; }
    if ((w & 0x0FFFFFF0u) == 0x012FFF30u) { thumb_emit_u16(c, (uint16_t)(0x4780 | (rm << 3))); return true; }
    if ((w & 0x0FB00000u) == 0x03000000u) { /* MOVW / MOVT */
        uint32_t v = ((rn << 12) | (w & 0xFFFu));
        a32t_pair(c, ((w & 0x00400000u) ? 0xF2C0u : 0xF240u) | (((v >> 11) & 1u) << 10) | (v >> 12),
                  (((v >> 8) & 7u) << 12) | (rd << 8) | (v & 255u));
        return true;
    }
    if ((w & 0x0F0000F0u) == 0x00000090u) { /* multiplies: Rd=rn, Ra=rd here */
        uint32_t rs = (w >> 8) & 15u, kind = (w >> 21) & 7u;
        if (w & 0x00100000u) return false; /* S form */
        if (kind == 0) a32t_pair(c, 0xFB00u | rm, 0xF000u | (rn << 8) | rs);
        else if (kind == 1) a32t_pair(c, 0xFB00u | rm, (rd << 12) | (rn << 8) | rs);
        else if (kind == 3) a32t_pair(c, 0xFB00u | rm, (rd << 12) | (rn << 8) | 0x10u | rs);
        else if (kind >= 4) {
            static const uint16_t long_op[4] = {0xFBA0, 0xFBE0, 0xFB80, 0xFBC0};
            a32t_pair(c, (uint32_t)long_op[kind - 4] | rm, (rd << 12) | (rn << 8) | rs);
        } else return false;
        return true;
    }
    if ((w & 0x0FD0F0F0u) == 0x0710F010u) { /* SDIV / UDIV */
        a32t_pair(c, ((w & 0x00200000u) ? 0xFBB0u : 0xFB90u) | rm,
                  0xF0F0u | (rn << 8) | ((w >> 8) & 15u));
        return true;
    }
    if ((w & 0x0F8F03F0u) == 0x068F0070u) { /* SXTB UXTB SXTH UXTH */
        static const uint16_t ext[4] = {0xFA4F, 0xFA0F, 0xFA5F, 0xFA1F};
        uint32_t k = (((w >> 22) & 1u) << 1) | ((w >> 20) & 1u);
        a32t_pair(c, ext[k], 0xF080u | (rd << 8) | rm);
        return true;
    }
    if ((w & 0x0FFF0000u) == 0x092D0000u) { a32t_pair(c, 0xE92Du, w & 0xFFFFu); return true; }
    if ((w & 0x0FFF0000u) == 0x08BD0000u) { a32t_pair(c, 0xE8BDu, w & 0xFFFFu); return true; }
    if ((w & 0x0FFF0000u) == 0x028F0000u && (w & 0xFFFu) == 0) { /* ADR placeholder */
        a32t_pair(c, 0xF20Fu, rd << 8);
        return true;
    }
    if ((w & 0x0F200000u) == 0x05000000u) { /* LDR/STR(B) [Rn, #+-imm] */
        uint32_t base = (w & 0x00400000u) ? 0xF800u : 0xF840u, imm12 = w & 0xFFFu;
        if (w & 0x00100000u) base |= 0x10u;
        if (w & 0x00800000u) a32t_pair(c, base | 0x80u | rn, (rd << 12) | imm12);
        else if (imm12 < 256u) a32t_pair(c, base | rn, (rd << 12) | 0x0C00u | imm12);
        else return false;
        return true;
    }
    if ((w & 0x0FF000F0u) == 0x07F000F0u) { thumb_emit_u16(c, 0xDE00); return true; } /* udf */
    if ((w & 0x0F200000u) == 0x04000000u) { /* post-indexed [Rn], #+-imm8 */
        uint32_t base = (w & 0x00400000u) ? 0xF800u : 0xF840u, imm12 = w & 0xFFFu;
        if (w & 0x00100000u) base |= 0x10u;
        if (imm12 > 255u) return false;
        a32t_pair(c, base | rn, (rd << 12) | 0x0900u | ((w & 0x00800000u) ? 0x200u : 0u) | imm12);
        return true;
    }
    if ((w & 0x0FB00FF0u) == 0x07900000u) { /* LDR/LDRB [Rn, +Rm] */
        a32t_pair(c, ((w & 0x00400000u) ? 0xF810u : 0xF850u) | rn, (rd << 12) | rm);
        return true;
    }
    if ((w & 0x0C000000u) == 0) return a32t_dp(c, w);
    return false;
}

void aarch32_emit_as_thumb(ZeroCCCompiler *c, uint32_t w) {
    uint32_t cond = w >> 28;
    bool branch = (w & 0x0E000000u) == 0x0A000000u && cond != 0xFu;
    if (cond < 0xEu) {
        if (branch) { /* b<cc>.w placeholder, patched by label */
            a32t_pair(c, 0xF000u | (cond << 6), 0x8000u);
            return;
        }
        thumb_emit_u16(c, (uint16_t)(0xBF08u | (cond << 4))); /* it <cc> */
    }
    if (!a32t_insn(c, w)) {
        fprintf(stderr, "Error: -mthumb: no Thumb-2 encoding for 0x%08x\n", w);
        exit(1);
    }
}
