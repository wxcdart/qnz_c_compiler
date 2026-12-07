#include "zero_cc/ir/ast_lowering_internal.h"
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
#include "zero_cc/ir/ast_lowering_mc_internal.h"

/* Sprint 372: opcode groups split out of emit_ir_to_machine_code. */

int mc_emit_chunk6(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_SVE_PTRUE:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue_asm)) {
                    BE(c)->sve->emit_sve_ptrue_asm(c, instr->cond & 0xF, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue)) {
                    BE(c)->sve->emit_sve_ptrue(c, instr->cond & 0xF, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_PFALSE:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse_asm)) {
                    BE(c)->sve->emit_sve_pfalse_asm(c, instr->cond & 0xF, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse)) {
                    BE(c)->sve->emit_sve_pfalse(c, instr->cond & 0xF);
                }
                break;
            case OP_SVE_WHILELT:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt_asm)) {
                    BE(c)->sve->emit_sve_whilelt_asm(c, instr->cond & 0xF, instr->imm, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt)) {
                    BE(c)->sve->emit_sve_whilelt(c, instr->cond & 0xF, instr->imm, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_CNT:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cnt_asm)) {
                    BE(c)->sve->emit_sve_cnt_asm(c, phys_dst, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cnt)) {
                    BE(c)->sve->emit_sve_cnt(c, phys_dst, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_LD1:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ld1_asm)) {
                    BE(c)->sve->emit_sve_ld1_asm(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ld1)) {
                    BE(c)->sve->emit_sve_ld1(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_ST1:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_st1_asm)) {
                    BE(c)->sve->emit_sve_st1_asm(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_st1)) {
                    BE(c)->sve->emit_sve_st1(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_PSTORE: case OP_SVE_PLOAD:
                zc_sve_pred_mem_emit(c, instr, phys_src1, c->emit_asm ? c->asm_out : NULL);
                break;
            case OP_SVE_ADD:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_add_asm)) {
                    BE(c)->sve->emit_sve_add_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_add)) {
                    BE(c)->sve->emit_sve_add(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_SUB:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_sub_asm)) {
                    BE(c)->sve->emit_sve_sub_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_sub)) {
                    BE(c)->sve->emit_sve_sub(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MUL:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_mul_asm)) {
                    BE(c)->sve->emit_sve_mul_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_mul)) {
                    BE(c)->sve->emit_sve_mul(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_DIV:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_div_asm)) {
                    BE(c)->sve->emit_sve_div_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_div)) {
                    BE(c)->sve->emit_sve_div(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_AND:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_and_asm)) {
                    BE(c)->sve->emit_sve_and_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_and)) {
                    BE(c)->sve->emit_sve_and(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_ORR:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_orr_asm)) {
                    BE(c)->sve->emit_sve_orr_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_orr)) {
                    BE(c)->sve->emit_sve_orr(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_EOR:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_eor_asm)) {
                    BE(c)->sve->emit_sve_eor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_eor)) {
                    BE(c)->sve->emit_sve_eor(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_CMP:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cmp_asm)) {
                    BE(c)->sve->emit_sve_cmp_asm(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cmp)) {
                    BE(c)->sve->emit_sve_cmp(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1));
                }
                break;
            case OP_SVE_ADDV:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_addv_asm)) {
                    BE(c)->sve->emit_sve_addv_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_addv)) {
                    BE(c)->sve->emit_sve_addv(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_QADD:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qadd_asm)) {
                    BE(c)->sve->emit_sve_qadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qadd)) {
                    BE(c)->sve->emit_sve_qadd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;
            case OP_SVE_QSUB:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qsub_asm)) {
                    BE(c)->sve->emit_sve_qsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qsub)) {
                    BE(c)->sve->emit_sve_qsub(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
            case OP_RVV_VSETVLI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli_asm)) {
                    BE(c)->rvv->emit_rvv_vsetvli_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli)) {
                    BE(c)->rvv->emit_rvv_vsetvli(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VLE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_asm)) {
                    BE(c)->rvv->emit_rvv_vle_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle)) {
                    BE(c)->rvv->emit_rvv_vle(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_asm)) {
                    BE(c)->rvv->emit_rvv_vse_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse)) {
                    BE(c)->rvv->emit_rvv_vse(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VLSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse_asm)) {
                    BE(c)->rvv->emit_rvv_vlse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse)) {
                    BE(c)->rvv->emit_rvv_vlse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse_asm)) {
                    BE(c)->rvv->emit_rvv_vsse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse)) {
                    BE(c)->rvv->emit_rvv_vsse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VLUXEI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei_asm)) {
                    BE(c)->rvv->emit_rvv_vluxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei)) {
                    BE(c)->rvv->emit_rvv_vluxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSUXEI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei_asm)) {
                    BE(c)->rvv->emit_rvv_vsuxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei)) {
                    BE(c)->rvv->emit_rvv_vsuxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VADD:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd_asm)) {
                    BE(c)->rvv->emit_rvv_vadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd)) {
                    BE(c)->rvv->emit_rvv_vadd(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VSUB:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub_asm)) {
                    BE(c)->rvv->emit_rvv_vsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub)) {
                    BE(c)->rvv->emit_rvv_vsub(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMUL:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul_asm)) {
                    BE(c)->rvv->emit_rvv_vmul_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul)) {
                    BE(c)->rvv->emit_rvv_vmul(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VDIV:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv_asm)) {
                    BE(c)->rvv->emit_rvv_vdiv_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv)) {
                    BE(c)->rvv->emit_rvv_vdiv(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VAND:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand_asm)) {
                    BE(c)->rvv->emit_rvv_vand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand)) {
                    BE(c)->rvv->emit_rvv_vand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VOR:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor_asm)) {
                    BE(c)->rvv->emit_rvv_vor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor)) {
                    BE(c)->rvv->emit_rvv_vor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VXOR:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor_asm)) {
                    BE(c)->rvv->emit_rvv_vxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor)) {
                    BE(c)->rvv->emit_rvv_vxor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VCMP:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp_asm)) {
                    BE(c)->rvv->emit_rvv_vcmp_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp)) {
                    BE(c)->rvv->emit_rvv_vcmp(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1));
                }
                break;

            case OP_RVV_VREDSUM:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum_asm)) {
                    BE(c)->rvv->emit_rvv_vredsum_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum)) {
                    BE(c)->rvv->emit_rvv_vredsum(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMV_V_X:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_V_F:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VMV_X_S:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_F_S:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            /* Advanced SIMD Vector Reductions (Sprint 210) */
            case OP_V128_HADD:
                if (zc_sve_hadd_emit(c, instr, phys_dst, phys_src1, c->emit_asm ? c->asm_out : NULL)) break;
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd_asm)) BE(c)->simd128->emit_v128_hadd_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd)) BE(c)->simd128->emit_v128_hadd(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                break;

            case OP_V128_HMIN:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin_asm)) {
                    BE(c)->simd128->emit_v128_hmin_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin)) {
                    BE(c)->simd128->emit_v128_hmin(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_HMAX:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax_asm)) {
                    BE(c)->simd128->emit_v128_hmax_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax)) {
                    BE(c)->simd128->emit_v128_hmax(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_LOAD_STRIDED:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided_asm)) {
                    BE(c)->simd128->emit_v128_load_strided_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided)) {
                    BE(c)->simd128->emit_v128_load_strided(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_STORE_STRIDED:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided_asm)) {
                    BE(c)->simd128->emit_v128_store_strided_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided)) {
                    BE(c)->simd128->emit_v128_store_strided(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_GATHER:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather_asm)) {
                    BE(c)->simd128->emit_v128_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather)) {
                    BE(c)->simd128->emit_v128_gather(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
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

int mc_emit_chunk7(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instrs = m->instrs;
    size_t count = m->count;
    size_t label_count = m->label_count;
    bool *label_defined = m->label_defined;
    size_t *label_offsets = m->label_offsets;
    size_t **label_patches = m->label_patches;
    size_t *label_patch_counts = m->label_patch_counts;
    size_t *label_patch_caps = m->label_patch_caps;
    int call_idx = m->call_idx;
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    size_t i = m->i;
    int32_t spill_base_offset = m->spill_base_offset;
    switch (instr->op) {
            case OP_V128_SCATTER:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter_asm)) {
                    BE(c)->simd128->emit_v128_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter)) {
                    BE(c)->simd128->emit_v128_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V128_CMP:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp_asm)) {
                    BE(c)->simd128->emit_v128_cmp_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp)) {
                    BE(c)->simd128->emit_v128_cmp(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_SELECT: {
                int phys_mask = (instr->imm64 == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (uint32_t)instr->imm64);
                int spill_mask = regalloc_get_spill_slot_for_temp(&c->regalloc, (uint32_t)instr->imm64);
                if (spill_mask >= 0) {
                    int32_t slot_off = spill_base_offset + (spill_mask + 1) * 8;
                    /* Mask temp is VEC class: 16-byte home, see src1 reload. */
                    if ((BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                        BE(c)->simd128->emit_vload(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                    }
                    phys_mask = BE(c)->fp_scratch_reg2;
                }
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select_asm)) {
                    BE(c)->simd128->emit_v128_select_asm(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select)) {
                    BE(c)->simd128->emit_v128_select(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm);
                }
                break;
            }

            case OP_VCVT_SI2SS:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_si2ss_asm)) {
                    BE(c)->rvv->emit_vcvt_si2ss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsi2ss)) {
                    BE(c)->simd128->emit_cvtsi2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCVT_SS2SI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_ss2si_asm)) {
                    BE(c)->rvv->emit_vcvt_ss2si_asm(c, phys_dst, phys_src1, c->asm_out);
                }
                break;

            case OP_CVTSS2SD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd_asm)) {
                    BE(c)->simd128->emit_cvtss2sd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd)) {
                    BE(c)->simd128->emit_cvtss2sd(c, phys_dst, phys_src1);
                }
                break;

            case OP_CVTSD2SS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss_asm)) {
                    BE(c)->simd128->emit_cvtsd2ss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss)) {
                    BE(c)->simd128->emit_cvtsd2ss(c, phys_dst, phys_src1);
                }
                break;

            /* Sprint 115m: raw 4-byte ABI-float access (no scalar-model
             * conversion) - JIT machine-code path only; the -S path is in
             * asm_emitter.c. */
            case OP_VLOADSS_RAW:
                if (!c->emit_asm && BE(c)->core.emit_vloadss_raw) {
                    BE(c)->core.emit_vloadss_raw(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESS_RAW:
                if (!c->emit_asm && BE(c)->core.emit_vstoress_raw) {
                    BE(c)->core.emit_vstoress_raw(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_CVTTSD2SS:
                if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvttsd2ss)) {
                    BE(c)->simd128->emit_cvttsd2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCMPSS:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vcmpss_asm)) {
                    BE(c)->simd128->emit_vcmpss_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                }
                break;

            case OP_LEA_RIP: {
                /* LEA RIP-relative for string literals */
                size_t rodata_offset = (size_t)instr->imm64;
                if (BE(c)->core.emit_lea_rip) {
                    BE(c)->core.emit_lea_rip(c, phys_dst, rodata_offset);
                }
                break;
            }

            case OP_LEA_LABEL: {
                if (BE(c)->core.emit_lea_label) {
                    size_t patch_pos = BE(c)->core.emit_lea_label(c, phys_dst);
                    if (instr->imm64 != 0) {
                        /* Cross-scope `&&label`: the label's OP_LABEL was
                         * emitted in an ANCESTOR function's pass (already
                         * complete), so its global text offset is in the
                         * persistent user_label_offsets table - patch
                         * directly, exactly like OP_NONLOCAL_GOTO. The
                         * owner is stored 1-based so 0 keeps meaning
                         * "current function". */
                        int owner_fn = (int)instr->imm64 - 1;
                        bool found = false;
                        for (size_t li = 0; li < c->user_label_offset_count; li++) {
                            if (c->user_label_offsets[li].func_idx == (size_t)owner_fn &&
                                c->user_label_offsets[li].ir_label == instr->label_idx) {
                                BE(c)->simd128->patch_jmp(c, patch_pos,
                                                  c->user_label_offsets[li].text_offset);
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            diag_report_error_at_token(c, "internal: cross-scope label address not found");
                        }
                    } else if (instr->label_idx < label_count) {
                        size_t label_idx = instr->label_idx;
                        if (label_defined[label_idx]) {
                            BE(c)->simd128->patch_jmp(c, patch_pos, label_offsets[label_idx]);
                        } else {
                            if (label_patch_counts[label_idx] >= label_patch_caps[label_idx]) {
                                size_t new_cap = label_patch_caps[label_idx] ? label_patch_caps[label_idx] * 2 : 4;
                                size_t *new_patches = (size_t *)realloc(label_patches[label_idx], new_cap * sizeof(size_t));
                                if (new_patches) {
                                    label_patches[label_idx] = new_patches;
                                    label_patch_caps[label_idx] = new_cap;
                                }
                            }
                            if (label_patches[label_idx] && label_patch_counts[label_idx] < label_patch_caps[label_idx]) {
                                label_patches[label_idx][label_patch_counts[label_idx]++] = patch_pos;
                            }
                        }
                    }
                }
                break;
            }

            case OP_MOV_GLOBAL: {
                /* Global variable load with relocation */
                const char *symbol_name = (const char *)(intptr_t)instr->imm64;
                if (c->isa == ISA_RISCV64 || c->isa == ISA_RISCV32) {
                    /* RISC-V: auipc dst, 0; addi dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t auipc = (uint32_t)(((uint32_t)r << 7) | 0x17u);
                    uint32_t addi  = (uint32_t)(((uint32_t)r << 15) | ((uint32_t)r << 7) | 0x13u);
                    zero_cc_emit_u32(&c->text_section, auipc);
                    zero_cc_emit_u32(&c->text_section, addi);
                } else if (c->isa == ISA_AARCH64) {
                    /* AArch64: adrp dst, 0; add dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t adrp = 0x90000000u | (uint32_t)r;
                    uint32_t add  = 0x91000000u | ((uint32_t)r << 5) | (uint32_t)r;
                    zero_cc_emit_u32(&c->text_section, adrp);
                    zero_cc_emit_u32(&c->text_section, add);
                } else if (c->isa == ISA_AARCH32) {
                    /* AArch32: movw dst, #0; movt dst, #0 */
                    uint32_t r = (uint32_t)(phys_dst & 0xF);
                    zero_cc_emit_u32(&c->text_section, 0xE3000000u | (r << 12));
                    zero_cc_emit_u32(&c->text_section, 0xE3400000u | (r << 12));
                } else if (BE(c)->core.emit_mov_imm) {
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                }
                /* Store symbol name for relocation patching. x86-64 movabs is
                 * 10 bytes (8-byte reloc field at the end); RISC-V emits an
                 * auipc+addi pair; AArch64 emits an adrp+add pair; AArch32 emits
                 * a movw+movt pair (4-byte reloc field at the end). */
                size_t reloc_field = zc_target_text_sym_reloc_field(c);
                if (c->reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                    r->text_patch_offset = BE(c)->core.get_code_offset(c) - reloc_field;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                    r->is_call = false;
                } else {
                    zero_cc_reloc_overflow_note(c);
                }
                break;
            }

            case OP_TLS_LEA: {
                /* Address of a _Thread_local static (initial-exec, x86-64
                 * AOT only).  The canonical idiom (the same one GCC emits
                 * for &tlsvar), with both halves in the destination
                 * register so no scratch is needed:
                 *   movq %fs:0, dst            (64 48 8B 04 25 00*4)
                 *   leaq $var@tpoff(dst), dst  (48 8D modrm disp32)
                 * with an R_X86_64_TPOFF32 relocation over the lea's
                 * 32-bit displacement (S + A - G), so the register ends
                 * up holding thread_ptr + (S - G) = the variable address.
                 * JIT mode never reaches here (TLS vars are plain globals
                 * there, lowered as OP_MOV_GLOBAL). */
                const char *symbol_name = (const char *)(intptr_t)instr->imm64;
                if (c->isa != ISA_X86_64) {
                    /* Defensive: the TLS backend rejects non-x86-64 at
                     * declaration time, so this is unreachable in practice. */
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                    break;
                }
                int d = phys_dst & 7;
                int r_bit = (phys_dst >> 3) & 1;
                /* movq %fs:0, dst */
                zero_cc_emit_u8(&c->text_section, 0x64);                 /* FS override */
                zero_cc_emit_u8(&c->text_section, 0x48 | (r_bit << 2));  /* REX.W|R */
                zero_cc_emit_u8(&c->text_section, 0x8B);                 /* mov r64, r/m64 */
                zero_cc_emit_u8(&c->text_section, (d << 3) | 4);         /* mod=00 reg=dst rm=101 */
                zero_cc_emit_u8(&c->text_section, 0x25);                 /* SIB: disp32-only */
                zero_cc_emit_u32(&c->text_section, 0);                   /* disp32 = 0 */
                /* leaq $var@tpoff, dst: mod=10, reg=dst, rm=dst */
                zero_cc_emit_u8(&c->text_section, 0x48 | (r_bit << 2) | r_bit); /* REX.W|R|B */
                zero_cc_emit_u8(&c->text_section, 0x8D);                 /* lea r64, m */
                zero_cc_emit_u8(&c->text_section, 0x80 | (d << 3) | d);  /* mod=10 reg=dst rm=dst */
                if (d == 4) zero_cc_emit_u8(&c->text_section, 0x24);     /* SIB for rsp base */
                zero_cc_emit_u32(&c->text_section, 0);                   /* disp32 <- TPOFF32 */
                if (c->reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                    r->text_patch_offset = BE(c)->core.get_code_offset(c) - 4;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                    r->is_call = false;
                    r->is_tls = true;
                } else {
                    zero_cc_reloc_overflow_note(c);
                }
                break;
            }

            case OP_JMP_LABEL: {
                /* Unconditional jump to label (for break/continue/goto) */
                BE(c)->core.emit_jmp(c, "");
                /* Store patch info for later resolution */
                /* Note: label resolution is handled separately in emit_return_jumps */
                break;
            }

            case OP_CALL:
                emit_mc_call(c, i, instr, spill_base_offset, &call_idx);
                break;

            case OP_NOT:
                BE(c)->core.emit_not(c, phys_dst, phys_src1);
                break;

            case OP_LNOT:  /* Logical NOT: cmp_zero src; cond_set dst, EQ */
                BE(c)->core.emit_cmp_zero(c, phys_src1);
                if (BE(c)->core.emit_cond_set) {
                    BE(c)->core.emit_cond_set(c, phys_dst, CC_EQ);
                }
                break;

            case OP_LABEL:
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    /* Sprint 99: a nonlocal-goto landing point in a
                     * frame-pointer-omitted function must re-establish the
                     * entry-time FP register (the jump restored the target
                     * anchor, but the OFP epilogue never puts the caller's
                     * value back). The label must point AT the restore
                     * instruction, so record the offset first, then emit.
                     * Local jumps landing here are unaffected: in OFP mode
                     * the FP register already holds the entry value. */
                    bool nl_landing = false;
                    if (c->lowering.omit_frame_pointer && c->lowering.fp_snap_off > 0 &&
                        BE(c)->core.emit_load) {
                        const ZeroCCFunction *lf = &c->functions[c->lowering.current_func_idx];
                        for (int li = 0; li < lf->nl_label_count; li++) {
                            if (lf->nl_label_ir[li] == (uint16_t)label_idx) {
                                nl_landing = true;
                                break;
                            }
                        }
                    }
                    label_defined[label_idx] = true;
                    label_offsets[label_idx] = BE(c)->core.get_code_offset(c);
                    if (nl_landing) {
                        BE(c)->core.emit_load(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c),
                                         zero_cc_frame_disp(c, -c->lowering.fp_snap_off));
                    }
                    for (size_t j = 0; j < label_patch_counts[label_idx]; j++) {
                        BE(c)->simd128->patch_jmp(c, label_patches[label_idx][j], label_offsets[label_idx]);
                    }
                    label_patch_counts[label_idx] = 0;
                    if (c->user_label_offset_count < 256) {
                        c->user_label_offsets[c->user_label_offset_count].func_idx = c->lowering.current_func_idx;
                        c->user_label_offsets[c->user_label_offset_count].ir_label = (uint16_t)label_idx;
                        c->user_label_offsets[c->user_label_offset_count].text_offset = label_offsets[label_idx];
                        c->user_label_offset_count++;
                    }
                }
                break;

            case OP_JMP:
            case OP_JE:
            case OP_JNE:
            case OP_JL:
            case OP_JLE:
            case OP_JG:
            case OP_JCOND: {
                if (instr->op == OP_JMP) {
                    /* Fallthrough optimization: skip jump if next active instruction is target label */
                    size_t next_idx = i + 1;
                    while (next_idx < count && (instrs[next_idx].op == OP_DEAD || instrs[next_idx].op == OP_NOP)) {
                        next_idx++;
                    }
                    if (next_idx < count && instrs[next_idx].op == OP_LABEL && instrs[next_idx].label_idx == instr->label_idx) {
                        break;
                    }
                    /* Option 2: Inline epilogue on early returns when no static-local mirror or CSR reload is required */
                    if (instr->label_idx == c->lowering.epilogue_label &&
                        !c->lowering.has_stack_protector &&
                        c->lowering.static_local_rt_off == 0 &&
                        c->regalloc.used_callee_saved_gpr_mask == 0 &&
                        BE(c)->core.emit_leave && BE(c)->core.emit_ret) {
                        BE(c)->core.emit_leave(c);
                        BE(c)->core.emit_ret(c);
                        break;
                    }
                }
                size_t patch_pos = 0;
                switch (instr->op) {
                    case OP_JMP: patch_pos = BE(c)->core.emit_jmp(c, ""); break;
                    case OP_JE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jeq(c, "");
                        break;
                    case OP_JNE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jne(c, "");
                        break;
                    case OP_JL:  patch_pos = BE(c)->core.emit_jlt(c, ""); break;
                    case OP_JLE: patch_pos = BE(c)->core.emit_jle(c, ""); break;
                    case OP_JG:  patch_pos = BE(c)->core.emit_jgt(c, ""); break;
                    case OP_JCOND:
                        patch_pos = BE(c)->core.emit_jcond(c, (int)instr->temp_src1, "");
                        break;
                    default: break;
                }
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    if (label_defined[label_idx]) {
                        BE(c)->simd128->patch_jmp(c, patch_pos, label_offsets[label_idx]);
                    } else {
                        if (label_patch_counts[label_idx] >= label_patch_caps[label_idx]) {
                            size_t new_cap = label_patch_caps[label_idx] ? label_patch_caps[label_idx] * 2 : 4;
                            size_t *new_patches = (size_t *)realloc(label_patches[label_idx], new_cap * sizeof(size_t));
                            if (new_patches) {
                                label_patches[label_idx] = new_patches;
                                label_patch_caps[label_idx] = new_cap;
                            }
                        }
                        if (label_patches[label_idx] && label_patch_counts[label_idx] < label_patch_caps[label_idx]) {
                            label_patches[label_idx][label_patch_counts[label_idx]++] = patch_pos;
                        }
                    }
                }
                break;
            }

            default:
                return 0;
        }
    m->call_idx = call_idx;
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}

