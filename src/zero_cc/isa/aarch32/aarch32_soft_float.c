/* AArch32 soft-float expansion. The machine-code sink and the assembly
 * rewriter both decode into A32SoftOp and share expand(), so the two outputs
 * cannot drift. Words pass through arm32_emit_u32, which re-encodes for
 * Thumb-2; the integer words written here decode as A32SF_NOT_FP. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_opcode_sig.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/aarch32/aarch32_soft_float.h"
#include "zero_cc/isa/aarch32/aarch32_soft_float_ops.h"

void aarch32_emit_call(ZeroCCCompiler *c, const char *func_name);

/* Area layout: 32 s words, the emulated FPSCR flags, one spare. */
enum { SF_WORDS = 32, SF_FPSCR = 32 * 4, SF_TMP = 33 * 4, SF_AREA = 34 * 4 };
/* push {r0-r4, r12, lr}; the offsets are from the sp it leaves. */
enum { SF_SAVED = 0x501F, SF_SAVED_BYTES = 28, SF_AT_R12 = 20, SF_AT_LR = 24 };
enum { R0, R1, R2, R3, R4, R11 = 11, IP = 12, SP = 13, LR = 14, PC = 15 };
enum { SF_NE = 1, SF_AL = 14 };
enum { F_N = 0x80000000u, F_EQ = 0x60000000u, F_UN = 0x30000000u, F_GT = 0x20000000u };

static const char *const rname[16] = {"r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
    "r8", "r9", "r10", "r11", "r12", "sp", "lr", "pc"};

bool zc_a32_softfp(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_AARCH32 && c->tgt.no_fpu && c->tgt.soft_float_ok;
}

static void fail(ZeroCCCompiler *c, const char *what) {
    if (c->lowering.soft_fp_failed) return;
    c->lowering.soft_fp_failed = true;
    const ZeroCCFunction *fn = &c->syms.functions[c->lowering.current_func_idx];
    diag_report_error_at_token(c, "function '%s': soft float %s ('%s')",
                               fn->name, what, c->tgt.no_fpu);
}

/* ------------------------------------------------------------------ */
/* Integer instruction sinks: an A32 word, or its assembly spelling.   */
static FILE *text(ZeroCCCompiler *c) {
    if (!c->asm_st.emit) return NULL;
    return c->asm_st.out ? c->asm_st.out : stdout;
}

