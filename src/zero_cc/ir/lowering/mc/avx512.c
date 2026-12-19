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

/* Sprint 377: AVX-512 512-bit vector ops and masked forms. */

int zc_mc_emit_avx512(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {

            /* =========================================================================
             * 512-bit AVX-512 Instruction Emission
             * ========================================================================= */
            case OP_V512_LOAD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load_asm)) {
                    BE(c)->avx512->emit_v512_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load)) {
                    BE(c)->avx512->emit_v512_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V512_STORE:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store_asm)) {
                    BE(c)->avx512->emit_v512_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store)) {
                    BE(c)->avx512->emit_v512_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V512_ADDPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps_asm)) {
                    BE(c)->avx512->emit_v512_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps)) {
                    BE(c)->avx512->emit_v512_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps_asm)) {
                    BE(c)->avx512->emit_v512_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps)) {
                    BE(c)->avx512->emit_v512_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps)) {
                    BE(c)->avx512->emit_v512_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps_asm)) {
                    BE(c)->avx512->emit_v512_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps)) {
                    BE(c)->avx512->emit_v512_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ADDPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd_asm)) {
                    BE(c)->avx512->emit_v512_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd)) {
                    BE(c)->avx512->emit_v512_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd_asm)) {
                    BE(c)->avx512->emit_v512_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd)) {
                    BE(c)->avx512->emit_v512_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd)) {
                    BE(c)->avx512->emit_v512_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd_asm)) {
                    BE(c)->avx512->emit_v512_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd)) {
                    BE(c)->avx512->emit_v512_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ANDPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps_asm)) {
                    BE(c)->avx512->emit_v512_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps)) {
                    BE(c)->avx512->emit_v512_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VORPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps_asm)) {
                    BE(c)->avx512->emit_v512_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps)) {
                    BE(c)->avx512->emit_v512_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VXORPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps_asm)) {
                    BE(c)->avx512->emit_v512_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps)) {
                    BE(c)->avx512->emit_v512_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_BLENDPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps_asm)) {
                    BE(c)->avx512->emit_v512_blendps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps)) {
                    BE(c)->avx512->emit_v512_blendps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_BLENDPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd_asm)) {
                    BE(c)->avx512->emit_v512_blendpd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd)) {
                    BE(c)->avx512->emit_v512_blendpd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_MASK_LOAD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load_asm)) {
                    BE(c)->avx512->emit_v512_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load)) {
                    BE(c)->avx512->emit_v512_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_STORE:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store_asm)) {
                    BE(c)->avx512->emit_v512_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store)) {
                    BE(c)->avx512->emit_v512_mask_store(c, phys_src2, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_ADDPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps_asm)) {
                    BE(c)->avx512->emit_v512_mask_addps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps)) {
                    BE(c)->avx512->emit_v512_mask_addps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps_asm)) {
                    BE(c)->avx512->emit_v512_mask_subps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps)) {
                    BE(c)->avx512->emit_v512_mask_subps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_MULPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps)) {
                    BE(c)->avx512->emit_v512_mask_mulps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps_asm)) {
                    BE(c)->avx512->emit_v512_mask_divps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps)) {
                    BE(c)->avx512->emit_v512_mask_divps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_ADDPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_addpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd)) {
                    BE(c)->avx512->emit_v512_mask_addpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_subpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd)) {
                    BE(c)->avx512->emit_v512_mask_subpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

                return 0;
            case OP_V512_MASK_MULPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd)) {
                    BE(c)->avx512->emit_v512_mask_mulpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_divpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd)) {
                    BE(c)->avx512->emit_v512_mask_divpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_CMP_MASK:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask_asm)) {
                    BE(c)->avx512->emit_v512_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask)) {
                    BE(c)->avx512->emit_v512_cmp_mask(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond);
                }
                break;

