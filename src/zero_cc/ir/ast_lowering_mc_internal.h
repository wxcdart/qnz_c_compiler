#ifndef ZERO_CC_AST_LOWERING_MC_INTERNAL_H
#define ZERO_CC_AST_LOWERING_MC_INTERNAL_H

#include "zero_cc/ir/ast_lowering_internal.h"

/* Sprint 372: loop-local state of emit_ir_to_machine_code, shared with the
   per-opcode-group emit functions in ast_lowering_mc_ops*.c. */
typedef struct MCEmitCtx {
    const Instr *instrs;
    size_t count;
    size_t label_count;
    bool *label_defined;
    size_t *label_offsets;
    size_t **label_patches;
    size_t *label_patch_counts;
    size_t *label_patch_caps;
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

int mc_emit_chunk0(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk1(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk2(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk3(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk4(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk5(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk6(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk7(ZeroCCCompiler *c, MCEmitCtx *m);
int mc_emit_chunk8(ZeroCCCompiler *c, MCEmitCtx *m);

void x86mc_emit_san_check_branch(ZeroCCCompiler *c, uint8_t jcc, int phys, int width, int op);

#endif
