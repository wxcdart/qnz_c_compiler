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
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/riscv/riscv_internal.h"
#include "zero_cc/ir/lowering/loop_align.h"

/* Sprint 372: opcode groups split out of emit_ir_to_machine_code. */

/* Sprint 377: jumps, calls, setjmp, push and pop, return and epilogue. */

/* Sprint 1411: pad to a 16-byte boundary with the long-NOP encodings
 * gcc uses, so the sled decodes as at most two instructions. */
static void zc_mc_emit_loop_align_pad(ZeroCCCompiler *c) {
    static const uint8_t nops[][9] = {
        {0x90},
        {0x66, 0x90},
        {0x0F, 0x1F, 0x00},
        {0x0F, 0x1F, 0x40, 0x00},
        {0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00},
        {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    size_t pad = (16 - (BE(c)->core.get_code_offset(c) & 15)) & 15;
    while (pad) {
        size_t chunk = pad > 9 ? pad - 9 : pad;
        for (size_t i = 0; i < chunk; i++) me_emit_u8(c, nops[chunk - 1][i]);
        pad -= chunk;
    }
}

int zc_mc_emit_control(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instrs = m->instrs;
    size_t count = m->count;
    size_t label_count = m->label_count;
    bool *label_defined = m->label_defined;
    size_t *label_offsets = m->label_offsets;
    size_t **label_patches = m->label_patches;
    size_t *label_patch_counts = m->label_patch_counts;
    size_t *label_patch_caps = m->label_patch_caps;
    int call_idx = m->call_idx;
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    size_t i = m->i;
    int32_t spill_base_offset = m->spill_base_offset;
    switch (instr->op) {

            case OP_CALLEE_SAVE_STORES:
                /* Handled in emit_prologue_mc at function entry */
                break;

            case OP_CALLEE_SAVE_LOADS:
                /* Emit callee-saved register loads using mask from IR instruction */
                /* Generic implementation using backend's callee_saved_gpr array and slot offsets */
                if (BE(c)->conv && BE(c)->conv->callee_saved_gpr && BE(c)->core.emit_load) {
                    uint32_t mask = (uint32_t)instr->imm64;
                    const int *callee_regs = BE(c)->conv->callee_saved_gpr;
                    const int32_t *slot_offsets = BE(c)->conv->callee_save_slot_offsets;
                    int count = BE(c)->conv->callee_saved_gpr_count;
                    for (int i = 0; i < count; i++) {
                        int reg = callee_regs[i];
                        if ((mask >> reg) & 1u) {
                            /* slot_offsets is indexed by array position (i), not physical reg number */
                            int32_t slot = slot_offsets ? slot_offsets[i] : (8 + (i * 8));
                            BE(c)->core.emit_load(c, reg, zc_seh_csr_base(c), zc_seh_csr_disp(c, slot));
                        }
                    }
                }
                break;

                return 0;

            case OP_JMP_LABEL: {
                /* Unconditional jump to label (for break/continue/goto) */
                BE(c)->core.emit_jmp(c, "");
                /* Store patch info for later resolution */
                /* Note: label resolution is handled separately in emit_return_jumps */
                break;
            }

            case OP_CALL:
                emit_mc_call(c, i, instr, spill_base_offset);
                break;

            case OP_NOT:
                BE(c)->core.emit_not(c, phys_dst, phys_src1);
                break;

            case OP_LNOT:  /* Logical NOT: cmp_zero src; cond_set dst, EQ */
                BE(c)->core.emit_cmp_zero(c, phys_src1);
                if (BE(c)->core.emit_cond_set) {
                    BE(c)->core.emit_cond_set(c, phys_dst, CC_EQ);
                }
                break;

            case OP_LABEL:
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    /* Sprint 99: a nonlocal-goto landing point in a
                     * frame-pointer-omitted function must re-establish the
                     * entry-time FP register (the jump restored the target
                     * anchor, but the OFP epilogue never puts the caller's
                     * value back). The label must point AT the restore
                     * instruction, so record the offset first, then emit.
                     * Local jumps landing here are unaffected: in OFP mode
                     * the FP register already holds the entry value. */
                    bool nl_landing = false;
                    if (c->lowering.omit_frame_pointer && c->lowering.fp_snap_off > 0 &&
                        BE(c)->core.emit_load) {
                        const ZeroCCFunction *lf = &c->syms.functions[c->lowering.current_func_idx];
                        for (int li = 0; li < lf->nl_label_count; li++) {
                            if (lf->nl_label_ir[li] == (uint16_t)label_idx) {
                                nl_landing = true;
                                break;
                            }
                        }
                    }
                    if (zc_loop_align_label(m->loop_align_labels, label_count, instr))
                        zc_mc_emit_loop_align_pad(c);
                    label_defined[label_idx] = true;
                    label_offsets[label_idx] = BE(c)->core.get_code_offset(c);
                    if (nl_landing) {
                        BE(c)->core.emit_load(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c),
                                         zero_cc_frame_disp(c, -c->lowering.fp_snap_off));
                    }
                    for (size_t j = 0; j < label_patch_counts[label_idx]; j++) {
                        BE(c)->simd128->patch_jmp(c, label_patches[label_idx][j], label_offsets[label_idx]);
                    }
                    label_patch_counts[label_idx] = 0;
                    bool is_user_lbl = false;
                    for (int u = 0; u < c->label_patcher.user_label_count; u++) {
                        if (c->label_patcher.user_labels[u].ir_label == (uint16_t)label_idx) {
                            is_user_lbl = true;
                            break;
                        }
                    }
                    if (is_user_lbl && c->user_label_offset_count < ZERO_CC_MAX_USER_LABEL_OFFSETS) {
                        c->user_label_offsets[c->user_label_offset_count].func_idx = c->lowering.current_func_idx;
                        c->user_label_offsets[c->user_label_offset_count].ir_label = (uint16_t)label_idx;
                        c->user_label_offsets[c->user_label_offset_count].text_offset = label_offsets[label_idx];
                        c->user_label_offset_count++;
                    }
                }
                break;

            case OP_JMP:
            case OP_JE:
            case OP_JNE:
            case OP_JL:
            case OP_JLE:
            case OP_JG:
            case OP_JCOND: {
                if (instr->op == OP_JMP) {
                    /* Fallthrough optimization: skip jump if next active instruction is target label */
                    size_t next_idx = i + 1;
                    while (next_idx < count && (instrs[next_idx].op == OP_DEAD || instrs[next_idx].op == OP_NOP)) {
                        next_idx++;
                    }
                    if (next_idx < count && instrs[next_idx].op == OP_LABEL && instrs[next_idx].label_idx == instr->label_idx) {
                        break;
                    }
                    /* Option 2: Inline epilogue on early returns when no static-local mirror or CSR reload is required */
                    if (instr->label_idx == c->lowering.epilogue_label &&
                        !c->lowering.epilogue_converts_result &&
                        !c->lowering.has_stack_protector &&
                        c->lowering.static_local_rt_off == 0 &&
                        c->regalloc.used_callee_saved_gpr_mask == 0 &&
                        BE(c)->core.emit_leave && BE(c)->core.emit_ret) {
                        BE(c)->core.emit_leave(c);
                        BE(c)->core.emit_ret(c);
                        break;
                    }
                }
                size_t patch_pos = 0;
                switch (instr->op) {
                    case OP_JMP: patch_pos = BE(c)->core.emit_jmp(c, ""); break;
                    case OP_JE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jeq(c, "");
                        break;
                    case OP_JNE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jne(c, "");
                        break;
                    case OP_JL:  patch_pos = BE(c)->core.emit_jlt(c, ""); break;
                    case OP_JLE: patch_pos = BE(c)->core.emit_jle(c, ""); break;
                    case OP_JG:  patch_pos = BE(c)->core.emit_jgt(c, ""); break;
                    case OP_JCOND:
                        if (!ir_is_pair_jcond(instr))
                            patch_pos = BE(c)->core.emit_jcond(c, instr->cond, "");
                        else if (c->tgt.isa == ISA_AARCH32)
                            patch_pos = aarch32_emit_pair_jcond(c, instr->cond);
                        else
                            patch_pos = riscv_emit_pair_jcond(c, instr->cond);
                        break;
                    default: break;
                }
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    if (label_defined[label_idx]) {
                        BE(c)->simd128->patch_jmp(c, patch_pos, label_offsets[label_idx]);
                    } else {
                        if (label_patch_counts[label_idx] >= label_patch_caps[label_idx]) {
                            size_t new_cap = label_patch_caps[label_idx] ? label_patch_caps[label_idx] * 2 : 4;
                            size_t *new_patches = (size_t *)realloc(label_patches[label_idx], new_cap * sizeof(size_t));
                            if (new_patches) {
                                label_patches[label_idx] = new_patches;
                                label_patch_caps[label_idx] = new_cap;
                            }
                        }
                        if (label_patches[label_idx] && label_patch_counts[label_idx] < label_patch_caps[label_idx]) {
                            label_patches[label_idx][label_patch_counts[label_idx]++] = patch_pos;
                        }
                    }
                }
                break;
            }

                return 0;
            case OP_CALL_INDIRECT:
                /* Call through register pointer */
                if (BE(c)->core.emit_call_reg) {
                    BE(c)->core.emit_call_reg(c, phys_src1);
                }
                break;

            case OP_JMP_INDIRECT:
                /* Jump through register pointer */
                if (BE(c)->core.emit_jmp_reg) {
                    BE(c)->core.emit_jmp_reg(c, phys_src1);
                }
                break;

            case OP_SETJMP: {
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* buf[0] = FP, buf[2] = SP (via s2 for AArch64 SP encoding),
                 * buf[1] = .Lsetjmp_resume PC, VREG_0 = 0, then .Lsetjmp_resume: */
                BE(c)->core.emit_store(c, BE(c)->fp_reg, phys_src1, 0);
                BE(c)->core.emit_mov_reg(c, s2, BE(c)->sp_reg);
                BE(c)->core.emit_store(c, s2, phys_src1, 2 * w);
                size_t patch_pos = BE(c)->core.emit_lea_label(c, s2);
                BE(c)->core.emit_store(c, s2, phys_src1, 1 * w);
                BE(c)->core.emit_mov_imm(c, ret_reg, 0);
                BE(c)->simd128->patch_jmp(c, patch_pos, BE(c)->core.get_code_offset(c));
                break;
            }

            case OP_LONGJMP: {
                int s1 = BE(c)->scratch_reg1;
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* s1 = buf (never aliases phys_src2), VREG_0 = val,
                 * FP = buf[0], SP = buf[2], jmp *buf[1] */
                BE(c)->core.emit_mov_reg(c, s1, phys_src1);
                BE(c)->core.emit_mov_reg(c, ret_reg, phys_src2);
                BE(c)->core.emit_load(c, BE(c)->fp_reg, s1, 0);
                BE(c)->core.emit_load(c, s2, s1, 2 * w);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, s2);
                BE(c)->core.emit_load(c, s2, s1, 1 * w);
                BE(c)->core.emit_jmp_reg(c, s2);
                break;
            }

            case OP_NONLOCAL_GOTO: {
                /* Sprint 99: restore the label's scope (rbp, rsp) from the
                 * hidden pair params, then jump to the ancestor label.
                 * The ancestor was compiled first, so its label text
                 * offsets are already in user_label_offsets. */
                int target_fn = (int)instr->imm64;
                size_t target_off = 0;
                bool found = false;
                for (size_t li = 0; li < c->user_label_offset_count; li++) {
                    if (c->user_label_offsets[li].func_idx == (size_t)target_fn &&
                        c->user_label_offsets[li].ir_label == instr->label_idx) {
                        target_off = c->user_label_offsets[li].text_offset;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    diag_report_error_at_token(c, "internal: nonlocal goto target label not found");
                    break;
                }
                BE(c)->core.emit_mov_reg(c, BE(c)->fp_reg, phys_src1);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, phys_src2);
                if (c->tgt.isa == ISA_X86_64) {
                    size_t patch_pos = BE(c)->core.emit_jmp(c, "");
                    BE(c)->simd128->patch_jmp(c, patch_pos, target_off);
                } else if (c->tgt.isa == ISA_AARCH64) {
                    zero_cc_aarch64_emit_nonlocal_goto_jump(c, target_off);
                } else if (c->tgt.isa == ISA_RISCV64) {
                    zero_cc_riscv_emit_nonlocal_goto_jump(c, target_off);
                } else {
                    diag_report_error_at_token(c,
                        "nonlocal goto is not supported on this target "
                        "(RISC-V32 has no trampoline / pair plumbing)");
                }
                break;
            }

            case OP_PUSH:
                /* Push register to stack */
                if (BE(c)->core.emit_push_reg) {
                    BE(c)->core.emit_push_reg(c, phys_src1);
                }
                break;

            case OP_POP:
                /* Pop register from stack */
                if (BE(c)->core.emit_pop_reg) {
                    BE(c)->core.emit_pop_reg(c, phys_dst);
                }
                break;

            case OP_INC:
                /* Increment register */
                if (BE(c)->core.emit_inc) {
                    BE(c)->core.emit_inc(c, phys_dst);
                }
                break;

            case OP_DEC:
                /* Decrement register */
                if (BE(c)->core.emit_dec) {
                    BE(c)->core.emit_dec(c, phys_dst);
                }
                break;

            case OP_RET:
                /* Return from function - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_EPILOGUE:
                /* Function epilogue - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_STACK_ALIGN:
                /* Align stack pointer */
                if (BE(c)->core.emit_stack_align) {
                    BE(c)->core.emit_stack_align(c, (uint8_t)instr->imm);
                }
                break;

                return 0;

            default:
                return 0;
        }
    m->call_idx = call_idx;
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