#define LOWER_V512_BINOP(OPCODE, FN) \
            case OPCODE: \
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, c->asm_st.out); \
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
                    BE(c)->avx512->emit_##FN(c, phys_dst, phys_src1, phys_src2, (int)instr->cond); \
                } \
                break;

            LOWER_V512_BINOP(OP_V512_PADDD, v512_paddd)
            LOWER_V512_BINOP(OP_V512_PSUBD, v512_psubd)
            LOWER_V512_BINOP(OP_V512_PMULLD, v512_pmulld)
            LOWER_V512_BINOP(OP_V512_PADDQ, v512_paddq)
            LOWER_V512_BINOP(OP_V512_PSUBQ, v512_psubq)
            LOWER_V512_BINOP(OP_V512_PMULLQ, v512_pmullq)
            LOWER_V512_BINOP(OP_V512_PANDD, v512_pandd)
            LOWER_V512_BINOP(OP_V512_PORD, v512_pord)
            LOWER_V512_BINOP(OP_V512_PXORD, v512_pxord)
            LOWER_V512_BINOP(OP_V512_PANDND, v512_pandnd)
            LOWER_V512_BINOP(OP_V512_PADDB, v512_paddb)
            LOWER_V512_BINOP(OP_V512_PSUBB, v512_psubb)
            LOWER_V512_BINOP(OP_V512_PADDW, v512_paddw)
            LOWER_V512_BINOP(OP_V512_PSUBW, v512_psubw)
            LOWER_V512_BINOP(OP_V512_PMULLW, v512_pmullw)
            LOWER_V512_BINOP(OP_V512_PMINSD, v512_pminsd)
            LOWER_V512_BINOP(OP_V512_PMAXSD, v512_pmaxsd)
            LOWER_V512_BINOP(OP_V512_PMINUD, v512_pminud)
            LOWER_V512_BINOP(OP_V512_PMAXUD, v512_pmaxud)
            LOWER_V512_BINOP(OP_V512_PMAXUB, v512_pmaxub)
            LOWER_V512_BINOP(OP_V512_PERMD, v512_permd)
            LOWER_V512_BINOP(OP_V512_PERMPS, v512_permps)
            LOWER_V512_BINOP(OP_V512_MINPS, v512_minps)
            LOWER_V512_BINOP(OP_V512_MAXPS, v512_maxps)
            LOWER_V512_BINOP(OP_V512_MINPD, v512_minpd)
            LOWER_V512_BINOP(OP_V512_MAXPD, v512_maxpd)
            LOWER_V512_BINOP(OP_V512_PMINSQ, v512_pminsq)
            LOWER_V512_BINOP(OP_V512_PMAXSQ, v512_pmaxsq)
            LOWER_V512_BINOP(OP_V512_PMINUQ, v512_pminuq)
            LOWER_V512_BINOP(OP_V512_PMAXUQ, v512_pmaxuq)
            LOWER_V512_BINOP(OP_V512_PSLLVD, v512_psllvd)
            LOWER_V512_BINOP(OP_V512_PSRLVD, v512_psrlvd)
            LOWER_V512_BINOP(OP_V512_PSRAVD, v512_psravd)
            LOWER_V512_BINOP(OP_V512_PSLLVQ, v512_psllvq)
            LOWER_V512_BINOP(OP_V512_PSRLVQ, v512_psrlvq)
            LOWER_V512_BINOP(OP_V512_PSRAVQ, v512_psravq)
            LOWER_V512_BINOP(OP_V512_CVTNE2PS2BF16, v512_cvtne2ps2bf16)
            LOWER_V512_BINOP(OP_V512_DPBF16PS, v512_dpbf16ps)
            LOWER_V512_BINOP(OP_V512_FMADD231PH, v512_fmadd231ph)
            LOWER_V512_BINOP(OP_V512_COMIEQSH, v512_comieqsh)
            LOWER_V512_BINOP(OP_V512_COMILTSH, v512_comiltsh)
            LOWER_V512_BINOP(OP_V512_COMILESH, v512_comilesh)
            LOWER_V512_BINOP(OP_V512_COMIGTSH, v512_comigtsh)
            LOWER_V512_BINOP(OP_V512_COMIGESH, v512_comigesh)
            LOWER_V512_BINOP(OP_V512_COMINEQSH, v512_comineqsh)
            LOWER_V512_BINOP(OP_V512_CVTSI2SH, v512_cvtsi2sh)
            LOWER_V512_BINOP(OP_V512_CVTSI642SH, v512_cvtsi642sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SI, v512_cvtsh2si)
            LOWER_V512_BINOP(OP_V512_CVTSH2SI64, v512_cvtsh2si64)
            LOWER_V512_BINOP(OP_V512_CVTTSH2SI, v512_cvttsh2si)
            LOWER_V512_BINOP(OP_V512_CVTTSH2SI64, v512_cvttsh2si64)
            LOWER_V512_BINOP(OP_V512_ADDSH, v512_addsh)
            LOWER_V512_BINOP(OP_V512_SUBSH, v512_subsh)
            LOWER_V512_BINOP(OP_V512_MULSH, v512_mulsh)
            LOWER_V512_BINOP(OP_V512_DIVSH, v512_divsh)
            LOWER_V512_BINOP(OP_V512_MINSH, v512_minsh)
            LOWER_V512_BINOP(OP_V512_MAXSH, v512_maxsh)
            LOWER_V512_BINOP(OP_V512_SQRTSH, v512_sqrtsh)
            LOWER_V512_BINOP(OP_V512_CVTSS2SH, v512_cvtss2sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SS, v512_cvtsh2ss)
            LOWER_V512_BINOP(OP_V512_CVTSD2SH, v512_cvtsd2sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SD, v512_cvtsh2sd)
            LOWER_V512_BINOP(OP_V512_FMADD132SH, v512_fmadd132sh)
            LOWER_V512_BINOP(OP_V512_FMSUB132SH, v512_fmsub132sh)
            LOWER_V512_BINOP(OP_V512_FNMADD132SH, v512_fnmadd132sh)
            LOWER_V512_BINOP(OP_V512_FNMSUB132SH, v512_fnmsub132sh)
            LOWER_V512_BINOP(OP_V512_FMADDCPH, v512_fmaddcph)
            LOWER_V512_BINOP(OP_V512_FCMADDCPH, v512_fcmaddcph)
            LOWER_V512_BINOP(OP_V512_MULCPH, v512_mulcph)
            LOWER_V512_BINOP(OP_V512_CMULCPH, v512_cmulcph)
            LOWER_V512_BINOP(OP_V512_MAXPH, v512_maxph)
            LOWER_V512_BINOP(OP_V512_MINPH, v512_minph)
            LOWER_V512_BINOP(OP_V512_DIVPH, v512_divph)
            LOWER_V512_BINOP(OP_V512_MULPH, v512_mulph)
            LOWER_V512_BINOP(OP_V512_SUBPH, v512_subph)
            LOWER_V512_BINOP(OP_V512_ADDPH, v512_addph)
            LOWER_V512_BINOP(OP_V512_PERMI2B, v512_permi2b)
            LOWER_V512_BINOP(OP_V512_PERMT2B, v512_permt2b)
            LOWER_V512_BINOP(OP_V512_MULTISHIFTQB, v512_multishiftqb)
            LOWER_V512_BINOP(OP_V512_PERMB, v512_permb)
            LOWER_V512_BINOP(OP_V512_DPWSSDS, v512_dpwssds)
            LOWER_V512_BINOP(OP_V512_DPWSSD, v512_dpwssd)
            LOWER_V512_BINOP(OP_V512_DPBUSDS, v512_dpbusds)
            LOWER_V512_BINOP(OP_V512_DPBUSD, v512_dpbusd)
            LOWER_V512_BINOP(OP_V512_MADD52LO, v512_madd52lo)