static void reglist(FILE *o, const char *m, unsigned mask) {
    const char *sep = "";
    fprintf(o, "\t%s\t{", m);
    for (int i = 0; i < 16; i++)
        if (mask & (1u << i)) { fprintf(o, "%s%s", sep, rname[i]); sep = ", "; }
    fprintf(o, "}\n");
}
static void push(ZeroCCCompiler *c, unsigned mask) {
    if (text(c)) reglist(text(c), "push", mask);
    else arm32_emit_u32(c, 0xE92D0000u | mask);
}
static void pop(ZeroCCCompiler *c, unsigned mask) {
    if (text(c)) reglist(text(c), "pop", mask);
    else arm32_emit_u32(c, 0xE8BD0000u | mask);
}
/* ldr/str rt, [rn, #imm] with 0 <= imm < 4096 */
static void mem(ZeroCCCompiler *c, bool load, int rt, int rn, int imm) {
    if (text(c))
        fprintf(text(c), "\t%s\t%s, [%s, #%d]\n", load ? "ldr" : "str",
                rname[rt], rname[rn], imm);
    else
        arm32_emit_u32(c, (load ? 0xE5900000u : 0xE5800000u) | ARM_RN(rn) | ARM_RD(rt) |
                          (uint32_t)imm);
}
static void ldr(ZeroCCCompiler *c, int rt, int rn, int imm) { mem(c, true, rt, rn, imm); }
static void str(ZeroCCCompiler *c, int rt, int rn, int imm) { mem(c, false, rt, rn, imm); }
static void mov(ZeroCCCompiler *c, int rd, int rm) {
    if (text(c)) fprintf(text(c), "\tmov\t%s, %s\n", rname[rd], rname[rm]);
    else arm32_emit_u32(c, 0xE1A00000u | ARM_RD(rd) | (uint32_t)rm);
}
static void movw(ZeroCCCompiler *c, bool top, int rd, uint32_t v) {
    if (text(c)) fprintf(text(c), "\t%s\t%s, #%u\n", top ? "movt" : "movw", rname[rd], v);
    else arm32_emit_u32(c, (top ? 0xE3400000u : 0xE3000000u) | ((v >> 12) << 16) |
                           ARM_RD(rd) | (v & 0xFFFu));
}
static void sub_reg(ZeroCCCompiler *c, int rd, int rn, int rm) {
    if (text(c)) fprintf(text(c), "\tsub\t%s, %s, %s\n", rname[rd], rname[rn], rname[rm]);
    else arm32_emit_u32(c, 0xE0400000u | ARM_RN(rn) | ARM_RD(rd) | (uint32_t)rm);
}
/* rd = rn + delta; |delta| < 256 or a multiple of 4 below 1024 */
static void add_imm(ZeroCCCompiler *c, int rd, int rn, int delta) {
    uint32_t mag = (uint32_t)(delta < 0 ? -delta : delta);
    if (text(c)) {
        fprintf(text(c), "\t%s\t%s, %s, #%u\n", delta < 0 ? "sub" : "add",
                rname[rd], rname[rn], mag);
        return;
    }
    uint32_t enc = mag < 256u ? mag : (0xF00u | (mag >> 2));
    arm32_emit_u32(c, (delta < 0 ? 0xE2400000u : 0xE2800000u) | ARM_RN(rn) | ARM_RD(rd) | enc);
}
/* eor/bic rd, rd, #0x80000000 */
static void sign_bit(ZeroCCCompiler *c, bool flip, int rd) {
    if (text(c))
        fprintf(text(c), "\t%s\t%s, %s, #0x80000000\n", flip ? "eor" : "bic",
                rname[rd], rname[rd]);
    else
        arm32_emit_u32(c, (flip ? 0xE2200102u : 0xE3C00102u) | ARM_RN(rd) | ARM_RD(rd));
}
static void set_flag_word(ZeroCCCompiler *c, int cond, int rd, uint32_t value) {
    if (text(c)) {
        if (cond != SF_AL && c->tgt.is_thumb) fprintf(text(c), "\tit\tne\n");
        fprintf(text(c), "\t%s\t%s, #0x%08x\n", cond == SF_AL ? "mov" : "movne",
                rname[rd], value);
        return;
    }
    uint32_t enc = value == F_N ? 0x102u : value == F_EQ ? 0x206u :
                   value == F_UN ? 0x203u : 0x202u;
    arm32_emit_u32(c, ARM_COND(cond) | 0x03A00000u | ARM_RD(rd) | enc);
}
static void cmp_zero(ZeroCCCompiler *c, int rn) {
    if (text(c)) fprintf(text(c), "\tcmp\t%s, #0\n", rname[rn]);
    else arm32_emit_u32(c, 0xE3500000u | ARM_RN(rn));
}
static void flags_to(ZeroCCCompiler *c, int rd) {
    if (text(c)) fprintf(text(c), "\tmrs\t%s, apsr\n", rname[rd]);
    else arm32_emit_u32(c, 0xE10F0000u | ARM_RD(rd));
}
static void flags_from(ZeroCCCompiler *c, int rm) {
    if (text(c)) fprintf(text(c), "\tmsr\tAPSR_nzcvq, %s\n", rname[rm]);
    else arm32_emit_u32(c, 0xE128F000u | (uint32_t)rm);
}
static void helper(ZeroCCCompiler *c, const char *name) {
    if (text(c)) fprintf(text(c), "\tbl\t%s\n", name);
    else aarch32_emit_call(c, name);
}

/* ------------------------------------------------------------------ */
/* Save the registers the expansion uses and point lr at the area.     */
static void enter(ZeroCCCompiler *c) {
    uint32_t down = (uint32_t)(c->lowering.soft_fp_base + SF_AREA);
    push(c, SF_SAVED);
    movw(c, false, LR, down & 0xFFFFu);
    if (down >> 16) movw(c, true, LR, down >> 16);
    sub_reg(c, LR, R11, LR);
}
static void leave(ZeroCCCompiler *c) { pop(c, SF_SAVED); }

/* rd = the value core register reg held before enter(). */
static void original(ZeroCCCompiler *c, int rd, int reg) {
    if (reg == SP) add_imm(c, rd, SP, SF_SAVED_BYTES);
    else if (reg == IP) ldr(c, rd, SP, SF_AT_R12);
    else if (reg == LR) ldr(c, rd, SP, SF_AT_LR);
    else if (reg != rd) mov(c, rd, reg);
}

