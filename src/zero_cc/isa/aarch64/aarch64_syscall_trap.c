/* AArch64 raw emitters for syscall, clone, trap, semihosting, ovf-trap and ASan, split out of aarch64.c */
#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"

/* mfence - memory fence */
void aarch64_emit_mfence(ZeroCCCompiler *c) {
    /* Assemble `dmb ish` exactly as the text emitter does below. */
    arm64_emit_u32(c, 0xD5033BBF);
}

/* __builtin_trap / __builtin_unreachable */
void aarch64_emit_trap(ZeroCCCompiler *c) {
    /* brk #0 (verified against aarch64-linux-gnu-as: 0xD4200000) */
    arm64_emit_u32(c, 0xD4200000);
}

/* Sprint 539: text twin of the atomic MC emitters (ldaxr/stlxr loops). */
void aarch64_emit_atomic_asm(ZeroCCCompiler *c, int op, int dst, int addr,
                             int val, int desired, int width, FILE *out) {
    (void)c;
    static int seq = 0;
    int id = seq++;
    const char *sz = (width == 1) ? "b" : (width == 2) ? "h" : "";
    char d[8], a[8], v[8], de[8];
    snprintf(d, sizeof d, "%c%d", width == 8 ? 'x' : 'w', dst);
    snprintf(a, sizeof a, "x%d", addr);
    snprintf(v, sizeof v, "%c%d", width == 8 ? 'x' : 'w', val);
    snprintf(de, sizeof de, "%c%d", width == 8 ? 'x' : 'w', desired);
    if (op == OP_MFENCE) { fprintf(out, "\tdmb\tish\n"); return; }
    if (op == OP_ATOMIC_CMPXCHG || op == OP_ATOMIC_CMPXCHG_BOOL) {
        if (dst == addr) { fprintf(out, "\tmov\tx15, %s\n", a); snprintf(a, sizeof a, "x15"); }
        if (dst == desired) { fprintf(out, "\tmov\t%c18, %s\n", width == 8 ? 'x' : 'w', de); snprintf(de, sizeof de, "%c18", width == 8 ? 'x' : 'w'); }
        if (dst == val) { fprintf(out, "\tmov\t%c17, %s\n", width == 8 ? 'x' : 'w', v); snprintf(v, sizeof v, "%c17", width == 8 ? 'x' : 'w'); }
        fprintf(out, ".Lzc_at%d:\n\tldaxr%s\t%s, [%s]\n\tcmp\t%s, %s\n\tb.ne\t.Lzc_at%d_done\n"
                     "\tstlxr%s\tw16, %s, [%s]\n\tcbnz\tw16, .Lzc_at%d\n.Lzc_at%d_done:\n",
                id, sz, d, a, d, v, id, sz, de, a, id, id);
        if (op == OP_ATOMIC_CMPXCHG_BOOL)
            fprintf(out, "\tcmp\t%s, %s\n\tcset\t%s, eq\n", d, v, d);
        return;
    }
    if (dst == addr) { fprintf(out, "\tmov\tx15, %s\n", a); snprintf(a, sizeof a, "x15"); }
    if (dst == val) { fprintf(out, "\tmov\t%c18, %s\n", width == 8 ? 'x' : 'w', v); snprintf(v, sizeof v, "%c18", width == 8 ? 'x' : 'w'); }
    const char *mn = (op == OP_ATOMIC_XADD) ? "add" : (op == OP_ATOMIC_OR) ? "orr" :
                     (op == OP_ATOMIC_AND) ? "and" : (op == OP_ATOMIC_XOR) ? "eor" : NULL;
    fprintf(out, ".Lzc_at%d:\n\tldaxr%s\t%s, [%s]\n", id, sz, d, a);
    if (mn) fprintf(out, "\t%s\t%c16, %s, %s\n", mn, width == 8 ? 'x' : 'w', d, v);
    fprintf(out, "\tstlxr%s\tw17, %s, [%s]\n\tcbnz\tw17, .Lzc_at%d\n",
            sz, mn ? (width == 8 ? "x16" : "w16") : v, a, id);
}

