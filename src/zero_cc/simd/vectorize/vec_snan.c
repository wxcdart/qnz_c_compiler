/* vec_snan.c: find the scalar float sNaN fixups so the loop and SLP
 * vectorizers can drop them. */
#include <string.h>
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"
#include "zero_cc/simd/slp/opt_slp.h"

static bool snan_is_branch(const Instr *ins) {
    return ins && (ins->op == OP_JE || ins->op == OP_JCOND);
}

/* Index of the label the branch at `je` skips to, or -1. */
static int snan_join(ZeroCCCompiler *c, int je, int end) {
    const Instr *branch = ir_get(c, je);
    for (int k = je + 1; k <= end && k <= je + 64; k++) {
        const Instr *ins = ir_get(c, k);
        if (ins && ins->op == OP_LABEL && ins->label_idx == branch->label_idx) return k;
    }
    return -1;
}

/*
 * The float sNaN fixups of ir_emit_vloadss / ir_emit_vstoress
 * (lowering/builtins/helpers.c), matched by their ends and not by length:
 *   load:  LOAD_32 addr ... VLOADSS addr, JE L, ... FLOAD dst, L
 *   store: VSTORESS, FSTORE src, ... JE L, ... STORE_32 addr, L
 * On a match, [*first, *last] without `idx` is the fixup.
 */
bool zc_snan_fixup_span(ZeroCCCompiler *c, int idx, int start, int end,
                        int *first, int *last) {
    const Instr *ins = ir_get(c, idx);
    if (!ins || (ins->op != OP_VLOADSS && ins->op != OP_VSTORESS) || idx >= end) return false;
    int je = idx + 1;
    *first = idx;
    if (ins->op == OP_VLOADSS) {
        int k = idx - 1;
        for (; k >= start && k >= idx - 64; k--) {
            const Instr *ld = ir_get(c, k);
            if (ld && ld->op == OP_LOAD_32 && ld->temp_src1 == ins->temp_src1) break;
        }
        if (k < start || k < idx - 64) return false;
        *first = k;
    } else {
        const Instr *fs = ir_get(c, idx + 1);
        if (!fs || fs->op != OP_FSTORE || fs->temp_src1 != ins->temp_src2) return false;
        while (je < end && je < idx + 64 && !snan_is_branch(ir_get(c, je))) je++;
    }
    if (!snan_is_branch(ir_get(c, je))) return false;
    *last = snan_join(c, je, end);
    if (*last < 0) return false;
    const Instr *tail = ir_get(c, *last - 1);
    if (!tail) return false;
    return ins->op == OP_VLOADSS
               ? tail->op == OP_FLOAD && tail->temp_dest == ins->temp_dest
               : tail->op == OP_STORE_32 && tail->temp_src2 == ins->temp_src1;
}

/*
 * Packed OP_VLOAD / OP_VSTORE + OP_VADDPS operate directly on 32-bit floats
 * without double widening, so the scalar sNaN fixups are unnecessary when
 * vectorized: ignored during analysis, NOP'd during transform.
 */
void mark_snan_fixup_ranges(ZeroCCCompiler *c, int start, int end, uint8_t *skip_mask) {
    int span = end - start + 1;
    if (!c || !skip_mask || span <= 0) return;
    memset(skip_mask, 0, (size_t)span);
    for (int idx = start; idx <= end; idx++) {
        int first, last;
        if (!zc_snan_fixup_span(c, idx, start, end, &first, &last)) continue;
        for (int k = first; k <= last; k++)
            if (k != idx) skip_mask[k - start] = 1;
    }
}