#undef LOWER_V512_BINOP

#define LOWER_V512_UNOP(OPCODE, FN) \
            case OPCODE: \
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, (int)instr->cond, c->asm_st.out); \
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
                    BE(c)->avx512->emit_##FN(c, phys_dst, phys_src1, (int)instr->cond); \
                } \
                break;

            LOWER_V512_UNOP(OP_V512_CONFLICTD, v512_conflictd)
            LOWER_V512_UNOP(OP_V512_CONFLICTQ, v512_conflictq)
            LOWER_V512_UNOP(OP_V512_CVTDQ2PS, v512_cvtdq2ps)
            LOWER_V512_UNOP(OP_V512_CVTPS2DQ, v512_cvtps2dq)
            LOWER_V512_UNOP(OP_V512_CVTTPS2DQ, v512_cvttps2dq)
            LOWER_V512_UNOP(OP_V512_SQRTPS, v512_sqrtps)
            LOWER_V512_UNOP(OP_V512_SQRTPD, v512_sqrtpd)
            LOWER_V512_UNOP(OP_V512_PABSD, v512_pabsd)
            LOWER_V512_UNOP(OP_V512_PABSQ, v512_pabsq)
            LOWER_V512_UNOP(OP_V512_CVTNEPS2BF16, v512_cvtneps2bf16)
            LOWER_V512_UNOP(OP_V512_SQRTPH, v512_sqrtph)
            LOWER_V512_UNOP(OP_V512_CVTPS2PHX, v512_cvtps2phx)
            LOWER_V512_UNOP(OP_V512_CVTPH2PSX, v512_cvtph2psx)
            LOWER_V512_UNOP(OP_V512_CVTW2PH, v512_cvtw2ph)
            LOWER_V512_UNOP(OP_V512_CVTPH2W, v512_cvtph2w)
            LOWER_V512_UNOP(OP_V512_CVTTPH2W, v512_cvttph2w)
            LOWER_V512_UNOP(OP_V512_POPCNTQ, v512_popcntq)
            LOWER_V512_UNOP(OP_V512_POPCNTD, v512_popcntd)
            LOWER_V512_UNOP(OP_V512_COMPRESSW, v512_compressw)
            LOWER_V512_UNOP(OP_V512_COMPRESSB, v512_compressb)
            LOWER_V512_UNOP(OP_V512_EXPANDW, v512_expandw)
            LOWER_V512_UNOP(OP_V512_EXPANDB, v512_expandb)
            LOWER_V512_UNOP(OP_V512_EXPANDD, v512_expandd)
            LOWER_V512_UNOP(OP_V512_EXPANDQ, v512_expandq)
            LOWER_V512_UNOP(OP_V512_COMPRESSD, v512_compressd)
            LOWER_V512_UNOP(OP_V512_COMPRESSQ, v512_compressq)
