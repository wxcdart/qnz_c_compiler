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

/* Sprint 377: 128-bit and 64-bit pair integer ops. */

int zc_mc_emit_wide(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    int g128_dhi = m->g128_dhi;
    int g128_s1hi = m->g128_s1hi;
    int g128_s2hi = m->g128_s2hi;
    int g64_dhi = m->g64_dhi;
    int g64_s1hi = m->g64_s1hi;
    int g64_s2hi = m->g64_s2hi;
    switch (instr->op) {
            case OP_ADD128:
                if ((BE(c)->int128 && BE(c)->int128->emit_add128))
                    BE(c)->int128->emit_add128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_SUB128:
                if ((BE(c)->int128 && BE(c)->int128->emit_sub128))
                    BE(c)->int128->emit_sub128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_MUL128:
                if ((BE(c)->int128 && BE(c)->int128->emit_mul128))
                    BE(c)->int128->emit_mul128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_AND128:
                if ((BE(c)->int128 && BE(c)->int128->emit_and128))
                    BE(c)->int128->emit_and128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_OR128:
                if ((BE(c)->int128 && BE(c)->int128->emit_or128))
                    BE(c)->int128->emit_or128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_XOR128:
                if ((BE(c)->int128 && BE(c)->int128->emit_xor128))
                    BE(c)->int128->emit_xor128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_NOT128:
                if ((BE(c)->int128 && BE(c)->int128->emit_not128))
                    BE(c)->int128->emit_not128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_NEG128:
                if ((BE(c)->int128 && BE(c)->int128->emit_neg128))
                    BE(c)->int128->emit_neg128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_MOV128:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128))
                    BE(c)->simd128->emit_mov128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_MOV128_IMM:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128_imm))
                    BE(c)->simd128->emit_mov128_imm(c, phys_dst, g128_dhi,
                        instr->imm64);
                break;
            case OP_VOLATILE_LOAD128: case OP_LOAD128:
                if ((BE(c)->int128 && BE(c)->int128->emit_load128))
                    BE(c)->int128->emit_load128(c, phys_dst, g128_dhi,
                        phys_src1, 0);
                break;
            case OP_STORE128:
                if ((BE(c)->int128 && BE(c)->int128->emit_store128))
                    BE(c)->int128->emit_store128(c, phys_src1,
                        g128_s1hi,
                        phys_src2, 0);
                break;
            case OP_ZEXT64_128:
                if ((BE(c)->int128 && BE(c)->int128->emit_zext64_128))
                    BE(c)->int128->emit_zext64_128(c, phys_dst, g128_dhi,
                        phys_src1);
                break;
            case OP_SEXT64_128:
                if ((BE(c)->int128 && BE(c)->int128->emit_sext64_128))
                    BE(c)->int128->emit_sext64_128(c, phys_dst, g128_dhi,
                        phys_src1);
                break;
            case OP_TRUNC128_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_trunc128_64))
                    BE(c)->int128->emit_trunc128_64(c, phys_dst, phys_src1);
                break;
            case OP_LO128:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);  /* dest = src1.lo (phys_src1 is spill-aware) */
                break;
            case OP_HI128:
                BE(c)->core.emit_mov_reg(c, phys_dst, g128_s1hi);
                break;
            case OP_MK128:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);  /* dest.lo = src1 */
                BE(c)->core.emit_mov_reg(c, g128_dhi, phys_src2);  /* dest.hi = src2 */
                break;

            /* --- Sprint 170 (rv32 i64): 64-bit (lo,hi) pair ops --- */
            case OP_ADD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_add64))
                    BE(c)->int128->emit_add64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_SUB64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sub64))
                    BE(c)->int128->emit_sub64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MUL64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mul64))
                    BE(c)->int128->emit_mul64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_AND64:
                if ((BE(c)->int128 && BE(c)->int128->emit_and64))
                    BE(c)->int128->emit_and64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_OR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_or64))
                    BE(c)->int128->emit_or64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_XOR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_xor64))
                    BE(c)->int128->emit_xor64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_NOT64:
                if ((BE(c)->int128 && BE(c)->int128->emit_not64))
                    BE(c)->int128->emit_not64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_NEG64:
                if ((BE(c)->int128 && BE(c)->int128->emit_neg64))
                    BE(c)->int128->emit_neg64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_SHL64:
                if ((BE(c)->int128 && BE(c)->int128->emit_shl64))
                    BE(c)->int128->emit_shl64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_SHR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_shr64))
                    BE(c)->int128->emit_shr64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_SAR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sar64))
                    BE(c)->int128->emit_sar64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_CMP64:
                /* RISC-V: record the operand pairs for flag re-materialization
                 * by the following OP_COND_SET / branch. */
                if ((BE(c)->int128 && BE(c)->int128->emit_cmp64))
                    BE(c)->int128->emit_cmp64(c, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MOV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mov64))
                    BE(c)->int128->emit_mov64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_LOAD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_load64))
                    BE(c)->int128->emit_load64(c, phys_dst, g64_dhi, phys_src1, (int32_t)instr->imm);
                break;
            case OP_STORE64:
                if ((BE(c)->int128 && BE(c)->int128->emit_store64))
                    BE(c)->int128->emit_store64(c, phys_src1, g64_s1hi, phys_src2, (int32_t)instr->imm);
                break;
            case OP_ZEXT32_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_zext32_64))
                    BE(c)->int128->emit_zext32_64(c, phys_dst, g64_dhi, phys_src1);
                break;
            case OP_SEXT32_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sext32_64))
                    BE(c)->int128->emit_sext32_64(c, phys_dst, g64_dhi, phys_src1);
                break;
            case OP_HI64:
                BE(c)->core.emit_mov_reg(c, phys_dst, g64_s1hi);
                break;
            case OP_MK64:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);
                BE(c)->core.emit_mov_reg(c, g64_dhi, phys_src2);
                break;
            case OP_DIV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_div64))
                    BE(c)->int128->emit_div64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MOD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mod64))
                    BE(c)->int128->emit_mod64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_UDIV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_udiv64))
                    BE(c)->int128->emit_udiv64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_UMOD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_umod64))
                    BE(c)->int128->emit_umod64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;

            case OP_STORE_64:
                if (BE(c)->core.emit_store_64) {
                    BE(c)->core.emit_store_64(c, phys_src1, phys_src2);
                }
                break;

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    m->g128_dhi = g128_dhi;
    m->g128_s1hi = g128_s1hi;
    m->g128_s2hi = g128_s2hi;
    m->g64_dhi = g64_dhi;
    m->g64_s1hi = g64_s1hi;
    m->g64_s2hi = g64_s2hi;
    return 1;
}