static void copy_words(ZeroCCCompiler *c, int from, int from_off, int to, int to_off,
                       unsigned words) {
    /* Both words are read first: the two ranges can overlap. */
    ldr(c, R0, from, from_off);
    if (words == 2) ldr(c, R1, from, from_off + 4);
    str(c, R0, to, to_off);
    if (words == 2) str(c, R1, to, to_off + 4);
}

/* Helper calls: flags and the unaligned sp are parked, sp is made 8-byte
 * aligned (AAPCS) and r4, which the callee preserves, holds the area. */
static void call_begin(ZeroCCCompiler *c) {
    flags_to(c, R0);
    mov(c, R4, SP);
    mov(c, IP, SP);
    if (text(c)) fprintf(text(c), "\tbic\tr12, r12, #7\n");
    else arm32_emit_u32(c, 0xE3CCC007u);
    mov(c, SP, IP);
    push(c, (1u << R0) | (1u << R4));
    mov(c, R4, LR);
}
static void call_end(ZeroCCCompiler *c) {
    pop(c, (1u << R0) | (1u << R4));
    flags_from(c, R0);
    mov(c, SP, R4);
}
static void args(ZeroCCCompiler *c, unsigned lhs, unsigned rhs, unsigned words) {
    ldr(c, R0, R4, 4 * (int)lhs);
    if (words == 2) ldr(c, R1, R4, 4 * (int)lhs + 4);
    ldr(c, words == 2 ? R2 : R1, R4, 4 * (int)rhs);
    if (words == 2) ldr(c, R3, R4, 4 * (int)rhs + 4);
}
static void arg(ZeroCCCompiler *c, unsigned src, unsigned words) {
    ldr(c, R0, R4, 4 * (int)src);
    if (words == 2) ldr(c, R1, R4, 4 * (int)src + 4);
}
static void result(ZeroCCCompiler *c, unsigned dst, unsigned words) {
    str(c, R0, R4, 4 * (int)dst);
    if (words == 2) str(c, R1, R4, 4 * (int)dst + 4);
}

/* NZCV as VFP's compare sets it: gt C, lt N, eq ZC, unordered CV. The
 * __aeabi comparisons return 1 or 0, and 0 for unordered operands. */
static void compare(ZeroCCCompiler *c, const A32SoftOp *op) {
    static const char *const names[2][3] = {
        {"__aeabi_fcmpun", "__aeabi_fcmpeq", "__aeabi_fcmplt"},
        {"__aeabi_dcmpun", "__aeabi_dcmpeq", "__aeabi_dcmplt"}};
    unsigned w = op->words;
    call_begin(c);
    args(c, op->dst, op->rhs, w);
    helper(c, names[w - 1][0]);
    str(c, R0, R4, SF_TMP);
    args(c, op->dst, op->rhs, w);
    helper(c, names[w - 1][1]);
    str(c, R0, R4, SF_FPSCR);
    args(c, op->dst, op->rhs, w);
    helper(c, names[w - 1][2]);
    ldr(c, R1, R4, SF_TMP);
    ldr(c, R2, R4, SF_FPSCR);
    set_flag_word(c, SF_AL, R3, F_GT);
    cmp_zero(c, R0);
    set_flag_word(c, SF_NE, R3, F_N);
    cmp_zero(c, R2);
    set_flag_word(c, SF_NE, R3, F_EQ);
    cmp_zero(c, R1);
    set_flag_word(c, SF_NE, R3, F_UN);
    str(c, R3, R4, SF_FPSCR);
    call_end(c);
}

static void convert(ZeroCCCompiler *c, const A32SoftOp *op) {
    const char *name;
    unsigned in = 1, out = 1;
    switch (op->kind) {
    case A32SF_F2D: name = "__aeabi_f2d"; out = 2; break;
    case A32SF_D2F: name = "__aeabi_d2f"; in = 2; break;
    case A32SF_I2D: name = op->uns ? "__aeabi_ui2d" : "__aeabi_i2d"; out = 2; break;
    case A32SF_I2F: name = op->uns ? "__aeabi_ui2f" : "__aeabi_i2f"; break;
    case A32SF_D2I: name = op->uns ? "__aeabi_d2uiz" : "__aeabi_d2iz"; in = 2; break;
    default:        name = op->uns ? "__aeabi_f2uiz" : "__aeabi_f2iz"; break;
    }
    call_begin(c);
    arg(c, op->rhs, in);
    helper(c, name);
    result(c, op->dst, out);
    call_end(c);
}

