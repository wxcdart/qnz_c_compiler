/* RV32 soft-float expansion. The assembly rewriter and the machine-code sink
 * both decode into SfOp and share expand(), so the two outputs cannot drift. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_opcode_sig.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv32_softfp.h"

enum {
    SF_NONE, SF_FLW, SF_FLD, SF_FSW, SF_FSD, SF_MV, SF_NEG, SF_ABS, SF_MVXW,
    SF_ADD, SF_SUB, SF_MUL, SF_DIV, SF_EQ, SF_LT, SF_LE,
    SF_S2D, SF_D2S, SF_W2D, SF_WU2D, SF_D2W, SF_D2WU
};

typedef struct { int kind, rd, rs1, rs2, off; } SfOp;

enum { X0, RA, SP, S0 = 8, A0 = 10, A1, A2, A3, T5 = 30, T6 = 31 };
enum { SF_SLOTS = 32 * 8, SF_SAVES = 16 * 4, SF_AREA = SF_SLOTS + SF_SAVES };
/* Below the s0-s11 save area (96 bytes), above the first local. */
enum { SF_PARK = 96 + 8, SF_PARK_BYTES = 16 };

static const char *const xname[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2", "s0", "s1", "a0", "a1",
    "a2", "a3", "a4", "a5", "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"};
static const char *const fname[32] = {
    "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "fs0", "fs1", "fa0",
    "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7", "fs2", "fs3", "fs4", "fs5",
    "fs6", "fs7", "fs8", "fs9", "fs10", "fs11", "ft8", "ft9", "ft10", "ft11"};
