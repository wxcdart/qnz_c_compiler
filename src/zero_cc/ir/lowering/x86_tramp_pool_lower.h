/* IR lowering for the x86-64 AOT callback pool (included by internal.h). */
#ifndef ZERO_CC_IR_LOWERING_X86_TRAMP_POOL_H
#define ZERO_CC_IR_LOWERING_X86_TRAMP_POOL_H

#include "zero_cc/isa/x86/x86_tramp_pool.h"

static inline void zc_x86_tramp_pool_init_frame(ZeroCCCompiler *c) {
    size_t owner = c->lowering.current_func_idx + 1;
    int zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    for (size_t i = owner; i < c->syms.function_count; ++i) {
        ZeroCCFunction *nf = &c->syms.functions[i];
        if (nf->tramp_pool_owner != owner) continue;
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (int32_t)nf->tramp_ctx_size;
        nf->tramp_pool_ctx_off = c->loc.stack_frame;
        c->loc.stack_frame += ZC_X86_TRAMP_SLOT_BYTES;
        nf->tramp_pool_cookie_off = c->loc.stack_frame;
        ir_emit_store(c, zero, BE(c)->fp_reg, -nf->tramp_pool_cookie_off);
    }
}

/* A single physical activation owns this cookie. Separate activations
 * compete for an ordinary aligned data cell via atomic compare/exchange. */
static inline int zc_x86_tramp_pool_claim(ZeroCCCompiler *c, const ZeroCCFunction *nf,
                                         int pool, int ctx) {
    int cached = zc_alloc_temp(c);
    ir_emit_load(c, cached, BE(c)->fp_reg, -nf->tramp_pool_cookie_off);
    uint16_t search = c->ir.next_label++, loop = c->ir.next_label++;
    uint16_t claimed = c->ir.next_label++, done = c->ir.next_label++;
    ir_emit_je(c, cached, search);
    ir_emit_jmp(c, done);
    ir_emit_label(c, search);
    int cell = zc_alloc_temp(c), limit = zc_alloc_temp(c), old = zc_alloc_temp(c);
    int zero = zc_alloc_temp(c), step = zc_alloc_temp(c), span = zc_alloc_temp(c);
    int diff = zc_alloc_temp(c);
    ir_emit_mov_reg(c, cell, pool);
    ir_emit_mov_imm(c, step, ZC_X86_TRAMP_SLOT_BYTES);
    ir_emit_mov_imm(c, span, ZC_X86_TRAMP_CAPACITY * ZC_X86_TRAMP_SLOT_BYTES);
    ir_emit_mov_imm(c, zero, 0);
    ir_emit_add(c, limit, pool, span);
    ir_emit_label(c, loop);
    ir_emit_atomic_cmpxchg(c, old, cell, zero, ctx, ZC_X86_TRAMP_SLOT_BYTES);
    ir_emit_je(c, old, claimed);
    ir_emit_add(c, cell, cell, step);
    ir_emit_sub(c, diff, cell, limit);
    ir_emit_jne(c, diff, loop);
    ir_emit_trap(c); /* Deterministic exhaustion; no callback is returned. */
    ir_emit_label(c, claimed);
    ir_emit_store(c, cell, BE(c)->fp_reg, -nf->tramp_pool_cookie_off);
    ir_emit_label(c, done);
    int selected = zc_alloc_temp(c);
    ir_emit_load(c, selected, BE(c)->fp_reg, -nf->tramp_pool_cookie_off);
    return selected;
}

static inline void zc_x86_tramp_pool_retire_frame(ZeroCCCompiler *c) {
    size_t owner = c->lowering.current_func_idx + 1;
    int zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    for (size_t i = owner; i < c->syms.function_count; ++i) {
        const ZeroCCFunction *nf = &c->syms.functions[i];
        if (nf->tramp_pool_owner != owner || !nf->tramp_pool_cookie_off) continue;
        int cell = zc_alloc_temp(c), previous = zc_alloc_temp(c);
        uint16_t empty = c->ir.next_label++;
        ir_emit_load(c, cell, BE(c)->fp_reg, -nf->tramp_pool_cookie_off);
        ir_emit_je(c, cell, empty);
        ir_emit_atomic_xchg(c, previous, cell, zero, ZC_X86_TRAMP_SLOT_BYTES);
        ir_emit_label(c, empty);
    }
}

static inline int zc_x86_tramp_pool_entry(ZeroCCCompiler *c, int first, int pool, int cell) {
    int offset = zc_alloc_temp(c), scale = zc_alloc_temp(c), scaled = zc_alloc_temp(c);
    int address = zc_alloc_temp(c);
    ir_emit_sub(c, offset, cell, pool);
    ir_emit_mov_imm(c, scale, ZC_X86_TRAMP_ENTRY_BYTES / ZC_X86_TRAMP_SLOT_BYTES);
    ir_emit_mul(c, scaled, offset, scale);
    ir_emit_add(c, address, first, scaled);
    return address;
}

#endif