void aarch64_emit_trap_asm(ZeroCCCompiler *c, FILE *out) {
    (void)c;
    fprintf(out, "\tbrk #0\n");
}

void aarch64_emit_semihosting(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg) {
    if (arg_reg == 0) {
        aarch64_emit_mov_reg(c, 1, 0);
        if (op_reg != 0 && op_reg != -1) aarch64_emit_mov_reg(c, 0, op_reg);
    } else {
        if (op_reg != 0 && op_reg != -1) aarch64_emit_mov_reg(c, 0, op_reg);
        if (arg_reg != 1 && arg_reg != -1) aarch64_emit_mov_reg(c, 1, arg_reg);
    }
    arm64_emit_u32(c, 0xD45E0000u); /* hlt 0xf000 */
    if (dst != 0 && dst != -1) {
        aarch64_emit_mov_reg(c, dst, 0);
    }
}

void aarch64_emit_semihosting_asm(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out) {
    const char *dst_name = (dst >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(dst) : "x0";
    const char *op_name = (op_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(op_reg) : "x0";
    const char *arg_name = (arg_reg >= 0 && BE(c)->core.get_hw_reg_name) ? BE(c)->core.get_hw_reg_name(arg_reg) : "x1";
    if (arg_reg == 0) {
        fprintf(out, "\tmov x1, x0\n");
        if (op_reg != 0 && op_reg != -1) fprintf(out, "\tmov x0, %s\n", op_name);
    } else {
        if (op_reg != 0 && op_reg != -1) fprintf(out, "\tmov x0, %s\n", op_name);
        if (arg_reg != 1 && arg_reg != -1) fprintf(out, "\tmov x1, %s\n", arg_name);
    }
    fprintf(out, "\thlt #0xf000\n");
    if (dst != 0 && dst != -1) {
        fprintf(out, "\tmov %s, x0\n", dst_name);
    }
}

/* zero_san -fsanitize-trap (Sprint 167): the report block on the aarch64
 * trap path - the checked value (in `res`), op and width go into x2/x0/x1,
 * then `bl __zerocsan_report`; the brk after it (caller) keeps the
 * per-ISA trap signal. The value move comes first: `res` may be x0/x1,
 * which the immediate moves write. The block sits past the skip branch,
 * so the fast path is byte-identical to the no-report codegen.
 * Encodings verified against aarch64-linux-gnu-as:
 *   mov Xd,Xn = ORR Xd,XZR,Xn = 0xAA0003E0|Xn<<16|Xd
 *   mov Xd,#imm = MOVZ = 0xD2800000|imm<<5|Xd */
void aarch64_emit_san_report_block(ZeroCCCompiler *c, int res, int width, int op) {
    arm64_emit_u32(c, 0xAA0003E0u | ((uint32_t)(res & 0x1F) << 16) | 2u);  /* mov x2, xres */
    arm64_emit_u32(c, 0xD2800000u | ((uint32_t)(op & 0xFFFF) << 5));       /* mov x0, #op */
    arm64_emit_u32(c, 0xD2800000u | ((uint32_t)(width & 0xFFFF) << 5) | 1u); /* mov x1, #width */
    aarch64_emit_call(c, "__zerocsan_report");
}

void aarch64_emit_ovf_trap(ZeroCCCompiler *c, int res, int a, int b, int width, int op) {
    /* Skip-branch imm19: 2 = skip only the brk (no report); 6 = skip the
     * 4-instruction report block (mov, mov, mov, bl) + the brk
     * (-fsanitize-trap, Sprint 167).
     *
     * Scratch discipline (Sprint 168 - f64loop fix): the check temporaries
     * MUST live in x16/x17 (IP0/IP1 - never allocated to temps by LRA,
     * see regalloc_set_isa), never in `a`/`b`. The "a/b are dead" clobber
     * in the original design miscompiled whenever the optimizer kept an
     * operand live across the check - e.g. -O2 LICM hoisting a loop-
     * invariant addend out of a `s = s + C` loop, where the check's
     * `eor b, b, res` then destroyed the hoisted constant each iteration
     * (f64loop returned 3440441 instead of 123450 at -O2/-O3 on all
     * cross-ISA targets). x16/x17 are also guaranteed distinct from
     * {res,a,b}: those can only be allocated regs or scratch_reg1/2
     * (x9/x10) when a source/dest was spill-reloaded. */
    const int s1 = 16, s2 = 17;
    int skip = c->opts.sanitize_report ? 6 : 2;
    /* Follow-on (Sprint 166): div-by-zero / shift-count checks. The
     * divisor/count temp is carried in temp_dest (`res`; src1 is TEMP_NONE
     * for these ops) and the check runs before the div/shift, so `res`
     * still holds the value. Must run before the width<8 result
     * round-trip below. */
    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        /* cbnz res, skip: no trap when the divisor/ptr != 0 */
        arm64_emit_u32(c, 0xB5000000u | ((uint32_t)skip << 5) | (uint32_t)(res & 0x1F));
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        /* cmp res, #0; b.gt skip (cond 12) */
        arm64_emit_u32(c, 0xF100001Fu | ((uint32_t)(res & 0x1F) << 5));
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5) | 12u);
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        /* cmp res, #1; b.ls skip (cond 9) */
        arm64_emit_u32(c, 0xF100001Fu | (1u << 10) | ((uint32_t)(res & 0x1F) << 5));
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5) | 9u);
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        /* Trap when the count is < 0 or >= the operand bit width.
         * `width` is the operand width in bytes; the count bound is width*8.
         * cmp = subs XZR, Rn, #imm: Rn in bits 9:5, Rd=31 (0xF100001F base). */
        arm64_emit_u32(c, 0xF100001Fu | ((uint32_t)(res & 0x1F) << 5));  /* cmp res, #0 */
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5) | 10u);   /* b.ge: count >= 0, skip */
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);                         /* brk #0 */
        arm64_emit_u32(c, 0xF100001Fu | ((uint32_t)(width * 8) << 10) | ((uint32_t)(res & 0x1F) << 5));  /* cmp res, #width*8 */
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5) | 11u);   /* b.lt: count < width bits, skip */
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);                         /* brk #0 */
        return;
    }
    if (width < 8) {
        /* sign-extension round-trip (result-only); s1 (x16) is the scratch. */
        arm64_emit_u32(c, 0x93407C00u | (uint32_t)(s1 & 0x1F) | ((uint32_t)(res & 0x1F) << 5));  /* sxtw s1, wres */
        arm64_emit_u32(c, 0xEB00001Fu | ((uint32_t)(s1 & 0x1F) << 16) | ((uint32_t)(res & 0x1F) << 5)); /* cmp res, s1 */
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5));  /* b.eq: skip when res fits in 32 bits */
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
        return;
    }
    if (op == ZC_OVF_OP_MUL) {
        /* ovf = (smulh(a,b) != asr(res,63)): s1 = high64(a*b); s2 = signext(res).
         * a/b/res are left intact. */
        arm64_emit_u32(c, 0x9B407C00u | ((uint32_t)(b & 0x1F) << 16) | ((uint32_t)(a & 0x1F) << 5) | (uint32_t)(s1 & 0x1F)); /* smulh s1, a, b */
        arm64_emit_u32(c, 0x937FFC00u | ((uint32_t)(res & 0x1F) << 5) | (uint32_t)(s2 & 0x1F));                    /* asr s2, res, #63 */
        arm64_emit_u32(c, 0xEB00001Fu | ((uint32_t)(s2 & 0x1F) << 16) | ((uint32_t)(s1 & 0x1F) << 5));             /* cmp s1, s2 */
        arm64_emit_u32(c, 0x54000000u | ((uint32_t)skip << 5));  /* b.eq: skip when high == signext(res) */
        if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
        arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        /* ovf = signbit((a^res) & (a^b)), computed with s1/s2 scratch so the
         * live operands a/b are never destroyed. */
        arm64_emit_u32(c, 0xCA000000u | ((uint32_t)(a & 0x1F) << 16) | ((uint32_t)(res & 0x1F) << 5) | (uint32_t)(s1 & 0x1F)); /* eor s1, res, a */
        arm64_emit_u32(c, 0xCA000000u | ((uint32_t)(b & 0x1F) << 16) | ((uint32_t)(a & 0x1F) << 5) | (uint32_t)(s2 & 0x1F));   /* eor s2, a, b */
    } else { /* ADD: ovf = signbit((a^res) & (b^res)) */
        arm64_emit_u32(c, 0xCA000000u | ((uint32_t)(res & 0x1F) << 16) | ((uint32_t)(a & 0x1F) << 5) | (uint32_t)(s1 & 0x1F)); /* eor s1, a, res */
        arm64_emit_u32(c, 0xCA000000u | ((uint32_t)(res & 0x1F) << 16) | ((uint32_t)(b & 0x1F) << 5) | (uint32_t)(s2 & 0x1F)); /* eor s2, b, res */
    }
    arm64_emit_u32(c, 0x8A000000u | ((uint32_t)(s2 & 0x1F) << 16) | ((uint32_t)(s1 & 0x1F) << 5) | (uint32_t)(s1 & 0x1F)); /* and s1, s1, s2 */
    /* Detect the sign bit without a flag-branch (b.pl after `and` misfires in
     * the qemu TB context). asr sign-extends bit63 (-1 iff overflow), then cbz
     * branches on the register value (compare-based, like the compiler's other
     * branches). cbz s1,skip skips the report block + brk when s1==0. */
    arm64_emit_u32(c, 0x937FFC00u | ((uint32_t)(s1 & 0x1F) << 5) | (uint32_t)(s1 & 0x1F)); /* asr s1, s1, #63 */
    arm64_emit_u32(c, 0xB4000000u | ((uint32_t)skip << 5) | (uint32_t)(s1 & 0x1F));  /* cbz s1, skip: no overflow */
    if (c->opts.sanitize_report) aarch64_emit_san_report_block(c, res, width, op);
    arm64_emit_u32(c, 0xD4200000u);  /* brk #0 */
}

