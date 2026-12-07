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

/* Sprint 377: AVX-512 k-mask register ops. */

int zc_mc_emit_mask(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    switch (instr->op) {

            case OP_KMOVW_TO_K1:
                if (instr->imm != 0 && c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide_asm(c, phys_src1, (int)instr->imm, c->asm_st.out);
                } else if (instr->imm != 0 && !c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide(c, phys_src1, (int)instr->imm);
                } else if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_asm(c, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1)) {
                    BE(c)->avx512->emit_kmov_to_k1(c, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K1:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1_asm)) {
                    BE(c)->avx512->emit_kmov_from_k1_asm(c, phys_dst, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1)) {
                    BE(c)->avx512->emit_kmov_from_k1(c, phys_dst);
                }
                break;

            case OP_KMOVW_TO_K:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k_asm)) {
                    BE(c)->avx512->emit_kmov_to_k_asm(c, (int)instr->imm, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k)) {
                    BE(c)->avx512->emit_kmov_to_k(c, (int)instr->imm, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k_asm)) {
                    BE(c)->avx512->emit_kmov_from_k_asm(c, phys_dst, (int)(instr->imm & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k)) {
                    BE(c)->avx512->emit_kmov_from_k(c, phys_dst, (int)(instr->imm & 7));
                }
                break;

            case OP_KMOVW_KK:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk_asm)) {
                    BE(c)->avx512->emit_kmov_kk_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk)) {
                    BE(c)->avx512->emit_kmov_kk(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KANDW:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kand_asm)) {
                    BE(c)->avx512->emit_kand_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kand)) {
                    BE(c)->avx512->emit_kand(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KORW:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kor_asm)) {
                    BE(c)->avx512->emit_kor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kor)) {
                    BE(c)->avx512->emit_kor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KXORW:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kxor_asm)) {
                    BE(c)->avx512->emit_kxor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kxor)) {
                    BE(c)->avx512->emit_kxor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KNOTW:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_knot_asm)) {
                    BE(c)->avx512->emit_knot_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_knot)) {
                    BE(c)->avx512->emit_knot(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KORTESTW:
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kortest_asm)) {
                    BE(c)->avx512->emit_kortest_asm(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3), c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_kortest)) {
                    BE(c)->avx512->emit_kortest(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3));
                }
                break;

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    return 1;
}
