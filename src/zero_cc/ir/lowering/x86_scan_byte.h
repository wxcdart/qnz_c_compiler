#ifndef ZERO_CC_X86_SCAN_BYTE_H
#define ZERO_CC_X86_SCAN_BYTE_H

#include "zero_cc/isa/x86/x86_64_common.h"

/* Backend-private mark for one proven adjacent load-byte / sign-extend.
 * The verifier and allocator see the original two ordinary IR operations. */
#define X86_SCAN_SIGNED_BYTE (-687)

static inline bool x86_scan_load_byte(ZeroCCCompiler *c, const Instr *op, int d, int a, FILE *out) {
    if (c->tgt.isa != ISA_X86_64 || op->op != OP_LOAD_BYTE || op->imm != X86_SCAN_SIGNED_BYTE)
        return false;
    if (out) {
        fprintf(out, "\tmovsbq\t(%%%s),%%%s\n", BE(c)->core.get_hw_reg_name(a), BE(c)->core.get_hw_reg_name(d));
    } else {
        x86_rex(c, 1, (d >> 3) & 1, 0, (a >> 3) & 1);
        me_emit_u8(c, 0x0f);
        me_emit_u8(c, 0xbe);
        int mod = (a & 7) == X86_RBP ? 1 : 0;
        x86_modrm(c, mod, d, a);
        if ((a & 7) == X86_RSP) me_emit_u8(c, 0x24);
        if (mod) me_emit_u8(c, 0);
    }
    return true;
}

#endif