/* Caller-saved integer registers: ra, t0-t2, a0-a7, t3-t6. */
static const int saved[16] = {1, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

bool zc_rv32_softfp(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_RISCV32 && c->tgt.no_fpu && c->tgt.soft_float_ok;
}

static void fail(ZeroCCCompiler *c, const char *what) {
    if (c->lowering.soft_fp_failed) return;
    c->lowering.soft_fp_failed = true;
    const ZeroCCFunction *fn = &c->syms.functions[c->lowering.current_func_idx];
    diag_report_error_at_token(c, "function '%s': soft float %s ('%s')",
                               fn->name, what, c->tgt.no_fpu);
}

/* Integer instruction sinks. */
static void itype(ZeroCCCompiler *c, const char *m, int rd, int rs, int imm, int f3, int op) {
    if (!c->asm_st.emit) {
        riscv_emit_u32(c, rv64_I(rd, rs, f3, (int16_t)imm, op));
        return;
    }
    FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
    if (op == 0x03) fprintf(o, "\t%s\t%s, %d(%s)\n", m, xname[rd], imm, xname[rs]);
    else fprintf(o, "\t%s\t%s, %s, %d\n", m, xname[rd], xname[rs], imm);
}
static void addi(ZeroCCCompiler *c, int rd, int rs, int imm) { itype(c, "addi", rd, rs, imm, 0, 0x13); }
static void store_near(ZeroCCCompiler *c, int src, int imm, int base) {
    if (!c->asm_st.emit) {
        riscv_emit_u32(c, rv64_S(base, src, 2, (int16_t)imm, 0x23));
        return;
    }
    FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
    fprintf(o, "\tsw\t%s, %d(%s)\n", xname[src], imm, xname[base]);
}
/* Slots sit below the locals, so a large frame puts them out of the 12-bit
 * offset range. Leaves the upper part of the address in reg and returns the
 * rest of the offset. */
static int far_base(ZeroCCCompiler *c, int reg, int imm, int base) {
    uint32_t hi = ((uint32_t)imm + 0x800u) >> 12;
    int lo = (int)((uint32_t)imm - (hi << 12));
    if (!c->asm_st.emit) {
        riscv_emit_u32(c, (hi << 12) | ((uint32_t)reg << 7) | 0x37u);   /* lui reg */
        riscv_emit_u32(c, rv64_R(reg, reg, base, 0, 0));                /* add */
    } else {
        FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
        fprintf(o, "\tlui\t%s, 0x%x\n\tadd\t%s, %s, %s\n", xname[reg],
                (unsigned)(hi & 0xfffffu), xname[reg], xname[reg], xname[base]);
    }
    return lo;
}
/* A load builds the address in its own destination. */
static void lw(ZeroCCCompiler *c, int rd, int imm, int base) {
    if (imm >= -2048) { itype(c, "lw", rd, base, imm, 2, 0x03); return; }
    int lo = far_base(c, rd, imm, base);
    itype(c, "lw", rd, rd, lo, 2, 0x03);
}
/* A far store borrows t6 (t5 when storing t6) and parks its value in the
 * spare word zc_rv32_softfp_select reserves near s0. */
static void sw(ZeroCCCompiler *c, int src, int imm, int base) {
    if (imm >= -2048) { store_near(c, src, imm, base); return; }
    int tmp = src == T6 ? T5 : T6;
    int park = -SF_PARK;
    store_near(c, tmp, park, base);
    int lo = far_base(c, tmp, imm, base);
    store_near(c, src, lo, tmp);
    lw(c, tmp, park, base);
}
/* flip the sign bit of t5, clobbering t6 */
static void negate_t5(ZeroCCCompiler *c) {
    if (!c->asm_st.emit) {
        riscv_emit_u32(c, 0x80000000u | (T6 << 7) | 0x37u);   /* lui t6, 0x80000 */
        riscv_emit_u32(c, rv64_R(T5, T5, T6, 4, 0));          /* xor t5, t5, t6 */
        return;
    }
    FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
    fprintf(o, "\tlui\tt6, 0x80000\n\txor\tt5, t5, t6\n");
}
static void clear_sign_t5(ZeroCCCompiler *c) {
    if (!c->asm_st.emit) {
        riscv_emit_u32(c, rv64_I(T5, T5, 1, 1, 0x13));        /* slli */
        riscv_emit_u32(c, rv64_I(T5, T5, 5, 1, 0x13));        /* srli */
        return;
    }
    FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
    fprintf(o, "\tslli\tt5, t5, 1\n\tsrli\tt5, t5, 1\n");
}
static void call(ZeroCCCompiler *c, const char *helper) {
    if (!c->asm_st.emit) {
        c->lowering.soft_fp_in_helper = true;
        riscv64_emit_call(c, helper);
        c->lowering.soft_fp_in_helper = false;
        return;
    }
    FILE *o = c->asm_st.out ? c->asm_st.out : stdout;
    fprintf(o, "\tcall\t%s\n", helper);
}

static int slot(const ZeroCCCompiler *c, int f, int half) {
    return -(c->lowering.soft_fp_base + 8 * (f + 1)) + 4 * half;
}
static int save_slot(const ZeroCCCompiler *c, int i) {
    return -(c->lowering.soft_fp_base + SF_SLOTS + 4 * (i + 1));
}
static void save_all(ZeroCCCompiler *c) {
    for (int i = 0; i < 16; i++) sw(c, saved[i], save_slot(c, i), S0);
}
static void restore_all(ZeroCCCompiler *c, int keep) {
    for (int i = 0; i < 16; i++)
        if (saved[i] != keep) lw(c, saved[i], save_slot(c, i), S0);
}
static void scratch(ZeroCCCompiler *c, bool restore) {
    for (int i = 14; i < 16; i++) {          /* t5, t6 */
        if (restore) lw(c, saved[i], save_slot(c, i), S0);
        else sw(c, saved[i], save_slot(c, i), S0);
    }
}
static void arg_pair(ZeroCCCompiler *c, int f, int reg) {
    lw(c, reg, slot(c, f, 0), S0);
    lw(c, reg + 1, slot(c, f, 1), S0);
}
static void result_pair(ZeroCCCompiler *c, int f, bool single) {
    sw(c, A0, slot(c, f, 0), S0);
    if (single) addi(c, A1, X0, -1);         /* NaN-box a float */
    sw(c, A1, slot(c, f, 1), S0);
}
/* The soft convention passes no arguments in fa registers. fa0 stands for the
 * a0/a1 result pair; fa4 and fa5 are backend scratches; any other fa register
 * means a hard-float rule is still in use. */
static bool abi_reg(int f) { return f >= 11 && f <= 17 && f != 14 && f != 15; }

void zc_rv32_softfp_select(ZeroCCCompiler *c) {
    if (!zc_rv32_softfp(c)) return;
    static ZeroCCISABackend backend;
    static ISACallingConvention conv;
    backend = *c->tgt.isa_backend;
    conv = *backend.conv;
    conv.fp_arg_reg_count = 0;
    backend.callee_save_frame_reserve += SF_PARK_BYTES;
    backend.conv = &conv;
    c->tgt.isa_backend = &backend;
}

/* A callee returns floating values in a0/a1: keep them as fa0's slot. */
static void capture_result(ZeroCCCompiler *c) {
    sw(c, A0, slot(c, 10, 0), S0);
    sw(c, A1, slot(c, 10, 1), S0);
}

void zc_rv32_softfp_after_call(ZeroCCCompiler *c) {
    if (c->asm_st.emit || !c->lowering.soft_fp_base || c->lowering.soft_fp_in_helper) return;
    capture_result(c);
}

static void expand_op(ZeroCCCompiler *c, const SfOp *op);

static void expand(ZeroCCCompiler *c, const SfOp *op) {
    expand_op(c, op);
    bool writes_fp = op->kind != SF_NONE && op->kind != SF_FSW && op->kind != SF_FSD &&
                     op->kind != SF_MVXW && !(op->kind >= SF_EQ && op->kind <= SF_LE) &&
                     op->kind != SF_D2W && op->kind != SF_D2WU;
    if (writes_fp && op->rd == 10 && c->lowering.soft_fp_base) {
        lw(c, A0, slot(c, 10, 0), S0);
        lw(c, A1, slot(c, 10, 1), S0);
    }
}

static void expand_op(ZeroCCCompiler *c, const SfOp *op) {
    static const char *const arith[] = {"__adddf3", "__subdf3", "__muldf3", "__divdf3"};
    static const char *const compare[] = {"__eqdf2", "__ltdf2", "__ledf2"};
    int k = op->kind;
    bool rd_fp = k != SF_FSW && k != SF_FSD && k != SF_MVXW && !(k >= SF_EQ && k <= SF_LE) &&
                 k != SF_D2W && k != SF_D2WU;
    bool rs1_fp = k == SF_MV || k == SF_NEG || k == SF_ABS || k == SF_MVXW ||
                  (k >= SF_ADD && k <= SF_D2S) || k == SF_D2W || k == SF_D2WU;
    bool rs2_fp = k == SF_FSW || k == SF_FSD || (k >= SF_ADD && k <= SF_LE);
    if (!c->lowering.soft_fp_base) { fail(c, "cannot use floating registers here"); return; }
    if ((rd_fp && abi_reg(op->rd)) || (rs1_fp && abi_reg(op->rs1)) || (rs2_fp && abi_reg(op->rs2))) {
        fail(c, "cannot pass this value in floating registers yet");
        return;
    }
    switch (k) {
    case SF_FLW: case SF_FLD:
        scratch(c, false);
        addi(c, T6, op->rs1, op->off);
        lw(c, T5, 0, T6);
        sw(c, T5, slot(c, op->rd, 0), S0);
        if (k == SF_FLD) lw(c, T5, 4, T6);
        else addi(c, T5, X0, -1);
        sw(c, T5, slot(c, op->rd, 1), S0);
        scratch(c, true);
        break;
    case SF_FSW: case SF_FSD:
        scratch(c, false);
        addi(c, T6, op->rs1, op->off);
        lw(c, T5, slot(c, op->rs2, 0), S0);
        sw(c, T5, 0, T6);
        if (k == SF_FSD) {
            lw(c, T5, slot(c, op->rs2, 1), S0);
            sw(c, T5, 4, T6);
        }
        scratch(c, true);
        break;
    case SF_MV: case SF_NEG: case SF_ABS:
        scratch(c, false);
        lw(c, T5, slot(c, op->rs1, 0), S0);
        sw(c, T5, slot(c, op->rd, 0), S0);
        lw(c, T5, slot(c, op->rs1, 1), S0);
        if (k == SF_NEG) negate_t5(c);
        if (k == SF_ABS) clear_sign_t5(c);
        sw(c, T5, slot(c, op->rd, 1), S0);
        scratch(c, true);
        break;
    case SF_MVXW:
        lw(c, op->rd, slot(c, op->rs1, 0), S0);
        break;
    case SF_ADD: case SF_SUB: case SF_MUL: case SF_DIV:
        save_all(c);
        arg_pair(c, op->rs1, A0);
        arg_pair(c, op->rs2, A2);
        call(c, arith[k - SF_ADD]);
        result_pair(c, op->rd, false);
        restore_all(c, X0);
        break;
    case SF_EQ: case SF_LT: case SF_LE:
        save_all(c);
        arg_pair(c, op->rs1, A0);
        arg_pair(c, op->rs2, A2);
        call(c, compare[k - SF_EQ]);
        if (k == SF_EQ) itype(c, "sltiu", A0, A0, 1, 3, 0x13);
        else itype(c, "slti", A0, A0, k == SF_LE ? 1 : 0, 2, 0x13);
        addi(c, op->rd, A0, 0);
        restore_all(c, op->rd);
        break;
    case SF_S2D:
        save_all(c);
        lw(c, A0, slot(c, op->rs1, 0), S0);
        call(c, "__extendsfdf2");
        result_pair(c, op->rd, false);
        restore_all(c, X0);
        break;
    case SF_D2S:
        save_all(c);
        arg_pair(c, op->rs1, A0);
        call(c, "__truncdfsf2");
        result_pair(c, op->rd, true);
        restore_all(c, X0);
        break;
    case SF_W2D: case SF_WU2D:
        save_all(c);
        addi(c, A0, op->rs1, 0);
        call(c, k == SF_W2D ? "__floatsidf" : "__floatunsidf");
        result_pair(c, op->rd, false);
        restore_all(c, X0);
        break;
    case SF_D2W: case SF_D2WU:
        save_all(c);
        arg_pair(c, op->rs1, A0);
        call(c, k == SF_D2W ? "__fixdfsi" : "__fixunsdfsi");
        addi(c, op->rd, A0, 0);
        restore_all(c, op->rd);
        break;
    default:
        fail(c, "does not handle one of the floating instructions it needs");
        break;
    }
}

bool zc_rv32_softfp_insn(ZeroCCCompiler *c, uint32_t insn) {
    if (!zc_rv32_softfp(c)) return false;
    unsigned opc = insn & 0x7F, f3 = (insn >> 12) & 7, f7 = insn >> 25;
    SfOp op = {SF_NONE, (int)((insn >> 7) & 31), (int)((insn >> 15) & 31), (int)((insn >> 20) & 31), 0};
    if (opc == 0x07 && (f3 == 2 || f3 == 3)) {
        op.kind = f3 == 2 ? SF_FLW : SF_FLD;
        op.off = (int32_t)insn >> 20;
    } else if (opc == 0x27 && (f3 == 2 || f3 == 3)) {
        op.kind = f3 == 2 ? SF_FSW : SF_FSD;
        op.off = (((int32_t)insn >> 25) * 32) | op.rd;
    } else if (opc == 0x53) {
        bool same = op.rs1 == op.rs2;
        switch (f7) {
        case 0x01: op.kind = SF_ADD; break;
        case 0x05: op.kind = SF_SUB; break;
        case 0x09: op.kind = SF_MUL; break;
        case 0x0D: op.kind = SF_DIV; break;
        case 0x11: if (same) op.kind = f3 == 0 ? SF_MV : f3 == 1 ? SF_NEG : f3 == 2 ? SF_ABS : SF_NONE; break;
        case 0x20: op.kind = SF_D2S; break;
        case 0x21: op.kind = SF_S2D; break;
        case 0x51: op.kind = f3 == 2 ? SF_EQ : f3 == 1 ? SF_LT : f3 == 0 ? SF_LE : SF_NONE; break;
        case 0x61: if (f3 == 1 && op.rs2 < 2) op.kind = op.rs2 ? SF_D2WU : SF_D2W; break;
        case 0x69: if (op.rs2 < 2) op.kind = op.rs2 ? SF_WU2D : SF_W2D; break;
        case 0x70: if (f3 == 0) op.kind = SF_MVXW; break;
        default: break;
        }
    } else if (opc != 0x43 && opc != 0x47 && opc != 0x4B && opc != 0x4F) {
        return false;
    }
    expand(c, &op);
    return true;
}

static int reg_index(const char *const *names, const char *s) {
    for (int i = 0; i < 32; i++)
        if (strcmp(names[i], s) == 0) return i;
    return -1;
}

/* "12(s0)" */
static bool mem_operand(const char *s, SfOp *op) {
    char base[8];
    if (sscanf(s, "%d(%7[a-z0-9])", &op->off, base) != 2) return false;
    op->rs1 = reg_index(xname, base);
    return op->rs1 >= 0;
}

/* Returns false for a line that is not an FP instruction. */
static bool rewrite_line(ZeroCCCompiler *c, const char *line) {
    static const struct { const char *m; int kind; const char *form; } table[] = {
        {"flw", SF_FLW, "fm"}, {"fld", SF_FLD, "fm"}, {"fsw", SF_FSW, "sm"}, {"fsd", SF_FSD, "sm"},
        {"fmv.d", SF_MV, "ff"}, {"fneg.d", SF_NEG, "ff"}, {"fabs.d", SF_ABS, "ff"},
        {"fmv.x.w", SF_MVXW, "xf"}, {"fadd.d", SF_ADD, "fff"}, {"fsub.d", SF_SUB, "fff"},
        {"fmul.d", SF_MUL, "fff"}, {"fdiv.d", SF_DIV, "fff"}, {"feq.d", SF_EQ, "xff"},
        {"flt.d", SF_LT, "xff"}, {"fle.d", SF_LE, "xff"}, {"fcvt.d.s", SF_S2D, "ff"},
        {"fcvt.s.d", SF_D2S, "ff"}, {"fcvt.d.w", SF_W2D, "fx"}, {"fcvt.d.wu", SF_WU2D, "fx"},
        {"fcvt.w.d", SF_D2W, "xf"}, {"fcvt.wu.d", SF_D2WU, "xf"},
    };
    char m[16] = "", a[3][32] = {"", "", ""};
    if (line[0] != '\t' || line[1] != 'f') return false;
    int n = sscanf(line, " %15s %31[^, \t\n], %31[^, \t\n], %31[^, \t\n]", m, a[0], a[1], a[2]);
    if (n < 2 || strncmp(m, "fence", 5) == 0) return false;
    SfOp op = {SF_NONE, 0, 0, 0, 0};
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (strcmp(m, table[i].m) != 0) continue;
        const char *form = table[i].form;
        op.kind = table[i].kind;
        bool ok;
        if (strcmp(form, "fm") == 0) {
            op.rd = reg_index(fname, a[0]);
            ok = op.rd >= 0 && mem_operand(a[1], &op);
        } else if (strcmp(form, "sm") == 0) {
            op.rs2 = reg_index(fname, a[0]);
            ok = op.rs2 >= 0 && mem_operand(a[1], &op);
        } else {
            op.rd = reg_index(form[0] == 'f' ? fname : xname, a[0]);
            op.rs1 = reg_index(form[1] == 'f' ? fname : xname, a[1]);
            if (form[2]) op.rs2 = reg_index(fname, a[2]);
            ok = op.rd >= 0 && op.rs1 >= 0 && op.rs2 >= 0;
        }
        if (!ok) op.kind = SF_NONE;
        break;
    }
    expand(c, &op);
    return true;
}

