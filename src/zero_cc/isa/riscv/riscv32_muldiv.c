/* RV32 without M: every mul/div/rem word becomes a call to the libgcc helper
 * of the same meaning. The machine-code sink and the assembly rewriter share
 * expand(), so the two outputs cannot drift. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv32_muldiv.h"

enum { MD_RA = 1, MD_SP = 2, MD_A0 = 10, MD_A1, MD_A2, MD_A3 };
/* 16 caller-saved registers and two operand words, 16-byte aligned. */
enum { MD_FRAME = 80, MD_LHS = 64, MD_RHS = 68 };
static const int md_saved[16] = {1, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

static const char *const md_name[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2", "s0", "s1", "a0", "a1",
    "a2", "a3", "a4", "a5", "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"};
/* Indexed by funct3. The high-half forms multiply 64-bit extensions. */
static const char *const md_op[8] = {"mul", "mulh", "mulhsu", "mulhu",
                                     "div", "divu", "rem", "remu"};
static const char *const md_helper[8] = {"__mulsi3", "__muldi3", "__muldi3", "__muldi3",
                                         "__divsi3", "__udivsi3", "__modsi3", "__umodsi3"};

static FILE *md_out(const ZeroCCCompiler *c) {
    return c->asm_st.out ? c->asm_st.out : stdout;
}
static void md_lw(ZeroCCCompiler *c, int rd, int off) {
    if (!c->asm_st.emit) riscv_emit_u32(c, rv64_I(rd, MD_SP, 2, (int16_t)off, 0x03));
    else fprintf(md_out(c), "\tlw\t%s, %d(sp)\n", md_name[rd], off);
}
static void md_sw(ZeroCCCompiler *c, int src, int off) {
    if (!c->asm_st.emit) riscv_emit_u32(c, rv64_S(MD_SP, src, 2, (int16_t)off, 0x23));
    else fprintf(md_out(c), "\tsw\t%s, %d(sp)\n", md_name[src], off);
}
static void md_addi(ZeroCCCompiler *c, int rd, int rs, int imm) {
    if (!c->asm_st.emit) riscv_emit_u32(c, rv64_I(rd, rs, 0, (int16_t)imm, 0x13));
    else fprintf(md_out(c), "\taddi\t%s, %s, %d\n", md_name[rd], md_name[rs], imm);
}
static void md_sign(ZeroCCCompiler *c, int rd, int rs) {
    if (!c->asm_st.emit) riscv_emit_u32(c, rv64_I(rd, rs, 5, 31 | 0x400, 0x13));
    else fprintf(md_out(c), "\tsrai\t%s, %s, 31\n", md_name[rd], md_name[rs]);
}

static void expand(ZeroCCCompiler *c, int f3, int rd, int rs1, int rs2) {
    if (rd == 0) return;
    bool high = f3 >= 1 && f3 <= 3;
    md_addi(c, MD_SP, MD_SP, -MD_FRAME);
    for (int i = 0; i < 16; i++) md_sw(c, md_saved[i], 4 * i);
    /* Through memory: an operand may already sit in an argument register. */
    md_sw(c, rs1, MD_LHS);
    md_sw(c, rs2, MD_RHS);
    md_lw(c, MD_A0, MD_LHS);
    md_lw(c, high ? MD_A2 : MD_A1, MD_RHS);
    if (high) {
        if (f3 == 3) md_addi(c, MD_A1, 0, 0);
        else md_sign(c, MD_A1, MD_A0);
        if (f3 == 1) md_sign(c, MD_A3, MD_A2);
        else md_addi(c, MD_A3, 0, 0);
    }
    if (!c->asm_st.emit) {
        bool was = c->lowering.soft_fp_in_helper;
        c->lowering.soft_fp_in_helper = true;  /* an integer result, not a double */
        riscv64_emit_call(c, md_helper[f3]);
        c->lowering.soft_fp_in_helper = was;
    } else {
        fprintf(md_out(c), "\tcall\t%s\n", md_helper[f3]);
    }
    md_sw(c, high ? MD_A1 : MD_A0, MD_LHS);
    for (int i = 0; i < 16; i++)
        if (md_saved[i] != rd) md_lw(c, md_saved[i], 4 * i);
    md_lw(c, rd, MD_LHS);
    md_addi(c, MD_SP, MD_SP, MD_FRAME);
}

bool zc_rv32_muldiv_insn(ZeroCCCompiler *c, uint32_t insn) {
    if (c->tgt.isa != ISA_RISCV32 || (insn & 0x7F) != 0x33 || (insn >> 25) != 1) return false;
    expand(c, (int)((insn >> 12) & 7), (int)((insn >> 7) & 31),
           (int)((insn >> 15) & 31), (int)((insn >> 20) & 31));
    return true;
}

static int md_reg(const char *s) {
    for (int i = 0; i < 32; i++)
        if (strcmp(md_name[i], s) == 0) return i;
    return strcmp(s, "fp") == 0 ? 8 : -1;
}

static bool rewrite_line(ZeroCCCompiler *c, const char *line) {
    char m[8] = "", a[3][8] = {"", "", ""};
    if (line[0] != '\t' ||
        sscanf(line, " %7s %7[a-z0-9], %7[a-z0-9], %7[a-z0-9]", m, a[0], a[1], a[2]) != 4)
        return false;
    for (int f3 = 0; f3 < 8; f3++) {
        if (strcmp(m, md_op[f3]) != 0) continue;
        int rd = md_reg(a[0]), rs1 = md_reg(a[1]), rs2 = md_reg(a[2]);
        if (rd < 0 || rs1 < 0 || rs2 < 0) return false;
        expand(c, f3, rd, rs1, rs2);
        return true;
    }
    return false;
}

void zc_rv32_muldiv_begin(ZeroCCCompiler *c) {
    c->lowering.muldiv_out = NULL;
    c->lowering.muldiv_capturing = false;
    if (!c->tgt.no_muldiv || !c->asm_st.emit) return;
    FILE *capture = tmpfile();
    if (!capture) {
        diag_report_error_at_token(c, "cannot open a temporary file for RV32 without M");
        return;
    }
    c->lowering.muldiv_out = c->asm_st.out;
    c->lowering.muldiv_capturing = true;
    c->asm_st.out = capture;
}

void zc_rv32_muldiv_end(ZeroCCCompiler *c) {
    if (!c->lowering.muldiv_capturing) return;
    FILE *capture = c->asm_st.out;
    c->asm_st.out = c->lowering.muldiv_out;
    c->lowering.muldiv_capturing = false;
    rewind(capture);
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, capture) >= 0)
        if (!rewrite_line(c, line)) fputs(line, md_out(c));
    free(line);
    fclose(capture);
}
