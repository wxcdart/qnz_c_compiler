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

/* Sprint 377: portable 128-bit vector masked, gather, scatter and compare ops. */

int zc_mc_emit_v128(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    int32_t spill_base_offset = m->spill_base_offset;
    switch (instr->op) {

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
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith_asm)) {
                    BE(c)->avx512->emit_vl_mask_arith_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith)) {
                    BE(c)->avx512->emit_vl_mask_arith(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl);
                }
                break;
            }

            case OP_V128_MASK_PINT: case OP_V256_MASK_PINT: {
                int vl = (instr->op == OP_V256_MASK_PINT) ? 1 : 0;
                int alu = (int)(instr->imm & 0xF);
                int iesz = (instr->imm & 0x40) ? 1 : (instr->imm & 0x80) ? 2 : (instr->imm & 0x10) ? 8 : 4;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int_asm)) {
                    BE(c)->avx512->emit_vl_mask_int_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int)) {
                    BE(c)->avx512->emit_vl_mask_int(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl);
                }
                break;
            }

            case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: {
                int vl = (instr->op == OP_V256_CMP_MASK) ? 1 : 0;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask_asm)) {
                    BE(c)->avx512->emit_vl_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask)) {
                    BE(c)->avx512->emit_vl_cmp_mask(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_BLEND: case OP_V256_BLEND: {
                int vl = (instr->op == OP_V256_BLEND) ? 1 : 0;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend_asm)) {
                    BE(c)->avx512->emit_vl_blend_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend)) {
                    BE(c)->avx512->emit_vl_blend(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl);
                }
                break;
            }

            case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD: {
                int vl = (instr->op == OP_V256_MASK_LOAD) ? 1 : 0;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load_asm)) {
                    BE(c)->avx512->emit_vl_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load)) {
                    BE(c)->avx512->emit_vl_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: {
                int vl = (instr->op == OP_V256_MASK_STORE) ? 1 : 0;
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store_asm)) {
                    BE(c)->avx512->emit_vl_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store)) {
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
                if (c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith_asm)) {
                    BE(c)->avx512->emit_vl_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith)) {
                    BE(c)->avx512->emit_vl_bcast_arith(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl);
                }
                break;
            }

            /* ARM SVE Scalable Vector Extension (Sprint 203) */
                return 0;

            /* Advanced SIMD Vector Reductions (Sprint 210) */
            case OP_V128_HADD:
                if (zc_sve_hadd_emit(c, instr, phys_dst, phys_src1, c->asm_st.emit ? c->asm_st.out : NULL)) break;
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd_asm)) BE(c)->simd128->emit_v128_hadd_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd)) BE(c)->simd128->emit_v128_hadd(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                break;

            case OP_V128_HMIN:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin_asm)) {
                    BE(c)->simd128->emit_v128_hmin_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin)) {
                    BE(c)->simd128->emit_v128_hmin(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_HMAX:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax_asm)) {
                    BE(c)->simd128->emit_v128_hmax_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax)) {
                    BE(c)->simd128->emit_v128_hmax(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_LOAD_STRIDED:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided_asm)) {
                    BE(c)->simd128->emit_v128_load_strided_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided)) {
                    BE(c)->simd128->emit_v128_load_strided(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_STORE_STRIDED:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided_asm)) {
                    BE(c)->simd128->emit_v128_store_strided_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided)) {
                    BE(c)->simd128->emit_v128_store_strided(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_LOAD_WIDEN:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_widen_asm)) {
                    BE(c)->simd128->emit_v128_load_widen_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_widen)) {
                    BE(c)->simd128->emit_v128_load_widen(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_STORE_NARROW:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_narrow_asm)) {
                    BE(c)->simd128->emit_v128_store_narrow_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_narrow)) {
                    BE(c)->simd128->emit_v128_store_narrow(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_GATHER:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather_asm)) {
                    BE(c)->simd128->emit_v128_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather)) {
                    BE(c)->simd128->emit_v128_gather(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

                return 0;
            case OP_V128_SCATTER:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter_asm)) {
                    BE(c)->simd128->emit_v128_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter)) {
                    BE(c)->simd128->emit_v128_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V128_CMP:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp_asm)) {
                    BE(c)->simd128->emit_v128_cmp_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp)) {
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
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select_asm)) {
                    BE(c)->simd128->emit_v128_select_asm(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select)) {
                    BE(c)->simd128->emit_v128_select(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm);
                }
                break;
            }

            case OP_V128_MULHI:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_mulhi_asm)) BE(c)->simd128->emit_v128_mulhi_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_st.out);
                else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_mulhi)) BE(c)->simd128->emit_v128_mulhi(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                break;
            case OP_V128_SHR_IMM:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_shr_imm_asm)) BE(c)->simd128->emit_v128_shr_imm_asm(c, phys_dst, phys_src1, (int)instr->imm & 31, ((int)instr->imm >> 8) & 1, c->asm_st.out);
                else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_v128_shr_imm)) BE(c)->simd128->emit_v128_shr_imm(c, phys_dst, phys_src1, (int)instr->imm & 31, ((int)instr->imm >> 8) & 1);
                break;
            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
