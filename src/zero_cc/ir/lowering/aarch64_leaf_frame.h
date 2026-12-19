#ifndef ZERO_CC_AARCH64_LEAF_FRAME_H
#define ZERO_CC_AARCH64_LEAF_FRAME_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/target_traits.h"

static bool zc_a64_leaf_integer_type(const ZeroCCType *type) {
    return type->tag >= TYPE_BOOL && type->tag <= TYPE_UINT64 &&
           !type->is_complex && !type->is_half && !type->is_bf16 && !type->is_atomic;
}

/* A small scalar-only leaf can keep x30 live in the register. Prove this
 * against final IR rather than assuming the absence of OP_CALL is enough:
 * unsupported ops may lower to helper calls or have implicit clobbers. */
static uint16_t zc_a64_leaf_frame_adjust(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                        bool is_ms_fn, size_t frame_size) {
    if (c->tgt.isa != ISA_AARCH64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->dwarf.enabled || c->opts.omit_frame_pointer == 0 ||
        !c->lowering.omit_frame_pointer || c->lowering.is_frameless ||
        c->lowering.frame_align > 16 || frame_size == 0 || frame_size > 4095 - 16 ||
        c->lowering.frame_delta != (int32_t)frame_size || c->lto_mode ||
        c->lowering.has_frame_address || c->lowering.incoming_stack_args ||
        c->lowering.has_stack_protector || c->lowering.has_setjmp ||
        c->lowering.sp_snap_off || c->lowering.fp_snap_off || c->lowering.static_local_rt_off ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.stack_protector ||
        c->opts.sanitize_address || c->opts.sanitize_overflow || c->opts.sanitize_report ||
        c->opts.sanitize_null || c->opts.sanitize_vla_bound || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_bool || is_ms_fn || !fn || fn->is_ms_abi || fn->is_nested ||
        fn->is_interrupt || fn->is_variadic || fn->noreturn || fn->returns_struct ||
        fn->nl_label_count || c->label_patcher.user_label_count ||
        (c->regalloc.used_callee_saved_gpr_mask & (UINT32_C(1) << 30)) ||
        !zc_a64_leaf_integer_type(&fn->return_type) || fn->param_count > 8 ||
        (fn->param_count && !fn->param_types)) return 0;
    const TargetTraits *traits = zero_cc_get_target_traits(c->tgt.isa);
    if (!traits || traits->regs.lr_gpr != 30 ||
        !(traits->regs.reserved_gpr_mask & (UINT32_C(1) << 30))) return 0;
    for (size_t i = 0; i < fn->param_count; ++i) {
        if (!zc_a64_leaf_integer_type(&fn->param_types[i])) return 0;
    }

    /* The AArch64 allocator reserves x30. Every admitted opcode uses the
     * ordinary GPR pool, argument registers, frame addresses, direct branches
     * or architectural scratch registers, never the link register. */
    const Instr *ir = ir_get_buffer(c);
    for (size_t i = 0, n = ir_get_count(c); i < n; ++i) {
        switch (ir[i].op) {
        case OP_NOP: case OP_DEAD:
            continue;
        case OP_LABEL: case OP_JMP:
        case OP_PARAM_SAVE_INT: case OP_PARAM_LOAD:
        case OP_MOV: case OP_MOV_MEM: case OP_MOV_REG: case OP_MOV_IMM:
        case OP_ADD: case OP_SUB: case OP_AND: case OP_OR: case OP_XOR:
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
            break;
        case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS:
            if ((uint64_t)ir[i].imm64 & (UINT32_C(1) << 30)) return 0;
            break;
        default:
            return 0;
        }
        if (regalloc_get_reg_for_temp(&c->regalloc, ir[i].temp_dest) == 30 ||
            regalloc_get_reg_for_temp(&c->regalloc, ir[i].temp_src1) == 30 ||
            regalloc_get_reg_for_temp(&c->regalloc, ir[i].temp_src2) == 30) return 0;
    }
    /* Combine the old 16-byte LR area and locals into one adjustment.
     * Keep final SP and frame_delta unchanged, including all CSR offsets. */
    return (uint16_t)(frame_size + 16);
}

#endif