int mc_emit_chunk8(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_CALL_INDIRECT:
                /* Call through register pointer */
                if (BE(c)->core.emit_call_reg) {
                    BE(c)->core.emit_call_reg(c, phys_src1);
                }
                break;

            case OP_JMP_INDIRECT:
                /* Jump through register pointer */
                if (BE(c)->core.emit_jmp_reg) {
                    BE(c)->core.emit_jmp_reg(c, phys_src1);
                }
                break;

            case OP_SETJMP: {
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* buf[0] = FP, buf[2] = SP (via s2 for AArch64 SP encoding),
                 * buf[1] = .Lsetjmp_resume PC, VREG_0 = 0, then .Lsetjmp_resume: */
                BE(c)->core.emit_store(c, BE(c)->fp_reg, phys_src1, 0);
                BE(c)->core.emit_mov_reg(c, s2, BE(c)->sp_reg);
                BE(c)->core.emit_store(c, s2, phys_src1, 2 * w);
                size_t patch_pos = BE(c)->core.emit_lea_label(c, s2);
                BE(c)->core.emit_store(c, s2, phys_src1, 1 * w);
                BE(c)->core.emit_mov_imm(c, ret_reg, 0);
                BE(c)->simd128->patch_jmp(c, patch_pos, BE(c)->core.get_code_offset(c));
                break;
            }

            case OP_LONGJMP: {
                int s1 = BE(c)->scratch_reg1;
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* s1 = buf (never aliases phys_src2), VREG_0 = val,
                 * FP = buf[0], SP = buf[2], jmp *buf[1] */
                BE(c)->core.emit_mov_reg(c, s1, phys_src1);
                BE(c)->core.emit_mov_reg(c, ret_reg, phys_src2);
                BE(c)->core.emit_load(c, BE(c)->fp_reg, s1, 0);
                BE(c)->core.emit_load(c, s2, s1, 2 * w);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, s2);
                BE(c)->core.emit_load(c, s2, s1, 1 * w);
                BE(c)->core.emit_jmp_reg(c, s2);
                break;
            }

            case OP_NONLOCAL_GOTO: {
                /* Sprint 99: restore the label's scope (rbp, rsp) from the
                 * hidden pair params, then jump to the ancestor label.
                 * The ancestor was compiled first, so its label text
                 * offsets are already in user_label_offsets. */
                int target_fn = (int)instr->imm64;
                size_t target_off = 0;
                bool found = false;
                for (size_t li = 0; li < c->user_label_offset_count; li++) {
                    if (c->user_label_offsets[li].func_idx == (size_t)target_fn &&
                        c->user_label_offsets[li].ir_label == instr->label_idx) {
                        target_off = c->user_label_offsets[li].text_offset;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    diag_report_error_at_token(c, "internal: nonlocal goto target label not found");
                    break;
                }
                BE(c)->core.emit_mov_reg(c, BE(c)->fp_reg, phys_src1);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, phys_src2);
                if (c->isa == ISA_X86_64) {
                    size_t patch_pos = BE(c)->core.emit_jmp(c, "");
                    BE(c)->simd128->patch_jmp(c, patch_pos, target_off);
                } else if (c->isa == ISA_AARCH64) {
                    zero_cc_aarch64_emit_nonlocal_goto_jump(c, target_off);
                } else if (c->isa == ISA_RISCV64) {
                    zero_cc_riscv_emit_nonlocal_goto_jump(c, target_off);
                } else {
                    diag_report_error_at_token(c,
                        "nonlocal goto is not supported on this target "
                        "(RISC-V32 has no trampoline / pair plumbing)");
                }
                break;
            }

            case OP_PUSH:
                /* Push register to stack */
                if (BE(c)->core.emit_push_reg) {
                    BE(c)->core.emit_push_reg(c, phys_src1);
                }
                break;

            case OP_POP:
                /* Pop register from stack */
                if (BE(c)->core.emit_pop_reg) {
                    BE(c)->core.emit_pop_reg(c, phys_dst);
                }
                break;

            case OP_ADD_IMM:
                /* Add immediate to register */
                if (BE(c)->core.emit_add_imm) {
                    BE(c)->core.emit_add_imm(c, phys_dst, (int16_t)instr->imm);
                }
                break;

            case OP_SUB_IMM:
                /* Subtract immediate from register */
                if (BE(c)->core.emit_sub_imm) {
                    BE(c)->core.emit_sub_imm(c, phys_dst, (int16_t)instr->imm);
                }
                break;

            case OP_INC:
                /* Increment register */
                if (BE(c)->core.emit_inc) {
                    BE(c)->core.emit_inc(c, phys_dst);
                }
                break;

            case OP_DEC:
                /* Decrement register */
                if (BE(c)->core.emit_dec) {
                    BE(c)->core.emit_dec(c, phys_dst);
                }
                break;

            case OP_SAR:
                /* Arithmetic shift right */
                if (BE(c)->core.emit_sar) {
                    BE(c)->core.emit_sar(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RET:
                /* Return from function - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_EPILOGUE:
                /* Function epilogue - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_STACK_ALIGN:
                /* Align stack pointer */
                if (BE(c)->core.emit_stack_align) {
                    BE(c)->core.emit_stack_align(c, (uint8_t)instr->imm);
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
