/* RV64 LP64D ABI placement for fixed two-float records. */
#ifndef ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H
#define ZERO_CC_IR_LOWERING_RV64_F32_PAIR_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/semantic/diagnostics.h"

typedef struct {
    unsigned lanes;
    unsigned lane_bytes;
} ZcRv64F32Pair;

static inline ZcRv64F32Pair zc_rv64_f32_pair_layout(void) {
    return (ZcRv64F32Pair){ .lanes = 2, .lane_bytes = 4 };
}

/* RV64 qualifies actual leaves, not overlapping union alternatives. This
 * handles the two contiguous binary32 fields of an eight-byte record only. */
static inline bool zc_rv64_f32_leaves(const TypeInfo *t, unsigned *lanes, unsigned depth) {
    if (!t || !depth) return false;
    ZcRv64F32Pair layout = zc_rv64_f32_pair_layout();
    if (t->kind == TYPE_KIND_FLOAT && !t->is_decimal && type_size(t) == layout.lane_bytes)
        return ++*lanes <= layout.lanes;
    if (t->kind == TYPE_KIND_ARRAY && !t->details.array.is_vla &&
        t->details.array.count > 0 && t->details.array.count <= layout.lanes) {
        for (size_t i = 0; i < t->details.array.count; ++i)
            if (!zc_rv64_f32_leaves(t->details.array.base, lanes, depth - 1)) return false;
        return true;
    }
    if (t->kind != TYPE_KIND_STRUCT || t->details.record.is_vla_struct || !t->details.record.fields)
        return false;
    unsigned initial = *lanes;
    for (size_t i = 0; i < t->details.record.field_count; ++i) {
        const struct StructField *f = &t->details.record.fields[i];
        if (f->is_bitfield || f->is_flexible || f->offset != layout.lane_bytes * (*lanes - initial) ||
            !zc_rv64_f32_leaves(f->type, lanes, depth - 1)) return false;
    }
    return *lanes > initial && type_size(t) == layout.lane_bytes * (*lanes - initial);
}

static inline ZcRv64F32Pair zc_rv64_f32_pair_type(const TypeInfo *t) {
    ZcRv64F32Pair layout = zc_rv64_f32_pair_layout();
    unsigned lanes = 0;
    if (!t || t->kind != TYPE_KIND_STRUCT || type_size(t) != layout.lanes * layout.lane_bytes ||
        !zc_rv64_f32_leaves(t, &lanes, 16) || lanes != layout.lanes)
        return (ZcRv64F32Pair){0};
    return layout;
}

static inline ZcRv64F32Pair zc_rv64_named_f32_pair(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                                 const ZeroCCSym *sym) {
    ZcRv64F32Pair layout = zc_rv64_f32_pair_layout();
    if (c->tgt.isa != ISA_RISCV64 || fn->is_variadic || fn->is_nested || !c->sem_ctx ||
        sym->type.tag != TYPE_STRUCT || sym->type.size != layout.lanes * layout.lane_bytes)
        return (ZcRv64F32Pair){0};
    return zc_rv64_f32_pair_type(zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, sym->type));
}

static inline int zc_rv64_call_f32_pair(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                       const TypeInfo *type, int *fp_idx, int *fp_stream,
                                       int fp_limit, int32_t *fp_off, uint8_t *fp_pos, int int_idx) {
    /* If the group does not fit, leave fa7 available and let the ordinary
     * one-word composite path choose the next GP slot or caller stack. */
    ZcRv64F32Pair pair = zc_rv64_f32_pair_type(type);
    int lanes = (int)pair.lanes;
    if (!lanes || *fp_stream + lanes > fp_limit) return 0;
    if (*fp_idx + int_idx + lanes >= IR_CALL_MAX_ARGS) {
        diag_report_error_at_token(c, "RV64 float pair exceeds call argument capacity");
        return -1;
    }
    int addr = lower_expr(c, arena, arg);
    if (!ast_expr_is_struct_addr(c, arena, arg)) addr = zc_spill_word_addr(c, addr);
    for (int i = 0; i < lanes; ++i) {
        int lane = i ? zc_a32_hfa_lane_addr(c, addr, i, pair.lane_bytes) : addr;
        int bits = zc_alloc_temp(c);
        ir_emit_load_32(c, bits, lane);
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        ir_emit_store(c, bits, BE(c)->fp_reg, -c->loc.stack_frame);
        fp_off[*fp_idx] = c->loc.stack_frame | (ZC_FPSLOT_F32 << 24);
        fp_pos[(*fp_idx)++] = 255;
    }
    *fp_stream += lanes;
    return 1;
}

#endif
