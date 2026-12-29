#ifndef ZERO_CC_AST_LOWERING_MC_INTERNAL_H
#define ZERO_CC_AST_LOWERING_MC_INTERNAL_H

#include "zero_cc/ir/lowering/internal.h"

/* Sprint 372/377: loop-local state of emit_ir_to_machine_code, shared with the
   per-opcode-group emit functions in the lowering/mc family files. */
typedef struct MCEmitCtx {
    const Instr *instrs;
    size_t count;
    size_t label_count;
    bool *label_defined;
    size_t *label_offsets;
    size_t **label_patches;
    size_t *label_patch_counts;
    size_t *label_patch_caps;
    const bool *loop_align_labels;  /* Sprint 1411 backedge labels, or NULL */
    int call_idx;
    const Instr *instr;
    int phys_dst;
    int phys_src1;
    int phys_src2;
    int spill_dst;
    int g128_dhi;
    int g128_s1hi;
    int g128_s2hi;
    int g64_dhi;
    int g64_s1hi;
    int g64_s2hi;
    size_t i;
    int32_t spill_base_offset;
} MCEmitCtx;

int zc_mc_emit_scalar(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_wide(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_atomic(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_fp(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_sse(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_avx2(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_avx512(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_mask(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_v128(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_sve(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_rvv(ZeroCCCompiler *c, MCEmitCtx *m);
int zc_mc_emit_control(ZeroCCCompiler *c, MCEmitCtx *m);

void x86mc_emit_san_check_branch(ZeroCCCompiler *c, uint8_t jcc, int phys, int width, int op);

#endif
