#ifndef ZERO_CC_EMIT_ALLOCATED_IR_H
#define ZERO_CC_EMIT_ALLOCATED_IR_H

#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/aarch64_leaf_frame.h"
#include "zero_cc/ir/lowering/x86_shrink_wrap.h"

/* Include operations whose machine emitters can use SIMD scratch outside
 * the SSA allocator, as well as known floating/vector operations. */
static inline bool zc_win64_seh_needs_xmm(const Instr *ir, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        Opcode op = (Opcode)ir[i].op;
        if (ir_opcode_is_float(op) || ir_opcode_is_simd(op) || op == OP_CALL ||
            op == OP_CALL_INDIRECT || op == OP_PARAM_SAVE_FP || op == OP_VARIADIC_SPILL ||
            op == OP_MOV_MEM || op == OP_ASM) return true;
    }
    return false;
}

/* Without an unwind anchor, even a temporary emitter-side push is
 * observable at an exception PC. Only known stack-free bodies qualify. */
static inline bool zc_win64_seh_stack_free(const Instr *ir, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        switch ((Opcode)ir[i].op) {
        case OP_NOP: case OP_DEAD: case OP_LABEL: case OP_JMP_LABEL:
        case OP_MOV_IMM: case OP_MOV: case OP_MOV_REG: case OP_RET:
        case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS:
            break;
        default:
            return false;
        }
    }
    return true;
}

/* Keep entry, optional pre-frame prefixes and the prologue ordered the
 * same way in the two emitters. The caller owns the common epilogue. */
#include "zero_cc/ir/lowering/soft_float_check.h"

static void zc_emit_allocated_ir(ZeroCCCompiler *c, const ZeroCCFunction *lowering_fn,
                                 bool is_ms_fn, bool fib_loop, size_t alloc_frame_size,
                                 int32_t spill_base_offset) {
    zc_check_soft_float(c, lowering_fn);
    c->lowering.aarch64_leaf_adjust = zc_a64_leaf_frame_adjust(c, lowering_fn, is_ms_fn,
                                                            alloc_frame_size);
    /* No early return paths may precede a nonempty Win64 prologue. */
    bool allow_prefix = !(c->emit_seh && c->is_win64_abi && !c->asm_st.emit);
    int32_t recursive_base_bound = fib_loop ? 2 : 0;
    bool recursive_base = allow_prefix && (fib_loop ||
        x86_recursive_base_guard(c, lowering_fn, is_ms_fn, &recursive_base_bound));
    uint32_t shrink_result = 0;
    bool shrink_wrapped = allow_prefix && !recursive_base &&
        x86_shrink_wrap(c, lowering_fn, is_ms_fn, &shrink_result);
    if (c->asm_st.emit) {
        emit_function_label_asm(c);
        if (shrink_wrapped) x86_emit_shrink_wrap(c, shrink_result);
        if (recursive_base) x86_emit_recursive_base(c, recursive_base_bound);
        emit_prologue_asm(c, alloc_frame_size);
        emit_ir_to_asm(c, spill_base_offset);
    } else {
        if (c->dwarf.enabled && lowering_fn && lowering_fn->line > 0) {
            zero_cc_dwarf_add_line(c, c->out.text_section.length, lowering_fn->line, lowering_fn->col, true);
        }
        if (shrink_wrapped) x86_emit_shrink_wrap(c, shrink_result);
        if (recursive_base) x86_emit_recursive_base(c, recursive_base_bound);
        emit_prologue_mc(c, alloc_frame_size);
        if (c->dwarf.enabled) {
            zero_cc_dwarf_mark_prologue_end(c);
        }
        emit_ir_to_machine_code(c, spill_base_offset);
    }
}

#endif