static void arithmetic(ZeroCCCompiler *c, const A32SoftOp *op) {
    static const char *const names[2][4] = {
        {"__aeabi_fadd", "__aeabi_fsub", "__aeabi_fmul", "__aeabi_fdiv"},
        {"__aeabi_dadd", "__aeabi_dsub", "__aeabi_dmul", "__aeabi_ddiv"}};
    call_begin(c);
    args(c, op->lhs, op->rhs, op->words);
    helper(c, names[op->words - 1][op->kind - A32SF_ADD]);
    result(c, op->dst, op->words);
    call_end(c);
}

static bool in_bank(const A32SoftOp *op) {
    /* Every word index an op names must lie in s0..s31 (d0..d15). */
    return op->dst + op->words <= SF_WORDS && op->lhs + op->words <= SF_WORDS + 16 &&
           op->rhs + op->words <= SF_WORDS + 16;
}

static void expand(ZeroCCCompiler *c, const A32SoftOp *op) {
    if (op->kind == A32SF_UNSUPPORTED) {
        fail(c, "does not handle one of the floating instructions it needs");
        return;
    }
    if (!c->lowering.soft_fp_base) { fail(c, "cannot use floating registers here"); return; }
    if (op->kind == A32SF_SAVE_D15) add_imm(c, SP, SP, -8);
    enter(c);
    switch (op->kind) {
    case A32SF_LOAD:
    case A32SF_STORE: {
        if (op->core == PC || op->dst + op->words > SF_WORDS) {
            fail(c, "cannot address this floating load or store");
            break;
        }
        original(c, IP, (int)op->core);
        if (op->offset) add_imm(c, IP, IP, op->offset);
        if (op->kind == A32SF_LOAD) copy_words(c, IP, 0, LR, 4 * (int)op->dst, op->words);
        else copy_words(c, LR, 4 * (int)op->dst, IP, 0, op->words);
        break;
    }
    case A32SF_SAVE_D15:
        add_imm(c, IP, SP, SF_SAVED_BYTES);
        copy_words(c, LR, 4 * 30, IP, 0, 2);
        break;
    case A32SF_RESTORE_D15:
        add_imm(c, IP, SP, SF_SAVED_BYTES);
        copy_words(c, IP, 0, LR, 4 * 30, 2);
        break;
    case A32SF_FROM_CORE:
        original(c, R0, (int)op->core);
        str(c, R0, LR, 4 * (int)op->dst);
        break;
    case A32SF_TO_CORE:
        /* vmov core, sN: dst holds the s index, core the destination. */
        if (op->core == SP || op->core == PC) { fail(c, "cannot move into this register"); break; }
        ldr(c, R0, LR, 4 * (int)op->dst);
        if (op->core <= R4) str(c, R0, SP, 4 * (int)op->core);
        else if (op->core == IP) str(c, R0, SP, SF_AT_R12);
        else if (op->core == LR) str(c, R0, SP, SF_AT_LR);
        else mov(c, (int)op->core, R0);
        break;
    case A32SF_COPY:
    case A32SF_NEG:
    case A32SF_ABS:
        if (!in_bank(op)) { fail(c, "only has registers d0 to d15"); break; }
        ldr(c, R0, LR, 4 * (int)op->rhs);
        if (op->words == 2) ldr(c, R1, LR, 4 * (int)op->rhs + 4);
        if (op->kind != A32SF_COPY)
            sign_bit(c, op->kind == A32SF_NEG, op->words == 2 ? R1 : R0);
        str(c, R0, LR, 4 * (int)op->dst);
        if (op->words == 2) str(c, R1, LR, 4 * (int)op->dst + 4);
        break;
    case A32SF_ADD: case A32SF_SUB: case A32SF_MUL: case A32SF_DIV:
        if (!in_bank(op)) { fail(c, "only has registers d0 to d15"); break; }
        arithmetic(c, op);
        break;
    case A32SF_CMP:
        compare(c, op);
        break;
    case A32SF_SET_NZCV:
        ldr(c, R0, LR, SF_FPSCR);
        flags_from(c, R0);
        break;
    case A32SF_F2D: case A32SF_D2F: case A32SF_I2D: case A32SF_I2F:
    case A32SF_D2I: case A32SF_F2I:
        convert(c, op);
        break;
    default:
        fail(c, "does not handle one of the floating instructions it needs");
        break;
    }
    leave(c);
    if (op->kind == A32SF_RESTORE_D15) add_imm(c, SP, SP, 8);
}

