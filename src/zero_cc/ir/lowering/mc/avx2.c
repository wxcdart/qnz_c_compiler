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

/* Sprint 377: AVX2 256-bit vector ops. */

int zc_mc_emit_avx2(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {

            /* =========================================================================
             * 256-bit AVX/AVX2 Instruction Emission
             * ========================================================================= */
            case OP_V256_LOAD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load_asm)) {
                    BE(c)->simd256->emit_v256_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load)) {
                    BE(c)->simd256->emit_v256_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V256_STORE:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store_asm)) {
                    BE(c)->simd256->emit_v256_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store)) {
                    BE(c)->simd256->emit_v256_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V256_ADDPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps_asm)) {
                    BE(c)->simd256->emit_v256_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps)) {
                    BE(c)->simd256->emit_v256_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps_asm)) {
                    BE(c)->simd256->emit_v256_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps)) {
                    BE(c)->simd256->emit_v256_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps_asm)) {
                    BE(c)->simd256->emit_v256_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps)) {
                    BE(c)->simd256->emit_v256_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps_asm)) {
                    BE(c)->simd256->emit_v256_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps)) {
                    BE(c)->simd256->emit_v256_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ADDPD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd_asm)) {
                    BE(c)->simd256->emit_v256_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd)) {
                    BE(c)->simd256->emit_v256_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd_asm)) {
                    BE(c)->simd256->emit_v256_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd)) {
                    BE(c)->simd256->emit_v256_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd_asm)) {
                    BE(c)->simd256->emit_v256_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd)) {
                    BE(c)->simd256->emit_v256_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd_asm)) {
                    BE(c)->simd256->emit_v256_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd)) {
                    BE(c)->simd256->emit_v256_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ANDPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps_asm)) {
                    BE(c)->simd256->emit_v256_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps)) {
                    BE(c)->simd256->emit_v256_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VORPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps_asm)) {
                    BE(c)->simd256->emit_v256_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps)) {
                    BE(c)->simd256->emit_v256_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VXORPS:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps_asm)) {
                    BE(c)->simd256->emit_v256_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps)) {
                    BE(c)->simd256->emit_v256_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ZEROUPPER:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper_asm)) {
                    BE(c)->simd256->emit_v256_zeroupper_asm(c, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper)) {
                    BE(c)->simd256->emit_v256_zeroupper(c);
                }
                break;

            case OP_V256_PADDB:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb_asm)) {
                    BE(c)->simd256->emit_v256_paddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb)) {
                    BE(c)->simd256->emit_v256_paddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBB:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb_asm)) {
                    BE(c)->simd256->emit_v256_psubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb)) {
                    BE(c)->simd256->emit_v256_psubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDW:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw_asm)) {
                    BE(c)->simd256->emit_v256_paddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw)) {
                    BE(c)->simd256->emit_v256_paddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBW:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw_asm)) {
                    BE(c)->simd256->emit_v256_psubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw)) {
                    BE(c)->simd256->emit_v256_psubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLW:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw_asm)) {
                    BE(c)->simd256->emit_v256_pmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw)) {
                    BE(c)->simd256->emit_v256_pmullw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

                return 0;
            case OP_V256_PADDD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd_asm)) {
                    BE(c)->simd256->emit_v256_paddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd)) {
                    BE(c)->simd256->emit_v256_paddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd_asm)) {
                    BE(c)->simd256->emit_v256_psubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd)) {
                    BE(c)->simd256->emit_v256_psubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLD:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld_asm)) {
                    BE(c)->simd256->emit_v256_pmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld)) {
                    BE(c)->simd256->emit_v256_pmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDQ:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq_asm)) {
                    BE(c)->simd256->emit_v256_paddq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq)) {
                    BE(c)->simd256->emit_v256_paddq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBQ:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq_asm)) {
                    BE(c)->simd256->emit_v256_psubq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq)) {
                    BE(c)->simd256->emit_v256_psubq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PAND:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand_asm)) {
                    BE(c)->simd256->emit_v256_pand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand)) {
                    BE(c)->simd256->emit_v256_pand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_POR:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por_asm)) {
                    BE(c)->simd256->emit_v256_por_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por)) {
                    BE(c)->simd256->emit_v256_por(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PXOR:
                if (c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor_asm)) {
                    BE(c)->simd256->emit_v256_pxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor)) {
                    BE(c)->simd256->emit_v256_pxor(c, phys_dst, phys_src1, phys_src2);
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
