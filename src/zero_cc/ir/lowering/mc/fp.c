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

/* Sprint 377: scalar floating point and conversions. */

int zc_mc_emit_fp(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    switch (instr->op) {

            case OP_CVTTSD2SI:
                if (instr->imm == 1) {   /* double -> _Float16 bits */
                    if (c->asm_st.emit && BE(c)->core.emit_fp_cvtd2h_asm) BE(c)->core.emit_fp_cvtd2h_asm(c, phys_dst, phys_src1, c->asm_st.out);
                    else if (!c->asm_st.emit && BE(c)->core.emit_fp_cvtd2h) BE(c)->core.emit_fp_cvtd2h(c, phys_dst, phys_src1);
                    else { c->diag.had_error = true; snprintf(c->diag.error_msg, sizeof(c->diag.error_msg), "_Float16 is not supported on this target"); }
                    break;
                }
                if (BE(c)->core.emit_fp_cvtsi) {
                    BE(c)->core.emit_fp_cvtsi(c, phys_dst, phys_src1);  /* convert xmm<src> to GPR dst */
                }
                break;

            case OP_CVTSI2SD:
                if (instr->imm == 1) {   /* _Float16 bits -> double */
                    if (c->asm_st.emit && BE(c)->core.emit_fp_cvth2d_asm) BE(c)->core.emit_fp_cvth2d_asm(c, phys_dst, phys_src1, c->asm_st.out);
                    else if (!c->asm_st.emit && BE(c)->core.emit_fp_cvth2d) BE(c)->core.emit_fp_cvth2d(c, phys_dst, phys_src1);
                    else { c->diag.had_error = true; snprintf(c->diag.error_msg, sizeof(c->diag.error_msg), "_Float16 is not supported on this target"); }
                    break;
                }
                if (BE(c)->core.emit_fp_cvtsf) {
                    BE(c)->core.emit_fp_cvtsf(c, phys_dst, phys_src1);  /* convert GPR src to xmm<dst> */
                }
                break;

            case OP_FMOV_IMM: {
                /* Load float literal via RIP-relative offset in rodata */
                size_t rodata_offset = (size_t)instr->imm64;
                if (BE(c)->core.emit_load_fp_rodata) {
                    BE(c)->core.emit_load_fp_rodata(c, phys_dst, rodata_offset);
                }
                break;
            }

            case OP_FLOAD:
                if (BE(c)->core.emit_load_fp) {
                    BE(c)->core.emit_load_fp(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                }
                break;

            case OP_FSTORE:
                if (BE(c)->core.emit_store_fp) {
                    BE(c)->core.emit_store_fp(c, phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                }
                break;

            /* x87 80-bit extended ops for long-double ABI interop (x86-64 SysV).
             * The x87 stack is implicit: each FLD pushes, each FSTP pops. */
            case OP_FLD_M64REAL: {
                /* fld m64real [base + disp]: DD /0 */
                if (c->tgt.isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fld_m64real(c, base, disp);
                break;
            }
            case OP_X87_CMP_POP2:
                if (c->tgt.isa == ISA_X86_64) {
                    me_emit_u8(c, 0xDF); me_emit_u8(c, 0xE9); /* fucomip st, st(1) */
                    me_emit_u8(c, 0xDD); me_emit_u8(c, 0xD8); /* fstp st(0) */
                }
                break;
            case OP_X87_BIN_POP:
                if (c->tgt.isa == ISA_X86_64) x86_emit_x87_bin_pop(c, (ZcX87BinOp)instr->imm64);
                break;
            case OP_FSTP_M32REAL: {
                if (c->tgt.isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fstp_m32real(c, base, disp);
                break;
            }
            case OP_FSTP_M64REAL: {
                /* fstp m64real [base + disp]: DD /3 */
                if (c->tgt.isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fstp_m64real(c, base, disp);
                break;
            }
            case OP_FSTP_M80REAL: {
                /* fstp m80real [base + disp]: DB /7 */
                if (c->tgt.isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fstp_m80real(c, base, disp);
                break;
            }

            case OP_FLD_M80REAL: {
                /* fld m80real [base + disp]: DB /5 (Sprint 524) */
                if (c->tgt.isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fld_m80real(c, base, disp);
                break;
            }

            case OP_FADD:
                if (BE(c)->core.emit_fp_add) {
                    BE(c)->core.emit_fp_add(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FSUB:
                if (BE(c)->core.emit_fp_sub) {
                    BE(c)->core.emit_fp_sub(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FMUL:
                if (BE(c)->core.emit_fp_mul) {
                    BE(c)->core.emit_fp_mul(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FDIV:
                if (BE(c)->core.emit_fp_div) {
                    BE(c)->core.emit_fp_div(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FMOV:
                if (BE(c)->core.emit_fp_mov) {
                    BE(c)->core.emit_fp_mov(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCVT_SI2SS:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_si2ss_asm)) {
                    BE(c)->rvv->emit_vcvt_si2ss_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsi2ss)) {
                    BE(c)->simd128->emit_cvtsi2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCVT_SS2SI:
                if (c->asm_st.emit && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_ss2si_asm)) {
                    BE(c)->rvv->emit_vcvt_ss2si_asm(c, phys_dst, phys_src1, c->asm_st.out);
                }
                break;

            case OP_CVTSS2SD:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd_asm)) {
                    BE(c)->simd128->emit_cvtss2sd_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd)) {
                    BE(c)->simd128->emit_cvtss2sd(c, phys_dst, phys_src1);
                }
                break;

            case OP_CVTSD2SS:
                if (c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss_asm)) {
                    BE(c)->simd128->emit_cvtsd2ss_asm(c, phys_dst, phys_src1, c->asm_st.out);
                } else if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss)) {
                    BE(c)->simd128->emit_cvtsd2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_CVTTSD2SS:
                if (!c->asm_st.emit && (BE(c)->simd128 && BE(c)->simd128->emit_cvttsd2ss)) {
                    BE(c)->simd128->emit_cvttsd2ss(c, phys_dst, phys_src1);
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