bool zc_a32_softfp_insn(ZeroCCCompiler *c, uint32_t insn) {
    if (!zc_a32_softfp(c)) return false;
    A32SoftOp op = a32sf_decode(insn);
    if (op.kind == A32SF_NOT_FP) return false;
    expand(c, &op);
    return true;
}

/* ------------------------------------------------------------------ */
/* Assembly: parse the spellings the AArch32 text emitters write.      */
static int core_reg(const char *s) {
    for (int i = 0; i < 16; i++)
        if (strcmp(rname[i], s) == 0) return i;
    if (strcmp(s, "ip") == 0) return IP;
    if (strcmp(s, "fp") == 0) return R11;
    return -1;
}
/* "s5" or "d7" to a first s-word index and width. */
static bool fp_reg(const char *s, unsigned *word, unsigned *words) {
    if ((s[0] != 's' && s[0] != 'd') || !isdigit((unsigned char)s[1])) return false;
    unsigned n = (unsigned)atoi(s + 1);
    *words = s[0] == 'd' ? 2 : 1;
    *word = n * *words;
    return *word + *words <= SF_WORDS;
}

static bool parse_op(const char *m, char a[3][24], int n, const char *line, A32SoftOp *op) {
    unsigned w1 = 0, w2 = 0, w3 = 0;
    bool load = !strcmp(m, "fldd") || !strcmp(m, "flds") || !strcmp(m, "vldr");
    if (load || !strcmp(m, "fstd") || !strcmp(m, "fsts") || !strcmp(m, "vstr")) {
        const char *open = strchr(line, '[');
        char base[8];
        int off = 0;
        if (n < 2 || !open || !fp_reg(a[0], &op->dst, &op->words)) return false;
        if (sscanf(open, "[%7[a-z0-9], #%d]", base, &off) < 1) return false;
        int reg = core_reg(base);
        if (reg < 0) return false;
        op->kind = load ? A32SF_LOAD : A32SF_STORE;
        op->core = (unsigned)reg;
        op->offset = off;
        return true;
    }
    if (!strcmp(m, "vpush") || !strcmp(m, "vpop")) {
        if (strstr(line, "{d15}") == NULL) return false;
        op->kind = m[2] == 'u' ? A32SF_SAVE_D15 : A32SF_RESTORE_D15;
        return true;
    }
    if (!strcmp(m, "vmrs")) {
        op->kind = A32SF_SET_NZCV;
        return true;
    }
    if (n >= 2 && (!strcmp(m, "vmov") || !strcmp(m, "fcpyd"))) {
        int src = core_reg(a[1]), dst = core_reg(a[0]);
        if (n == 2 && src >= 0 && fp_reg(a[0], &w1, &w2) && w2 == 1) {
            op->kind = A32SF_FROM_CORE; op->dst = w1; op->core = (unsigned)src; op->words = 1;
            return true;
        }
        if (n == 2 && dst >= 0 && fp_reg(a[1], &w1, &w2) && w2 == 1) {
            op->kind = A32SF_TO_CORE; op->dst = w1; op->core = (unsigned)dst; op->words = 1;
            return true;
        }
        if (n != 2 || !fp_reg(a[0], &op->dst, &op->words) || !fp_reg(a[1], &op->rhs, &w3))
            return false;
        op->kind = A32SF_COPY;
        return op->words == w3;
    }
    static const struct { const char *m; int kind; } three[] = {
        {"faddd", A32SF_ADD}, {"fsubd", A32SF_SUB}, {"fmuld", A32SF_MUL}, {"fdivd", A32SF_DIV},
        {"vadd.f64", A32SF_ADD}, {"vsub.f64", A32SF_SUB}, {"vmul.f64", A32SF_MUL},
        {"vdiv.f64", A32SF_DIV}, {"vadd.f32", A32SF_ADD}, {"vsub.f32", A32SF_SUB},
        {"vmul.f32", A32SF_MUL}, {"vdiv.f32", A32SF_DIV}};
    for (size_t i = 0; i < sizeof three / sizeof three[0]; i++) {
        if (strcmp(m, three[i].m) != 0) continue;
        op->kind = three[i].kind;
        return n == 3 && fp_reg(a[0], &op->dst, &op->words) &&
               fp_reg(a[1], &op->lhs, &w2) && fp_reg(a[2], &op->rhs, &w3);
    }
    if (n != 2 || !fp_reg(a[0], &w1, &w2) || !fp_reg(a[1], &op->rhs, &w3)) return false;
    op->dst = w1;
    op->words = w2;
    if (!strcmp(m, "fcmpd") || !strcmp(m, "vcmp.f64") || !strcmp(m, "vcmp.f32"))
        op->kind = A32SF_CMP;
    else if (!strcmp(m, "fnegd") || !strcmp(m, "vneg.f64") || !strcmp(m, "vneg.f32"))
        op->kind = A32SF_NEG;
    else if (!strcmp(m, "fabsd") || !strcmp(m, "vabs.f64") || !strcmp(m, "vabs.f32"))
        op->kind = A32SF_ABS;
    else if (!strcmp(m, "vcvt.f64.f32")) op->kind = A32SF_F2D;
    else if (!strcmp(m, "vcvt.f32.f64")) op->kind = A32SF_D2F;
    else if (!strcmp(m, "vcvt.f64.s32")) op->kind = A32SF_I2D;
    else if (!strcmp(m, "vcvt.f64.u32")) { op->kind = A32SF_I2D; op->uns = 1; }
    else if (!strcmp(m, "vcvt.f32.s32")) op->kind = A32SF_I2F;
    else if (!strcmp(m, "vcvt.f32.u32")) { op->kind = A32SF_I2F; op->uns = 1; }
    else if (!strcmp(m, "vcvt.s32.f64")) op->kind = A32SF_D2I;
    else if (!strcmp(m, "vcvt.u32.f64")) { op->kind = A32SF_D2I; op->uns = 1; }
    else if (!strcmp(m, "vcvt.s32.f32")) op->kind = A32SF_F2I;
    else if (!strcmp(m, "vcvt.u32.f32")) { op->kind = A32SF_F2I; op->uns = 1; }
    else return false;
    return true;
}