void zc_rv32_softfp_begin(ZeroCCCompiler *c, bool realign) {
    c->lowering.soft_fp_base = 0;
    c->lowering.soft_fp_failed = false;
    if (!zc_rv32_softfp(c)) return;
    size_t count = ir_get_count(c);
    const Instr *buf = ir_get_buffer(c);
    const ZeroCCFunction *fn = &c->syms.functions[c->lowering.current_func_idx];
    bool fp = zero_cc_type_is_floating(&fn->return_type);
    for (size_t i = 0; !fp && i < fn->param_count; i++)
        fp = zero_cc_type_is_floating(&fn->param_types[i]);
    for (size_t i = 0; !fp && i < count; i++)
        fp = ir_opcode_sig((Opcode)buf[i].op).dest_class == ZC_SIGC_FP || buf[i].op == OP_FSTORE;
    if (!fp) return;
    int base = (c->loc.stack_frame + 7) & ~7;
    if (base < BE(c)->callee_save_frame_reserve) base = BE(c)->callee_save_frame_reserve;
    if (realign) { fail(c, "does not support _Alignas above 16 yet"); return; }
    c->lowering.soft_fp_base = base;
    c->loc.stack_frame = base + SF_AREA;
    c->out.soft_fp_used = true;
    if (c->asm_st.emit) {
        FILE *capture = tmpfile();
        if (!capture) { fail(c, "cannot open a temporary file"); return; }
        c->lowering.soft_fp_out = c->asm_st.out;
        c->asm_st.out = capture;
    }
}

void zc_rv32_softfp_end(ZeroCCCompiler *c) {
    if (!zc_rv32_softfp(c) || !c->lowering.soft_fp_base || !c->asm_st.emit) return;
    FILE *capture = c->asm_st.out;
    c->asm_st.out = c->lowering.soft_fp_out;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    rewind(capture);
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, capture) >= 0) {
        if (rewrite_line(c, line)) continue;
        fputs(line, out);
        if (strncmp(line, "\tcall\t", 6) == 0 || strncmp(line, "\tjalr\t", 6) == 0)
            capture_result(c);
    }
    free(line);
    fclose(capture);
}