#undef LOWER_V512_UNOP

            case OP_V512_GATHERDPS:
            case OP_V512_PGATHERDD:
            case OP_V512_GATHERQPD:
            case OP_V512_PGATHERQQ: {
                int op_type = 0;
                if (instr->op == OP_V512_PGATHERDD) op_type = 1;
                else if (instr->op == OP_V512_GATHERQPD) op_type = 2;
                else if (instr->op == OP_V512_PGATHERQQ) op_type = 3;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather_asm)) {
                    BE(c)->avx512->emit_v512_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather)) {
                    BE(c)->avx512->emit_v512_gather(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_SCATTERDPS:
            case OP_V512_PSCATTERDD:
            case OP_V512_SCATTERQPD:
            case OP_V512_PSCATTERQQ: {
                int op_type = 0;
                if (instr->op == OP_V512_PSCATTERDD) op_type = 1;
                else if (instr->op == OP_V512_SCATTERQPD) op_type = 2;
                else if (instr->op == OP_V512_PSCATTERQQ) op_type = 3;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter_asm)) {
                    BE(c)->avx512->emit_v512_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter)) {
                    BE(c)->avx512->emit_v512_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_BROADCASTSS:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss_asm)) {
                    BE(c)->avx512->emit_v512_broadcastss_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss)) {
                    BE(c)->avx512->emit_v512_broadcastss(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_BROADCASTSD:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd_asm)) {
                    BE(c)->avx512->emit_v512_broadcastsd_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd)) {
                    BE(c)->avx512->emit_v512_broadcastsd(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPS_ROUND) ? 1 : ((instr->op == OP_V512_MULPS_ROUND) ? 2 : ((instr->op == OP_V512_DIVPS_ROUND) ? 3 : 0));
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps_asm)) {
                    BE(c)->avx512->emit_v512_round_ps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps)) {
                    BE(c)->avx512->emit_v512_round_ps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPD_ROUND) ? 1 : ((instr->op == OP_V512_MULPD_ROUND) ? 2 : ((instr->op == OP_V512_DIVPD_ROUND) ? 3 : 0));
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd_asm)) {
                    BE(c)->avx512->emit_v512_round_pd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd)) {
                    BE(c)->avx512->emit_v512_round_pd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPS_BCAST) ? 1 : ((instr->op == OP_V512_MULPS_BCAST) ? 2 : ((instr->op == OP_V512_DIVPS_BCAST) ? 3 : 0));
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 0, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 0, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPD_BCAST) ? 1 : ((instr->op == OP_V512_MULPD_BCAST) ? 2 : ((instr->op == OP_V512_DIVPD_BCAST) ? 3 : 0));
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 1, op_type, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 1, op_type);
                }
                break;
            }

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
