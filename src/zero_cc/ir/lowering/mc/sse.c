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

/* Sprint 377: SSE and SSE2 scalar and packed ops, 128-bit integer vectors. */

int zc_mc_emit_sse(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {

            /* =========================================================================
             * Vector Instruction Emission (SSE2/NEON/RVV)
             * ========================================================================= */

            case OP_VLOAD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    /* Assembly mode: emit textual assembly */
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                    /* JIT binary mode: emit machine code directly */
                    BE(c)->simd128->emit_vload(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VLOADSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vloadss) {
                    /* Scalar 4-byte float load (movss) */
                    BE(c)->core.emit_vloadss(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VLOADSD:
                if (c->tgt.isa == ISA_X86_64 && instr->temp_src2 != TEMP_NONE) {
                    x86_emit_vloadsd_indexed(c, phys_dst, phys_src1, phys_src2, instr->imm64 == 3 ? 3 : 0);
                } else if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vloadsd) {
                    /* Scalar 8-byte float load (movsd) */
                    BE(c)->core.emit_vloadsd(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORE:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    /* Assembly mode: emit textual assembly: emit_vstore_asm(c, src_val, base, offset, out) */
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vstore)) {
                    /* JIT binary mode: emit machine code directly: emit_vstore(c, src_val, base, offset) */
                    BE(c)->simd128->emit_vstore(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vstoress) {
                    /* Scalar 4-byte float store (movss) */
                    BE(c)->core.emit_vstoress(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vstoredsd) {
                    /* Scalar 8-byte float store (movsd) */
                    BE(c)->core.emit_vstoredsd(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VADDSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vaddss_asm)) {
                    BE(c)->simd128->emit_vaddss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vaddps) {
                    /* Use VADDPS for scalar too (lower 32 bits) */
                    BE(c)->core.emit_vaddps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vsubss_asm)) {
                    BE(c)->simd128->emit_vsubss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vsubps) {
                    BE(c)->core.emit_vsubps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmulss_asm)) {
                    BE(c)->simd128->emit_vmulss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vmulps) {
                    BE(c)->core.emit_vmulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vdivss_asm)) {
                    BE(c)->simd128->emit_vdivss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vdivps) {
                    BE(c)->core.emit_vdivps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vaddps_asm)) {
                    BE(c)->simd128->emit_vaddps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vaddps) {
                    BE(c)->core.emit_vaddps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vsubps_asm)) {
                    BE(c)->simd128->emit_vsubps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vsubps) {
                    BE(c)->core.emit_vsubps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmulps_asm)) {
                    BE(c)->simd128->emit_vmulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vmulps) {
                    BE(c)->core.emit_vmulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vdivps_asm)) {
                    BE(c)->simd128->emit_vdivps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vdivps) {
                    BE(c)->core.emit_vdivps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDSD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vaddsd_asm)) {
                    BE(c)->simd128->emit_vaddsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_fp_add) {
                    BE(c)->core.emit_fp_add(c, phys_dst, phys_src1, phys_src2);
                }
                break;

                return 0;
            case OP_VSUBSD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vsubsd_asm)) {
                    BE(c)->simd128->emit_vsubsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_fp_sub) {
                    BE(c)->core.emit_fp_sub(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULSD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmulsd_asm)) {
                    BE(c)->simd128->emit_vmulsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_fp_mul) {
                    BE(c)->core.emit_fp_mul(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVSD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vdivsd_asm)) {
                    BE(c)->simd128->emit_vdivsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_fp_div) {
                    BE(c)->core.emit_fp_div(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDPD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vaddpd_asm)) {
                    BE(c)->simd128->emit_vaddpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vaddpd) {
                    BE(c)->core.emit_vaddpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBPD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vsubpd_asm)) {
                    BE(c)->simd128->emit_vsubpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vsubpd) {
                    BE(c)->core.emit_vsubpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULPD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmulpd_asm)) {
                    BE(c)->simd128->emit_vmulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vmulpd) {
                    BE(c)->core.emit_vmulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVPD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vdivpd_asm)) {
                    BE(c)->simd128->emit_vdivpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vdivpd) {
                    BE(c)->core.emit_vdivpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDB:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddb_asm)) {
                    BE(c)->simd128->emit_vpaddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpaddb) {
                    BE(c)->core.emit_vpaddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_X86_SSE2_PAIR:
                if (c->asm_st.emit) {
                    x86_emit_sse2_pair_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else {
                    x86_emit_sse2_pair(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_X86_CRYPTO128:
                if (c->asm_st.emit) {
                    x86_emit_crypto128_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else {
                    x86_emit_crypto128(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_VPSUBB:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubb_asm)) {
                    BE(c)->simd128->emit_vpsubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpsubb) {
                    BE(c)->core.emit_vpsubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDW:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddw_asm)) {
                    BE(c)->simd128->emit_vpaddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpaddw) {
                    BE(c)->core.emit_vpaddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBW:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubw_asm)) {
                    BE(c)->simd128->emit_vpsubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpsubw) {
                    BE(c)->core.emit_vpsubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLW:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpmullw_asm)) {
                    BE(c)->simd128->emit_vpmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpmullw) {
                    BE(c)->core.emit_vpmullw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddd_asm)) {
                    BE(c)->simd128->emit_vpaddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpaddd) {
                    BE(c)->core.emit_vpaddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubd_asm)) {
                    BE(c)->simd128->emit_vpsubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpsubd) {
                    BE(c)->core.emit_vpsubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vpmulld_asm)) {
                    BE(c)->simd128->emit_vpmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vpmulld) {
                    BE(c)->core.emit_vpmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMOVSS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmovss_asm)) {
                    BE(c)->simd128->emit_vmovss_asm(c, phys_dst, phys_src1, c->asm_st.out);
                }
                break;

            case OP_VMOVAPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmovaps_asm)) {
                    BE(c)->simd128->emit_vmovaps_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VMOVAPD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vmovapd_asm)) {
                    BE(c)->simd128->emit_vmovapd_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VAND:
            case OP_VANDPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vandps_asm)) {
                    BE(c)->simd128->emit_vandps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vandps) {
                    BE(c)->core.emit_vandps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VOR:
            case OP_VORPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vorps_asm)) {
                    BE(c)->simd128->emit_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vorps) {
                    BE(c)->core.emit_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VXOR:
            case OP_VXORPS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_vxorps_asm)) {
                    BE(c)->simd128->emit_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_st.out);
                } else if (!c->asm_st.emit && BE(c)->core.emit_vxorps) {
                    BE(c)->core.emit_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSHUFPS:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_vshufps_asm)) {
                    BE(c)->rvv->emit_vshufps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
                }
                break;

            /* Sprint 115m: raw 4-byte ABI-float access (no scalar-model
             * conversion) - JIT machine-code path only; the -S path is in
             * asm_emitter.c. */
            case OP_VLOADSS_RAW:
                if (!c->asm_st.emit && BE(c)->core.emit_vloadss_raw) {
                    BE(c)->core.emit_vloadss_raw(c, phys_dst + (instr->cond && c->tgt.isa == ISA_AARCH32 ? 16 : 0), phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESS_RAW:
                if (!c->asm_st.emit && BE(c)->core.emit_vstoress_raw) {
                    BE(c)->core.emit_vstoress_raw(c, phys_src2 + (instr->cond && c->tgt.isa == ISA_AARCH32 ? 16 : 0), phys_src1, instr->imm);
                }
                break;

            case OP_VCMPSS:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vcmpss_asm)) {
                    BE(c)->simd128->emit_vcmpss_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_st.out);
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
