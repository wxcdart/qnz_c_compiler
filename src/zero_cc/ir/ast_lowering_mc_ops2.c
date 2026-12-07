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

int mc_emit_chunk3(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_VSUBSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubsd_asm)) {
                    BE(c)->simd128->emit_vsubsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_sub) {
                    BE(c)->core.emit_fp_sub(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulsd_asm)) {
                    BE(c)->simd128->emit_vmulsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_mul) {
                    BE(c)->core.emit_fp_mul(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivsd_asm)) {
                    BE(c)->simd128->emit_vdivsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_div) {
                    BE(c)->core.emit_fp_div(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vaddpd_asm)) {
                    BE(c)->simd128->emit_vaddpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vaddpd) {
                    BE(c)->core.emit_vaddpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubpd_asm)) {
                    BE(c)->simd128->emit_vsubpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vsubpd) {
                    BE(c)->core.emit_vsubpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulpd_asm)) {
                    BE(c)->simd128->emit_vmulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmulpd) {
                    BE(c)->core.emit_vmulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivpd_asm)) {
                    BE(c)->simd128->emit_vdivpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vdivpd) {
                    BE(c)->core.emit_vdivpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDB:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddb_asm)) {
                    BE(c)->simd128->emit_vpaddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddb) {
                    BE(c)->core.emit_vpaddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBB:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubb_asm)) {
                    BE(c)->simd128->emit_vpsubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubb) {
                    BE(c)->core.emit_vpsubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddw_asm)) {
                    BE(c)->simd128->emit_vpaddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddw) {
                    BE(c)->core.emit_vpaddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubw_asm)) {
                    BE(c)->simd128->emit_vpsubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubw) {
                    BE(c)->core.emit_vpsubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpmullw_asm)) {
                    BE(c)->simd128->emit_vpmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpmullw) {
                    BE(c)->core.emit_vpmullw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddd_asm)) {
                    BE(c)->simd128->emit_vpaddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddd) {
                    BE(c)->core.emit_vpaddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubd_asm)) {
                    BE(c)->simd128->emit_vpsubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubd) {
                    BE(c)->core.emit_vpsubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpmulld_asm)) {
                    BE(c)->simd128->emit_vpmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpmulld) {
                    BE(c)->core.emit_vpmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMOVSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovss_asm)) {
                    BE(c)->simd128->emit_vmovss_asm(c, phys_dst, phys_src1, c->asm_out);
                }
                break;

            case OP_VMOVAPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovaps_asm)) {
                    BE(c)->simd128->emit_vmovaps_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VMOVAPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovapd_asm)) {
                    BE(c)->simd128->emit_vmovapd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VAND:
            case OP_VANDPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vandps_asm)) {
                    BE(c)->simd128->emit_vandps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vandps) {
                    BE(c)->core.emit_vandps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VOR:
            case OP_VORPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vorps_asm)) {
                    BE(c)->simd128->emit_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vorps) {
                    BE(c)->core.emit_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VXOR:
            case OP_VXORPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vxorps_asm)) {
                    BE(c)->simd128->emit_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vxorps) {
                    BE(c)->core.emit_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSHUFPS:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vshufps_asm)) {
                    BE(c)->rvv->emit_vshufps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                }
                break;

            /* =========================================================================
             * 256-bit AVX/AVX2 Instruction Emission
             * ========================================================================= */
            case OP_V256_LOAD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load_asm)) {
                    BE(c)->simd256->emit_v256_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load)) {
                    BE(c)->simd256->emit_v256_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V256_STORE:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store_asm)) {
                    BE(c)->simd256->emit_v256_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store)) {
                    BE(c)->simd256->emit_v256_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V256_ADDPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps_asm)) {
                    BE(c)->simd256->emit_v256_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps)) {
                    BE(c)->simd256->emit_v256_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps_asm)) {
                    BE(c)->simd256->emit_v256_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps)) {
                    BE(c)->simd256->emit_v256_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps_asm)) {
                    BE(c)->simd256->emit_v256_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps)) {
                    BE(c)->simd256->emit_v256_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps_asm)) {
                    BE(c)->simd256->emit_v256_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps)) {
                    BE(c)->simd256->emit_v256_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ADDPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd_asm)) {
                    BE(c)->simd256->emit_v256_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd)) {
                    BE(c)->simd256->emit_v256_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd_asm)) {
                    BE(c)->simd256->emit_v256_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd)) {
                    BE(c)->simd256->emit_v256_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd_asm)) {
                    BE(c)->simd256->emit_v256_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd)) {
                    BE(c)->simd256->emit_v256_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd_asm)) {
                    BE(c)->simd256->emit_v256_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd)) {
                    BE(c)->simd256->emit_v256_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ANDPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps_asm)) {
                    BE(c)->simd256->emit_v256_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps)) {
                    BE(c)->simd256->emit_v256_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VORPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps_asm)) {
                    BE(c)->simd256->emit_v256_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps)) {
                    BE(c)->simd256->emit_v256_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VXORPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps_asm)) {
                    BE(c)->simd256->emit_v256_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps)) {
                    BE(c)->simd256->emit_v256_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ZEROUPPER:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper_asm)) {
                    BE(c)->simd256->emit_v256_zeroupper_asm(c, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper)) {
                    BE(c)->simd256->emit_v256_zeroupper(c);
                }
                break;

            case OP_V256_PADDB:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb_asm)) {
                    BE(c)->simd256->emit_v256_paddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb)) {
                    BE(c)->simd256->emit_v256_paddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBB:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb_asm)) {
                    BE(c)->simd256->emit_v256_psubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb)) {
                    BE(c)->simd256->emit_v256_psubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw_asm)) {
                    BE(c)->simd256->emit_v256_paddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw)) {
                    BE(c)->simd256->emit_v256_paddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw_asm)) {
                    BE(c)->simd256->emit_v256_psubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw)) {
                    BE(c)->simd256->emit_v256_psubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw_asm)) {
                    BE(c)->simd256->emit_v256_pmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw)) {
                    BE(c)->simd256->emit_v256_pmullw(c, phys_dst, phys_src1, phys_src2);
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

int mc_emit_chunk4(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_V256_PADDD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd_asm)) {
                    BE(c)->simd256->emit_v256_paddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd)) {
                    BE(c)->simd256->emit_v256_paddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd_asm)) {
                    BE(c)->simd256->emit_v256_psubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd)) {
                    BE(c)->simd256->emit_v256_psubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld_asm)) {
                    BE(c)->simd256->emit_v256_pmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld)) {
                    BE(c)->simd256->emit_v256_pmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDQ:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq_asm)) {
                    BE(c)->simd256->emit_v256_paddq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq)) {
                    BE(c)->simd256->emit_v256_paddq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBQ:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq_asm)) {
                    BE(c)->simd256->emit_v256_psubq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq)) {
                    BE(c)->simd256->emit_v256_psubq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PAND:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand_asm)) {
                    BE(c)->simd256->emit_v256_pand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand)) {
                    BE(c)->simd256->emit_v256_pand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_POR:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por_asm)) {
                    BE(c)->simd256->emit_v256_por_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por)) {
                    BE(c)->simd256->emit_v256_por(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PXOR:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor_asm)) {
                    BE(c)->simd256->emit_v256_pxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor)) {
                    BE(c)->simd256->emit_v256_pxor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            /* =========================================================================
             * 512-bit AVX-512 Instruction Emission
             * ========================================================================= */
            case OP_V512_LOAD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load_asm)) {
                    BE(c)->avx512->emit_v512_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load)) {
                    BE(c)->avx512->emit_v512_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V512_STORE:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store_asm)) {
                    BE(c)->avx512->emit_v512_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store)) {
                    BE(c)->avx512->emit_v512_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V512_ADDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps_asm)) {
                    BE(c)->avx512->emit_v512_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps)) {
                    BE(c)->avx512->emit_v512_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps_asm)) {
                    BE(c)->avx512->emit_v512_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps)) {
                    BE(c)->avx512->emit_v512_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps)) {
                    BE(c)->avx512->emit_v512_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps_asm)) {
                    BE(c)->avx512->emit_v512_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps)) {
                    BE(c)->avx512->emit_v512_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ADDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd_asm)) {
                    BE(c)->avx512->emit_v512_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd)) {
                    BE(c)->avx512->emit_v512_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd_asm)) {
                    BE(c)->avx512->emit_v512_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd)) {
                    BE(c)->avx512->emit_v512_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd)) {
                    BE(c)->avx512->emit_v512_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd_asm)) {
                    BE(c)->avx512->emit_v512_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd)) {
                    BE(c)->avx512->emit_v512_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ANDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps_asm)) {
                    BE(c)->avx512->emit_v512_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps)) {
                    BE(c)->avx512->emit_v512_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VORPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps_asm)) {
                    BE(c)->avx512->emit_v512_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps)) {
                    BE(c)->avx512->emit_v512_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VXORPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps_asm)) {
                    BE(c)->avx512->emit_v512_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps)) {
                    BE(c)->avx512->emit_v512_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_KMOVW_TO_K1:
                if (instr->imm != 0 && c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide_asm(c, phys_src1, (int)instr->imm, c->asm_out);
                } else if (instr->imm != 0 && !c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide(c, phys_src1, (int)instr->imm);
                } else if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_asm(c, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1)) {
                    BE(c)->avx512->emit_kmov_to_k1(c, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K1:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1_asm)) {
                    BE(c)->avx512->emit_kmov_from_k1_asm(c, phys_dst, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1)) {
                    BE(c)->avx512->emit_kmov_from_k1(c, phys_dst);
                }
                break;

            case OP_KMOVW_TO_K:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k_asm)) {
                    BE(c)->avx512->emit_kmov_to_k_asm(c, (int)instr->imm, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k)) {
                    BE(c)->avx512->emit_kmov_to_k(c, (int)instr->imm, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k_asm)) {
                    BE(c)->avx512->emit_kmov_from_k_asm(c, phys_dst, (int)(instr->imm & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k)) {
                    BE(c)->avx512->emit_kmov_from_k(c, phys_dst, (int)(instr->imm & 7));
                }
                break;

            case OP_KMOVW_KK:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk_asm)) {
                    BE(c)->avx512->emit_kmov_kk_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk)) {
                    BE(c)->avx512->emit_kmov_kk(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KANDW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kand_asm)) {
                    BE(c)->avx512->emit_kand_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kand)) {
                    BE(c)->avx512->emit_kand(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KORW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kor_asm)) {
                    BE(c)->avx512->emit_kor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kor)) {
                    BE(c)->avx512->emit_kor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KXORW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kxor_asm)) {
                    BE(c)->avx512->emit_kxor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kxor)) {
                    BE(c)->avx512->emit_kxor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KNOTW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_knot_asm)) {
                    BE(c)->avx512->emit_knot_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_knot)) {
                    BE(c)->avx512->emit_knot(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KORTESTW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kortest_asm)) {
                    BE(c)->avx512->emit_kortest_asm(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kortest)) {
                    BE(c)->avx512->emit_kortest(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3));
                }
                break;

            case OP_V512_BLENDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps_asm)) {
                    BE(c)->avx512->emit_v512_blendps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps)) {
                    BE(c)->avx512->emit_v512_blendps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_BLENDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd_asm)) {
                    BE(c)->avx512->emit_v512_blendpd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd)) {
                    BE(c)->avx512->emit_v512_blendpd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_MASK_LOAD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load_asm)) {
                    BE(c)->avx512->emit_v512_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load)) {
                    BE(c)->avx512->emit_v512_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_STORE:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store_asm)) {
                    BE(c)->avx512->emit_v512_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store)) {
                    BE(c)->avx512->emit_v512_mask_store(c, phys_src2, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_ADDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps_asm)) {
                    BE(c)->avx512->emit_v512_mask_addps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps)) {
                    BE(c)->avx512->emit_v512_mask_addps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps_asm)) {
                    BE(c)->avx512->emit_v512_mask_subps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps)) {
                    BE(c)->avx512->emit_v512_mask_subps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_MULPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps)) {
                    BE(c)->avx512->emit_v512_mask_mulps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps_asm)) {
                    BE(c)->avx512->emit_v512_mask_divps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps)) {
                    BE(c)->avx512->emit_v512_mask_divps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_ADDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_addpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd)) {
                    BE(c)->avx512->emit_v512_mask_addpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_subpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd)) {
                    BE(c)->avx512->emit_v512_mask_subpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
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

int mc_emit_chunk5(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {
            case OP_V512_MASK_MULPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd)) {
                    BE(c)->avx512->emit_v512_mask_mulpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_divpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd)) {
                    BE(c)->avx512->emit_v512_mask_divpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_CMP_MASK:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask_asm)) {
                    BE(c)->avx512->emit_v512_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask)) {
                    BE(c)->avx512->emit_v512_cmp_mask(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond);
                }
                break;

