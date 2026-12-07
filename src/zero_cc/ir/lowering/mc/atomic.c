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

/* Sprint 377: atomics, fences, trap, semihosting, syscall and clone. */

int zc_mc_emit_atomic(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    size_t i = m->i;
    switch (instr->op) {
            case OP_ATOMIC_XADD:
                if (BE(c)->core.emit_atomic_xadd) {
                    BE(c)->core.emit_atomic_xadd(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_CMPXCHG: {
                uint32_t exp_t = (uint32_t)instr->imm64;
                int phys_expected = (exp_t == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t);
                if (BE(c)->core.emit_atomic_cmpxchg) {
                    BE(c)->core.emit_atomic_cmpxchg(c, phys_dst, phys_src1, phys_expected, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;
            }

            case OP_ATOMIC_CMPXCHG_BOOL: {
                uint32_t exp_t = (uint32_t)instr->imm64;
                int phys_expected = (exp_t == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t);
                if (BE(c)->core.emit_atomic_cmpxchg_bool) {
                    BE(c)->core.emit_atomic_cmpxchg_bool(c, phys_dst, phys_src1, phys_expected, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;
            }

            case OP_ATOMIC_XCHG:
                if (BE(c)->core.emit_atomic_xchg) {
                    BE(c)->core.emit_atomic_xchg(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_OR:
                if (BE(c)->core.emit_atomic_or) {
                    BE(c)->core.emit_atomic_or(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_AND:
                if (BE(c)->core.emit_atomic_and) {
                    BE(c)->core.emit_atomic_and(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_XOR:
                if (BE(c)->core.emit_atomic_xor) {
                    BE(c)->core.emit_atomic_xor(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_MFENCE:
                if (BE(c)->core.emit_mfence) {
                    BE(c)->core.emit_mfence(c);
                }
                break;
            case OP_TRAP:
                if (BE(c)->core.emit_trap) {
                    BE(c)->core.emit_trap(c);
                }
                break;
            case OP_SEMIHOSTING:
                if (BE(c)->core.emit_semihosting) {
                    BE(c)->core.emit_semihosting(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_SYSCALL: {
                /* OS syscall intrinsic. Arguments are packed like OP_CALL:
                 * temp_dest = arg_count, first two in temp_src1/src2, the
                 * rest in OP_CALL_ARG pseudo-instructions. */
                if (!BE(c)->core.emit_syscall) {
                    c->diag.had_error = true;
                    snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                             "__zerocc_syscall is not supported on this target");
                    break;
                }
                int s_arg_count = (int)instr->temp_dest;
                int s_arg_temps[8] = {0};
                int s_n = 0;
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src1 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src1;
                }
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src2 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src2;
                }
                for (int a = 2; a < s_arg_count && s_n < 7; a++) {
                    size_t ca_idx = i + 1 + (a - 2);
                    if (ca_idx >= ir_get_count(c)) break;
                    const Instr *ca_instr = ir_get(c, ca_idx);
                    if (ca_instr->op != OP_CALL_ARG) break;
                    if (ca_instr->cond != 0) continue; /* syscall args are integer */
                    s_arg_temps[s_n++] = (int)ca_instr->temp_src1;
                }
                BE(c)->core.emit_syscall(c, s_n, s_arg_temps);
                break;
            }

            case OP_CLONE: {
                if (!BE(c)->core.emit_clone) {
                    c->diag.had_error = true;
                    snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                             "__zerocc_clone is not supported on this target");
                    break;
                }
                int s_arg_count = (int)instr->temp_dest;
                int s_arg_temps[8] = {0};
                int s_n = 0;
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src1 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src1;
                }
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src2 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src2;
                }
                for (int a = 2; a < s_arg_count && s_n < 5; a++) {
                    size_t ca_idx = i + 1 + (a - 2);
                    if (ca_idx >= ir_get_count(c)) break;
                    const Instr *ca_instr = ir_get(c, ca_idx);
                    if (ca_instr->op != OP_CALL_ARG) break;
                    if (ca_instr->cond != 0) continue; /* clone args are integer */
                    s_arg_temps[s_n++] = (int)ca_instr->temp_src1;
                }
                BE(c)->core.emit_clone(c, s_n, s_arg_temps);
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