void aarch64_emit_asan_check(ZeroCCCompiler *c, int phys, int size, int is_write) {
    /* 1. lsr x16, phys, #3 (UBFM x16, phys, #3, #63) */
    arm64_emit_u32(c, 0xD343FC00u | ((uint32_t)(phys & 0x1F) << 5) | 16u);
    /* 2. adrp x17, 0; add x17, x17, 0; reloc __asan_shadow_offset */
    uint32_t adrp = 0x90000000u | 17u;
    uint32_t add  = 0x91000000u | (17u << 5) | 17u;
    arm64_emit_u32(c, adrp);
    arm64_emit_u32(c, add);
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
        r->is_call = false;
        r->is_abs_call = false;
        r->is_tls = false;
    }
    /* 3. ldr x17, [x17] */
    arm64_emit_u32(c, 0xF9400231u);
    /* 4. ldrb w17, [x17, x16] (register offset LDRB) */
    arm64_emit_u32(c, 0x38706A31u);
    /* 5. cbz w17, .ok (skip 11 instructions to .ok -> offset = 12 * 4 = 48 -> imm19 = 12) */
    arm64_emit_u32(c, 0x34000000u | ((uint32_t)12 << 5) | 17u);
    /* 6. cmp w17, #7 (subs wzr, w17, #7) */
    arm64_emit_u32(c, 0x71001E3Fu);
    /* 7. b.hi .fail (skip 4 instructions -> offset = 5 * 4 = 20 -> imm19 = 5) */
    arm64_emit_u32(c, 0x54000008u | ((uint32_t)5 << 5));
    /* 8. and x16, phys, #7 */
    arm64_emit_u32(c, 0x92400800u | ((uint32_t)(phys & 0x1F) << 5) | 16u);
    /* 9. add x16, x16, #size */
    arm64_emit_u32(c, 0x91000000u | ((uint32_t)(size & 0xFFF) << 10) | (16u << 5) | 16u);
    /* 10. cmp x16, x17 (subs xzr, x16, x17) */
    arm64_emit_u32(c, 0xEB11021Fu);
    /* 11. b.ls .ok (skip 5 instructions -> offset = 6 * 4 = 24 -> imm19 = 6) */
    arm64_emit_u32(c, 0x54000009u | ((uint32_t)6 << 5));
    /* .fail: */
    /* 12. mov x0, phys */
    arm64_emit_u32(c, 0xAA0003E0u | ((uint32_t)(phys & 0x1F) << 16));
    /* 13. mov x1, #size */
    arm64_emit_u32(c, 0xD2800000u | ((uint32_t)(size & 0xFFFF) << 5) | 1u);
    /* 14. mov x2, #is_write */
    arm64_emit_u32(c, 0xD2800000u | ((uint32_t)(is_write & 0xFFFF) << 5) | 2u);
    /* 15. mov x3, x17 */
    arm64_emit_u32(c, 0xAA1103E3u);
    /* 16. bl __asan_report_error */
    aarch64_emit_call(c, "__asan_report_error");
    /* .ok: */
}

