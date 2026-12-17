#ifndef ZERO_CC_X86_FIB_STAGE_H
#define ZERO_CC_X86_FIB_STAGE_H

#include "zero_cc/isa/x86/x86_64_common.h"

/* Backend-private OP_CALL bit stamped after allocation, only for the
 * already-proven, single-argument Fibonacci self call. The slot now holds
 * the counter, and the emitter stages counter - 1 directly in rdi. */
#define X86_FIB_LEA_ARG 0x04

static inline int x86_fib_counter_gpr(ZeroCCCompiler *c, uint32_t t) {
    RegAllocator *ra = &c->regalloc;
    if (!zc_temp_is_user(t) || t >= 65536u) return -1;
    int ix = ra->temp_to_interval[t];
    if (ix < 0 || (size_t)ix >= ra->interval_count) return -1;
    const LiveInterval *iv = &ra->intervals[ix];
    return iv->reg_class == REG_CLASS_GPR && !iv->is_spilled &&
        (unsigned)iv->assigned_reg < 16 ? iv->assigned_reg : -1;
}

#define X86_FIB_COUNTER32 (-686)

static inline bool x86_fib_emit_counter32(ZeroCCCompiler *c, const Instr *op, int reg, FILE *out) {
    if (c->tgt.isa != ISA_X86_64 || op->imm != X86_FIB_COUNTER32 ||
        (op->op != OP_SUB && op->op != OP_CMP && !(out && op->op == OP_JCOND))) return false;
    if (out) fprintf(out, "\t%s\t$2,%%%s\n", op->op == OP_SUB ? "subl" : "cmpl", x86_reg32_name(reg));
    else {
        x86_rex(c, 0, 0, 0, (reg >> 3) & 1);
        me_emit_u8(c, 0x83);
        x86_modrm(c, 3, op->op == OP_SUB ? 5 : 7, reg);
        me_emit_u8(c, 2);
    }
    return true;
}

static inline void x86_fib_emit_arg(ZeroCCCompiler *c, const Instr *call, FILE *out) {
    int base = x86_fib_counter_gpr(c, call->temp_src1);
    if (out) fprintf(out, "\tleal\t-1(%%%s),%%edi\n", BE(c)->core.get_hw_reg_name(base));
    else {
        x86_rex(c, 0, 0, 0, (base >> 3) & 1);
        me_emit_u8(c, 0x8d);
        x86_modrm(c, 1, 7, base);
        if ((base & 7) == X86_RSP) me_emit_u8(c, 0x24); /* no index */
        me_emit_u8(c, 0xff);
    }
}

#endif
