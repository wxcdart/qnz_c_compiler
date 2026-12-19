#ifndef ZERO_CC_EMIT_ALLOCATED_IR_H
#define ZERO_CC_EMIT_ALLOCATED_IR_H

#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/aarch64_leaf_frame.h"
#include "zero_cc/ir/lowering/x86_shrink_wrap.h"

/* Keep entry, optional pre-frame prefixes and the prologue ordered the
 * same way in the two emitters. The caller owns the common epilogue. */
static void zc_emit_allocated_ir(ZeroCCCompiler *c, const ZeroCCFunction *lowering_fn,
                                 bool is_ms_fn, bool fib_loop, size_t alloc_frame_size,
                                 int32_t spill_base_offset) {
    c->lowering.aarch64_leaf_adjust = zc_a64_leaf_frame_adjust(c, lowering_fn, is_ms_fn,
                                                            alloc_frame_size);
    int32_t recursive_base_bound = fib_loop ? 2 : 0;
    bool recursive_base = fib_loop || x86_recursive_base_guard(c, lowering_fn, is_ms_fn, &recursive_base_bound);
    uint32_t shrink_result = 0;
    bool shrink_wrapped = !recursive_base && x86_shrink_wrap(c, lowering_fn, is_ms_fn, &shrink_result);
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
