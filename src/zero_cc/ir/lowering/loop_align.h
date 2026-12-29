#ifndef ZERO_CC_LOOP_ALIGN_H
#define ZERO_CC_LOOP_ALIGN_H

#include <stdlib.h>
#include "zero_cc/ir/lowering/internal.h"

/* Sprint 1411: x86-64 loop-header alignment at -O2+, the -falign-loops
 * shape gcc uses. A backedge target label is padded to a 16-byte
 * boundary in both emitters (raw NOP sled / text .p2align 4); the
 * sieve scan loop measured 129.0 -> 114.9 ms paired median from this
 * alone, while a gcc-shaped inner loop without it gained nothing.
 * The .text section alignment is already 16, so buffer-offset padding
 * survives linking; where a layout does not preserve it the padding
 * is inert NOPs. Labels are recorded after the padding, so nonlocal
 * landings and &&label offsets still point at the first real
 * instruction. */

static inline bool zc_loop_align_enabled(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_X86_64 && c->opts.opt_level >= OPT_LEVEL_O2;
}

static inline bool zc_loop_align_jump(Opcode op) {
    switch (op) {
    case OP_JMP: case OP_JMP_LABEL: case OP_JE: case OP_JNE:
    case OP_JL: case OP_JLE: case OP_JG: case OP_JCOND:
        return true;
    default:
        return false;
    }
}

/* One bool per label_idx, true when a direct jump later in the buffer
 * targets the label (a backedge). NULL when disabled or on OOM;
 * the caller frees. */
static inline bool *zc_loop_align_backedge_labels(ZeroCCCompiler *c,
                                                  const Instr *instrs,
                                                  size_t count) {
    if (!zc_loop_align_enabled(c) || !c->ir.next_label) return NULL;
    size_t label_count = c->ir.next_label;
    size_t *defined_at = malloc(label_count * sizeof(size_t));
    bool *backedge = calloc(label_count, sizeof(bool));
    if (!defined_at || !backedge) {
        free(defined_at);
        free(backedge);
        return NULL;
    }
    for (size_t i = 0; i < label_count; i++) defined_at[i] = SIZE_MAX;
    for (size_t i = 0; i < count; i++) {
        if (instrs[i].op == OP_LABEL && instrs[i].label_idx < label_count)
            defined_at[instrs[i].label_idx] = i;
    }
    for (size_t i = 0; i < count; i++) {
        if (!zc_loop_align_jump(instrs[i].op)) continue;
        size_t label_idx = instrs[i].label_idx;
        if (label_idx < label_count && defined_at[label_idx] < i)
            backedge[label_idx] = true;
    }
    free(defined_at);
    return backedge;
}

static inline bool zc_loop_align_label(const bool *backedge, size_t label_count,
                                       const Instr *instr) {
    return backedge && instr->op == OP_LABEL && instr->label_idx < label_count &&
           backedge[instr->label_idx];
}

/* Text twin of the MC pad: .p2align before a backedge label. */
static inline void zc_loop_align_emit_asm(ZeroCCCompiler *c, const bool *backedge,
                                          const Instr *instr, FILE *out) {
    if (zc_loop_align_label(backedge, c->ir.next_label, instr))
        fprintf(out, "\t.p2align\t4\n");
}

#endif