/* Returns false for a line that is not a VFP instruction. */
static bool rewrite_line(ZeroCCCompiler *c, const char *line) {
    char m[16] = "", a[3][24] = {"", "", ""};
    if (line[0] != '\t' || (line[1] != 'f' && line[1] != 'v')) return false;
    int n = sscanf(line, " %15s %23[^, \t\n], %23[^, \t\n], %23[^, \t\n]", m, a[0], a[1], a[2]);
    A32SoftOp op = {0};
    if (n < 2 || !parse_op(m, a, n - 1, line, &op)) op.kind = A32SF_UNSUPPORTED;
    expand(c, &op);
    return true;
}

void zc_a32_softfp_begin(ZeroCCCompiler *c, bool realign) {
    if (!zc_a32_softfp(c)) return;
    c->lowering.soft_fp_base = 0;
    c->lowering.soft_fp_failed = false;
    c->lowering.soft_fp_out = NULL;
    /* Capture every function's text, FP in the IR or not: a VFP line in a
     * function without slots must fail, as its word does on the object path. */
    if (c->asm_st.emit) {
        FILE *capture = tmpfile();
        if (!capture) { fail(c, "cannot open a temporary file"); return; }
        c->lowering.soft_fp_out = c->asm_st.out ? c->asm_st.out : stdout;
        c->asm_st.out = capture;
    }
    size_t count = ir_get_count(c);
    const Instr *buf = ir_get_buffer(c);
    bool fp = false;
    for (size_t i = 0; !fp && i < count; i++)
        fp = ir_opcode_sig((Opcode)buf[i].op).dest_class == ZC_SIGC_FP || buf[i].op == OP_FSTORE;
    if (!fp) return;
    if (realign) { fail(c, "does not support _Alignas above 16 yet"); return; }
    int base = (c->loc.stack_frame + 7) & ~7;
    if (base < BE(c)->callee_save_frame_reserve) base = BE(c)->callee_save_frame_reserve;
    c->lowering.soft_fp_base = base;
    c->loc.stack_frame = base + SF_AREA;
}

void zc_a32_softfp_end(ZeroCCCompiler *c) {
    if (!zc_a32_softfp(c) || !c->lowering.soft_fp_out) return;
    FILE *capture = c->asm_st.out;
    FILE *out = c->lowering.soft_fp_out;
    c->asm_st.out = out;
    c->lowering.soft_fp_out = NULL;
    rewind(capture);
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, capture) >= 0)
        if (!rewrite_line(c, line)) fputs(line, out);
    free(line);
    fclose(capture);
}