/* OS syscall (Linux AArch64 ABI): number in x8, args 1-6 in x0-x5, result
 * in x0 (= VREG_0, no fix-up needed). The kernel clobbers x0-x17 (x18 is
 * preserved), so every clobbered register that may hold a caller value is
 * saved before and restored after `svc #0`: x1-x7 and x11-x15 (allocatable
 * temps; x9/x10 are scratch, x16-x18 reserved) and x8 - not allocatable,
 * but the linker's _start stub parks the exit_group number there across
 * main, so it must survive the syscall too. Same caller-saved-fix idiom as
 * the OP_CALL lowering. 13 x 8-byte saves = 104 bytes, so one extra
 * 8-byte pad push keeps SP 16-byte aligned the way the kernel requires at
 * `svc #0` entry (popped first after the call, LIFO). */
void aarch64_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    static const int linux_syscall_regs[7] = {8, 0, 1, 2, 3, 4, 5}; /* x8, x0-x5 */
    static const int clobbered_live_regs[] = {1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 15};
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int n = (arg_count < 7) ? arg_count : 7;
    /* Save the live values the kernel would clobber. */
    for (size_t r = 0; r < sizeof(clobbered_live_regs) / sizeof(clobbered_live_regs[0]); r++) {
        if (BE(c)->core.emit_push_reg) BE(c)->core.emit_push_reg(c, clobbered_live_regs[r]);
    }
    if (BE(c)->core.emit_push_reg) BE(c)->core.emit_push_reg(c, 16 /* x16 */); /* 16B alignment pad */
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
    arm64_emit_u32(c, 0xD4000001); /* svc #0 */
    /* Restore the saved registers (reverse order - LIFO; pad first). */
    if (BE(c)->core.emit_pop_reg) BE(c)->core.emit_pop_reg(c, 16 /* x16 */);
    for (size_t r = sizeof(clobbered_live_regs) / sizeof(clobbered_live_regs[0]); r-- > 0; ) {
        if (BE(c)->core.emit_pop_reg) BE(c)->core.emit_pop_reg(c, clobbered_live_regs[r]);
    }
}

