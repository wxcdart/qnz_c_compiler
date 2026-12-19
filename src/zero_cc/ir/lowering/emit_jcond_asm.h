#ifndef ZERO_CC_EMIT_JCOND_ASM_H
#define ZERO_CC_EMIT_JCOND_ASM_H

#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/riscv/riscv_internal.h"

/* Text twin of the allocated conditional branch. Pair branches consume
 * the preceding CMP64 snapshot, scalar branches emit their compare here. */
static void zc_emit_jcond_asm(ZeroCCCompiler *c, const Instr *instr, size_t func_idx,
                              int phys_src1, int phys_src2, FILE *out) {
    if (ir_is_pair_jcond(instr)) {
        char lbl_buf[64];
        snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
        if (c->tgt.isa == ISA_AARCH32)
            aarch32_emit_pair_jcond_asm(c, instr->cond, lbl_buf, out);
        else
            riscv_emit_pair_jcond_asm(c, instr->cond, lbl_buf, out);
        return;
    }
    if (BE(c)->core.emit_jeq_asm || BE(c)->core.emit_jne_asm || BE(c)->core.emit_jlt_asm ||
        BE(c)->core.emit_jle_asm || BE(c)->core.emit_jgt_asm || BE(c)->core.emit_jge_asm) {
        char lbl_buf[64];
        snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
        if (!x86_fib_emit_counter32(c, instr, phys_src1, out)) {
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_cmp_imm_asm)
                BE(c)->core.emit_cmp_imm_asm(c, phys_src1, instr->imm64, out);
            else if (BE(c)->core.emit_cmp_regs_asm)
                BE(c)->core.emit_cmp_regs_asm(c, phys_src1, phys_src2, out);
        }
        switch (instr->cond) {
            case 0: if (BE(c)->core.emit_jlt_asm) BE(c)->core.emit_jlt_asm(c, lbl_buf, out); break;
            case 1: if (BE(c)->core.emit_jle_asm) BE(c)->core.emit_jle_asm(c, lbl_buf, out); break;
            case 2: if (BE(c)->core.emit_jgt_asm) BE(c)->core.emit_jgt_asm(c, lbl_buf, out); break;
            case 3: if (BE(c)->core.emit_jge_asm) BE(c)->core.emit_jge_asm(c, lbl_buf, out); break;
            case 4: if (BE(c)->core.emit_jeq_asm) BE(c)->core.emit_jeq_asm(c, lbl_buf, out); break;
            case 5: if (BE(c)->core.emit_jne_asm) BE(c)->core.emit_jne_asm(c, lbl_buf, out); break;
            default: { /* Sprint 525: unsigned 6-9, no backend hook */
                static const char *cc[4][4] = {{"jb","jbe","ja","jae"},
                    {"b.lo","b.ls","b.hi","b.hs"}, {"bcc","bls","bhi","bcs"},
                    {"bltu","bleu","bgtu","bgeu"}};
                int u = instr->cond - 6;
                int t = (c->tgt.isa == ISA_AARCH64) ? 1 : (c->tgt.isa == ISA_AARCH32) ? 2
                      : (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) ? 3 : 0;
                if (u < 0 || u > 3) break;
                if (t == 3) fprintf(out, "\t%s\t%s, %s, %s\n", cc[t][u],
                    BE(c)->core.get_hw_reg_name(phys_src1),
                    BE(c)->core.get_hw_reg_name(phys_src2), lbl_buf);
                else fprintf(out, "\t%s\t%s\n", cc[t][u], lbl_buf);
                break;
            }
        }
    }
}

#endif
