#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/sve_pred_emit.h"
#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"
#include "zero_cc/isa/isa_backend_sve.h"
#include "zero_cc/ir/lowering/mc/internal.h"

/* Sprint 372: opcode groups split out of emit_ir_to_machine_code. */

/* Sprint 377: AArch64 SVE ops. */

int zc_mc_emit_sve(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_SVE_PTRUE:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue_asm)) {
                    BE(c)->sve->emit_sve_ptrue_asm(c, instr->cond & 0xF, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue)) {
                    BE(c)->sve->emit_sve_ptrue(c, instr->cond & 0xF, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_PFALSE:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse_asm)) {
                    BE(c)->sve->emit_sve_pfalse_asm(c, instr->cond & 0xF, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse)) {
                    BE(c)->sve->emit_sve_pfalse(c, instr->cond & 0xF);
                }
                break;
            case OP_SVE_WHILELT:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt_asm)) {
                    BE(c)->sve->emit_sve_whilelt_asm(c, instr->cond & 0xF, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 0xFF), phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt)) {
                    BE(c)->sve->emit_sve_whilelt(c, instr->cond & 0xF, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 0xFF), phys_src1, phys_src2);
                }
                break;
            case OP_SVE_CNT:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_cnt_asm)) {
                    BE(c)->sve->emit_sve_cnt_asm(c, phys_dst, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_cnt)) {
                    BE(c)->sve->emit_sve_cnt(c, phys_dst, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_LD1:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ld1_asm)) {
                    BE(c)->sve->emit_sve_ld1_asm(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ld1)) {
                    BE(c)->sve->emit_sve_ld1(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_ST1:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_st1_asm)) {
                    BE(c)->sve->emit_sve_st1_asm(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_st1)) {
                    BE(c)->sve->emit_sve_st1(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_LD1_WIDEN:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ld1_widen_asm)) {
                    BE(c)->sve->emit_sve_ld1_widen_asm(c, phys_dst, instr->cond & 7, phys_src1, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_ld1_widen)) {
                    BE(c)->sve->emit_sve_ld1_widen(c, phys_dst, instr->cond & 7, phys_src1, (int)instr->imm64);
                }
                break;
            case OP_SVE_ST1_NARROW:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_st1_narrow_asm)) {
                    BE(c)->sve->emit_sve_st1_narrow_asm(c, phys_src2, instr->cond & 7, phys_src1, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_st1_narrow)) {
                    BE(c)->sve->emit_sve_st1_narrow(c, phys_src2, instr->cond & 7, phys_src1, (int)instr->imm64);
                }
                break;
            case OP_SVE_PSTORE: case OP_SVE_PLOAD:
                zc_sve_pred_mem_emit(c, instr, phys_src1, c->asm_st.emit ? c->asm_st.out : NULL);
                break;
            case OP_SVE_ADD:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_add_asm)) {
                    BE(c)->sve->emit_sve_add_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_add)) {
                    BE(c)->sve->emit_sve_add(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_SUB:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_sub_asm)) {
                    BE(c)->sve->emit_sve_sub_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_sub)) {
                    BE(c)->sve->emit_sve_sub(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MUL:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mul_asm)) {
                    BE(c)->sve->emit_sve_mul_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mul)) {
                    BE(c)->sve->emit_sve_mul(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_DIV:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_div_asm)) {
                    BE(c)->sve->emit_sve_div_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_div)) {
                    BE(c)->sve->emit_sve_div(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_AND:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_and_asm)) {
                    BE(c)->sve->emit_sve_and_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_and)) {
                    BE(c)->sve->emit_sve_and(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1));
                }
                break;
            case OP_SVE_ORR:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_orr_asm)) {
                    BE(c)->sve->emit_sve_orr_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_orr)) {
                    BE(c)->sve->emit_sve_orr(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1));
                }
                break;
            case OP_SVE_EOR:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_eor_asm)) {
                    BE(c)->sve->emit_sve_eor_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_eor)) {
                    BE(c)->sve->emit_sve_eor(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1));
                }
                break;
            case OP_SVE_CMP:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_cmp_asm)) {
                    BE(c)->sve->emit_sve_cmp_asm(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), (int)((instr->imm64 >> 9) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_cmp)) {
                    BE(c)->sve->emit_sve_cmp(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), (int)((instr->imm64 >> 9) & 1));
                }
                break;
            case OP_SVE_ADDV:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_addv_asm)) {
                    BE(c)->sve->emit_sve_addv_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, (instr->cond >> 4) & 1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_addv)) {
                    BE(c)->sve->emit_sve_addv(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, (instr->cond >> 4) & 1);
                }
                break;
            case OP_SVE_QADD:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_qadd_asm)) {
                    BE(c)->sve->emit_sve_qadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_qadd)) {
                    BE(c)->sve->emit_sve_qadd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;
            case OP_SVE_QSUB:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_qsub_asm)) {
                    BE(c)->sve->emit_sve_qsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_qsub)) {
                    BE(c)->sve->emit_sve_qsub(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_SVE_BIC:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_bic_asm)) {
                    BE(c)->sve->emit_sve_bic_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_bic)) {
                    BE(c)->sve->emit_sve_bic(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1));
                }
                break;
            case OP_SVE_SEL:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_sel_asm)) {
                    BE(c)->sve->emit_sve_sel_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_sel)) {
                    BE(c)->sve->emit_sve_sel(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm);
                }
                break;
            case OP_SVE_SMAXV: case OP_SVE_SMINV: case OP_SVE_UMAXV:
            case OP_SVE_UMINV: case OP_SVE_FMAXV: case OP_SVE_FMINV: {
                int kind = (instr->op == OP_SVE_SMAXV) ? 0 : (instr->op == OP_SVE_SMINV) ? 1 :
                           (instr->op == OP_SVE_UMAXV) ? 2 : (instr->op == OP_SVE_UMINV) ? 3 :
                           (instr->op == OP_SVE_FMAXV) ? 4 : 5;
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_red_asm)) {
                    BE(c)->sve->emit_sve_red_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, kind, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_red)) {
                    BE(c)->sve->emit_sve_red(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, kind);
                }
                break;
            }

            case OP_SVE_SHIFT:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_shift_asm)) {
                    BE(c)->sve->emit_sve_shift_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_shift)) {
                    BE(c)->sve->emit_sve_shift(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MINMAX:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_minmax_asm)) {
                    BE(c)->sve->emit_sve_minmax_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_minmax)) {
                    BE(c)->sve->emit_sve_minmax(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MLA:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mla_asm)) {
                    BE(c)->sve->emit_sve_mla_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mla)) {
                    BE(c)->sve->emit_sve_mla(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_UNARY:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_unary_asm)) {
                    BE(c)->sve->emit_sve_unary_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_unary)) {
                    BE(c)->sve->emit_sve_unary(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MULH:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mulh_asm)) {
                    BE(c)->sve->emit_sve_mulh_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_mulh)) {
                    BE(c)->sve->emit_sve_mulh(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_DUP:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_dup_asm)) {
                    BE(c)->sve->emit_sve_dup_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_dup)) {
                    BE(c)->sve->emit_sve_dup(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_REV:
                if (c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_rev_asm)) {
                    BE(c)->sve->emit_sve_rev_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->sve && BE(c)->sve->emit_sve_rev)) {
                    BE(c)->sve->emit_sve_rev(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