#define LOWER_V512_BINOP(OPCODE, FN) \
            case OPCODE: \
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, c->asm_out); \
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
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
#undef LOWER_V512_BINOP

#define LOWER_V512_UNOP(OPCODE, FN) \
            case OPCODE: \
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, (int)instr->cond, c->asm_out); \
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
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
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather_asm)) {
                    BE(c)->avx512->emit_v512_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather)) {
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
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter_asm)) {
                    BE(c)->avx512->emit_v512_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter)) {
                    BE(c)->avx512->emit_v512_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_BROADCASTSS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss_asm)) {
                    BE(c)->avx512->emit_v512_broadcastss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss)) {
                    BE(c)->avx512->emit_v512_broadcastss(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_BROADCASTSD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd_asm)) {
                    BE(c)->avx512->emit_v512_broadcastsd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd)) {
                    BE(c)->avx512->emit_v512_broadcastsd(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPS_ROUND) ? 1 : ((instr->op == OP_V512_MULPS_ROUND) ? 2 : ((instr->op == OP_V512_DIVPS_ROUND) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps_asm)) {
                    BE(c)->avx512->emit_v512_round_ps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps)) {
                    BE(c)->avx512->emit_v512_round_ps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPD_ROUND) ? 1 : ((instr->op == OP_V512_MULPD_ROUND) ? 2 : ((instr->op == OP_V512_DIVPD_ROUND) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd_asm)) {
                    BE(c)->avx512->emit_v512_round_pd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd)) {
                    BE(c)->avx512->emit_v512_round_pd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPS_BCAST) ? 1 : ((instr->op == OP_V512_MULPS_BCAST) ? 2 : ((instr->op == OP_V512_DIVPS_BCAST) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 0, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 0, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPD_BCAST) ? 1 : ((instr->op == OP_V512_MULPD_BCAST) ? 2 : ((instr->op == OP_V512_DIVPD_BCAST) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 1, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 1, op_type);
                }
                break;
            }

            case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS:
            case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD:
            case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS:
            case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD: {
                int vl = (instr->op >= OP_V256_MASK_ADDPS) ? 1 : 0;
                int is_double = (instr->op >= OP_V128_MASK_ADDPD && instr->op <= OP_V128_MASK_DIVPD) ||
                                (instr->op >= OP_V256_MASK_ADDPD && instr->op <= OP_V256_MASK_DIVPD);
                int op_type = 0;
                if (instr->op == OP_V128_MASK_SUBPS || instr->op == OP_V128_MASK_SUBPD ||
                    instr->op == OP_V256_MASK_SUBPS || instr->op == OP_V256_MASK_SUBPD) op_type = 1;
                else if (instr->op == OP_V128_MASK_MULPS || instr->op == OP_V128_MASK_MULPD ||
                         instr->op == OP_V256_MASK_MULPS || instr->op == OP_V256_MASK_MULPD) op_type = 2;
                else if (instr->op == OP_V128_MASK_DIVPS || instr->op == OP_V128_MASK_DIVPD ||
                         instr->op == OP_V256_MASK_DIVPS || instr->op == OP_V256_MASK_DIVPD) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith_asm)) {
                    BE(c)->avx512->emit_vl_mask_arith_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith)) {
                    BE(c)->avx512->emit_vl_mask_arith(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl);
                }
                break;
            }

            case OP_V128_MASK_PINT: case OP_V256_MASK_PINT: {
                int vl = (instr->op == OP_V256_MASK_PINT) ? 1 : 0;
                int alu = (int)(instr->imm & 0xF);
                int iesz = (instr->imm & 0x40) ? 1 : (instr->imm & 0x80) ? 2 : (instr->imm & 0x10) ? 8 : 4;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int_asm)) {
                    BE(c)->avx512->emit_vl_mask_int_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int)) {
                    BE(c)->avx512->emit_vl_mask_int(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl);
                }
                break;
            }

            case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: {
                int vl = (instr->op == OP_V256_CMP_MASK) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask_asm)) {
                    BE(c)->avx512->emit_vl_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask)) {
                    BE(c)->avx512->emit_vl_cmp_mask(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_BLEND: case OP_V256_BLEND: {
                int vl = (instr->op == OP_V256_BLEND) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend_asm)) {
                    BE(c)->avx512->emit_vl_blend_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend)) {
                    BE(c)->avx512->emit_vl_blend(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl);
                }
                break;
            }

            case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD: {
                int vl = (instr->op == OP_V256_MASK_LOAD) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load_asm)) {
                    BE(c)->avx512->emit_vl_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load)) {
                    BE(c)->avx512->emit_vl_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: {
                int vl = (instr->op == OP_V256_MASK_STORE) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store_asm)) {
                    BE(c)->avx512->emit_vl_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store)) {
                    BE(c)->avx512->emit_vl_mask_store(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST:
            case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST:
            case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST:
            case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST: {
                int vl = (instr->op >= OP_V256_ADDPS_BCAST) ? 1 : 0;
                int is_double = (instr->op >= OP_V128_ADDPD_BCAST && instr->op <= OP_V128_DIVPD_BCAST) ||
                                (instr->op >= OP_V256_ADDPD_BCAST && instr->op <= OP_V256_DIVPD_BCAST);
                int op_type = 0;
                if (instr->op == OP_V128_SUBPS_BCAST || instr->op == OP_V128_SUBPD_BCAST ||
                    instr->op == OP_V256_SUBPS_BCAST || instr->op == OP_V256_SUBPD_BCAST) op_type = 1;
                else if (instr->op == OP_V128_MULPS_BCAST || instr->op == OP_V128_MULPD_BCAST ||
                         instr->op == OP_V256_MULPS_BCAST || instr->op == OP_V256_MULPD_BCAST) op_type = 2;
                else if (instr->op == OP_V128_DIVPS_BCAST || instr->op == OP_V128_DIVPD_BCAST ||
                         instr->op == OP_V256_DIVPS_BCAST || instr->op == OP_V256_DIVPD_BCAST) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith_asm)) {
                    BE(c)->avx512->emit_vl_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith)) {
                    BE(c)->avx512->emit_vl_bcast_arith(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl);
                }
                break;
            }

            /* ARM SVE Scalable Vector Extension (Sprint 203) */
            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
