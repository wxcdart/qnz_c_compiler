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

/* Sprint 377: RISC-V vector ops. */

int zc_mc_emit_rvv(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {

            /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
            case OP_RVV_VSETVLI:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli_asm)) {
                    BE(c)->rvv->emit_rvv_vsetvli_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli)) {
                    BE(c)->rvv->emit_rvv_vsetvli(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VLE:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_asm)) {
                    BE(c)->rvv->emit_rvv_vle_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle)) {
                    BE(c)->rvv->emit_rvv_vle(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VSE:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_asm)) {
                    BE(c)->rvv->emit_rvv_vse_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse)) {
                    BE(c)->rvv->emit_rvv_vse(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VLE_WIDEN:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_widen_asm)) {
                    BE(c)->rvv->emit_rvv_vle_widen_asm(c, phys_dst, phys_src1, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_widen)) {
                    BE(c)->rvv->emit_rvv_vle_widen(c, phys_dst, phys_src1, (int)instr->imm64);
                }
                break;

            case OP_RVV_VSE_NARROW:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_narrow_asm)) {
                    BE(c)->rvv->emit_rvv_vse_narrow_asm(c, phys_src2, phys_src1, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_narrow)) {
                    BE(c)->rvv->emit_rvv_vse_narrow(c, phys_src2, phys_src1, (int)instr->imm64);
                }
                break;

            case OP_RVV_VLSE:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse_asm)) {
                    BE(c)->rvv->emit_rvv_vlse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse)) {
                    BE(c)->rvv->emit_rvv_vlse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSSE:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse_asm)) {
                    BE(c)->rvv->emit_rvv_vsse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse)) {
                    BE(c)->rvv->emit_rvv_vsse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VLUXEI:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei_asm)) {
                    BE(c)->rvv->emit_rvv_vluxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei)) {
                    BE(c)->rvv->emit_rvv_vluxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSUXEI:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei_asm)) {
                    BE(c)->rvv->emit_rvv_vsuxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei)) {
                    BE(c)->rvv->emit_rvv_vsuxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VADD:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd_asm)) {
                    BE(c)->rvv->emit_rvv_vadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd)) {
                    BE(c)->rvv->emit_rvv_vadd(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VSUB:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub_asm)) {
                    BE(c)->rvv->emit_rvv_vsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub)) {
                    BE(c)->rvv->emit_rvv_vsub(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMUL:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul_asm)) {
                    BE(c)->rvv->emit_rvv_vmul_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul)) {
                    BE(c)->rvv->emit_rvv_vmul(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VDIV:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv_asm)) {
                    BE(c)->rvv->emit_rvv_vdiv_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv)) {
                    BE(c)->rvv->emit_rvv_vdiv(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VREM:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vrem_asm)) {
                    BE(c)->rvv->emit_rvv_vrem_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vrem)) {
                    BE(c)->rvv->emit_rvv_vrem(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VAND:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand_asm)) {
                    BE(c)->rvv->emit_rvv_vand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand)) {
                    BE(c)->rvv->emit_rvv_vand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VOR:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor_asm)) {
                    BE(c)->rvv->emit_rvv_vor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor)) {
                    BE(c)->rvv->emit_rvv_vor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VXOR:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor_asm)) {
                    BE(c)->rvv->emit_rvv_vxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor)) {
                    BE(c)->rvv->emit_rvv_vxor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VCMP:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp_asm)) {
                    BE(c)->rvv->emit_rvv_vcmp_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp)) {
                    BE(c)->rvv->emit_rvv_vcmp(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1));
                }
                break;

            case OP_RVV_VREDSUM:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum_asm)) {
                    BE(c)->rvv->emit_rvv_vredsum_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum)) {
                    BE(c)->rvv->emit_rvv_vredsum(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMV_V_X:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_V_F:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VMV_X_S:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_F_S:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s(c, phys_dst, phys_src1, instr->imm);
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