/* OS clone (SYS_clone = 220). Arguments: flags, child_sp, ptid, tls, ctid */
void aarch64_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    static const int clone_regs[5] = {0, 1, 2, 3, 4}; /* x0-x4 */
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
    /* mov x8, #220 */
    arm64_emit_u32(c, 0xd2801b88);
    /* svc #0 */
    arm64_emit_u32(c, 0xd4000001);
    /* cbnz x0, +28 (7 instructions = 28 bytes) */
    arm64_emit_u32(c, 0xb50000e0);
    /* Child path: */
    /* mov x29, #0 */
    arm64_emit_u32(c, 0xd280001d);
    /* ldp x1, x0, [sp], #16 */
    arm64_emit_u32(c, 0xa8c103e1);
    /* blr x1 */
    arm64_emit_u32(c, 0xd63f0020);
    /* mov x8, #93 (SYS_exit) */
    arm64_emit_u32(c, 0xd2800ba8);
    /* svc #0 */
    arm64_emit_u32(c, 0xd4000001);
    /* brk #0 */
    arm64_emit_u32(c, 0xd4200000);
}

/* Sprint 574: text twin of the ldaxp/stlxp CAS128 sequence. */
void aarch64_emit_atomic_cmpxchg128_asm(ZeroCCCompiler *c, int dst_lo, int dst_hi,
                                        int addr_reg, int exp_lo, int exp_hi,
                                        int des_lo, int des_hi,
                                        int32_t dst_disp, int32_t addr_disp,
                                        int32_t exp_disp, int32_t des_disp,
                                        FILE *out) {
    static int seq128 = 0;
    int id = seq128++;
    int base = zero_cc_frame_base_reg(c);
    if (des_disp == INT32_MAX)
        fprintf(out, "\tstp\tx%d, x%d, [sp, -16]!\n", des_lo, des_hi);
    int32_t adj = (base == 31 && des_disp == INT32_MAX) ? 16 : 0;
    if (addr_disp != INT32_MAX) BE(c)->core.emit_load_asm(c, 15, base, addr_disp + adj, out);
    else if (addr_reg != 15) fprintf(out, "\tmov\tx15, x%d\n", addr_reg);
    if (exp_disp != INT32_MAX) {
        BE(c)->core.emit_load_asm(c, 9, base, exp_disp + adj, out);
        BE(c)->core.emit_load_asm(c, 10, base, exp_disp - 8 + adj, out);
    }
    else {
        if (exp_lo != 9) fprintf(out, "\tmov\tx9, x%d\n", exp_lo);
        if (exp_hi != 10) fprintf(out, "\tmov\tx10, x%d\n", exp_hi);
    }
    if (des_disp != INT32_MAX) {
        BE(c)->core.emit_load_asm(c, 17, base, des_disp + adj, out);
        BE(c)->core.emit_load_asm(c, 18, base, des_disp - 8 + adj, out);
    }
    else
        fprintf(out, "\tldp\tx17, x18, [sp], 16\n");
    /* Actual in x8/x11; no stack traffic between ldaxp and stlxp. */
    fprintf(out, ".Lzc_cas128_%d:\n\tldaxp\tx8, x11, [x15]\n\tcmp\tx8, x9\n"
                 "\tb.ne\t.Lzc_cas128_%d_done\n\tcmp\tx11, x10\n"
                 "\tb.ne\t.Lzc_cas128_%d_done\n"
                 "\tstlxp\tw16, x17, x18, [x15]\n\tcbnz\tw16, .Lzc_cas128_%d\n"
                 ".Lzc_cas128_%d_done:\n", id, id, id, id, id);
    if (dst_disp != INT32_MAX) {
        BE(c)->core.emit_store_asm(c, 8, base, dst_disp, out);
        BE(c)->core.emit_store_asm(c, 11, base, dst_disp - 8, out);
    }
    else {
        if (dst_lo != 8) fprintf(out, "\tmov\tx%d, x8\n", dst_lo);
        if (dst_hi != 11) fprintf(out, "\tmov\tx%d, x11\n", dst_hi);
    }
}
