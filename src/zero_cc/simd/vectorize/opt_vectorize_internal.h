#ifndef ZERO_CC_OPT_VECTORIZE_INTERNAL_H
#define ZERO_CC_OPT_VECTORIZE_INTERNAL_H
/* Shared declarations for the auto-vectorizer files: opt_vectorize.c, vec_util.c,
 * vec_analyze.c, vec_ops.c and vec_transform.c. Private to src/zero_cc/simd/vectorize. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/simd/vectorize/opt_vectorize.h"
#include "zero_cc/opt/opt_loop.h"
#include "zero_cc/opt/opt_constant_fold.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/simd/vectorize/vec_alias.h"
#include "zero_cc/opt/opt_alias.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/ir/ir_emit_ops.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/isa/isa_backend.h"

#define MAX_VEC_BODY 2048
#define VEC_LABEL_MAP_CAP 2048
#define VEC_PEEL_MARKER 0x5E5E

/**
 * Vectorization state for tracking vector temps and mappings
 */
typedef struct {
    int scalar_temp;      /* Original scalar temp */
    int vector_temp;      /* Vector temp (xmm register) */
    int temp_count;       /* Number of elements in vector */
} VectorTempMap;

/**
 * Full vectorization state (prefix matches VectorizationState layout so
 * (VectorizationState *)&state casts access identical offsets).
 */
typedef struct {
    VectorizationInfo loops[MAX_VECTOR_LOOPS];
    int loop_count;
    int capacity;  /* Maximum number of loops */
    int vector_width;
    int target_isa;

    ZeroCCCompiler *comp;

    /* Vector temp mappings */
    VectorTempMap vec_map[256];
    int vec_map_count;

    /* Loop body indices */
    int *body_indices;
    size_t body_count;
} VectorizationStateFull;


typedef struct {
    int cmp_idx;        /* OP_CMP */
    int condset_idx;    /* OP_COND_SET */
    int je_idx;         /* OP_JE */
    int then_start;     /* start instruction of then arm */
    int then_end;       /* end instruction of then arm */
    int jmp_idx;        /* OP_JMP (or -1 if single arm) */
    int else_label_idx; /* OP_LABEL (or -1) */
    int else_start;     /* start instruction of else arm (or -1) */
    int else_end;       /* end instruction of else arm (or -1) */
    int end_label_idx;  /* OP_LABEL */
    int res_temp;       /* destination temp receiving the selected value */
    int then_val;       /* temp holding then-value */
    int else_val;       /* temp holding else-value */
    int cond;           /* condition code (CC_GT, CC_LT, etc.) */
    bool is_fp;         /* true if floating point comparison */
    int esz;            /* 4 or 8 */
    int vec_mask;       /* allocated vector mask temp */
    int vec_res;        /* allocated vector result temp */
    int vec_then;       /* allocated or mapped vector then temp */
    int vec_else;       /* allocated or mapped vector else temp */
} LoopCondDiamond;

void analyze_loop_for_vectorization_full(VectorizationStateFull *state, LoopInfo *loop, bool nested);
void vectorization_analyze_full(VectorizationStateFull *state);

#define VEC_MAX_SPLATS 8

/* ZC_VEC_DEBUG=1 refusal logging (see vec_util.c) */
#define ZC_VEC_REFUSE(reason) zc_vec_refuse(__func__, __LINE__, (reason))

void zc_vec_refuse(const char *fn, int line, const char *reason);
bool is_vec_arith(Instr *instr);
bool instr_writes_temp(const Instr *ins, uint32_t t);
bool is_inplace_ext_on(const Instr *ins, uint32_t t);
bool resolve_const_at(ZeroCCCompiler *c, int from_idx, uint32_t temp, int64_t *out, int *def_idx_out);
bool resolve_const(ZeroCCCompiler *c, int from_idx, uint32_t temp, int64_t *out);
void mark_snan_fixup_ranges(ZeroCCCompiler *c, int start, int end, uint8_t *skip_mask);
bool temp_redefined_in_span(ZeroCCCompiler *c, int start, int end,
                                   const uint8_t *skip_mask, uint32_t t);
int find_def_backward_in_loop(ZeroCCCompiler *c, int start, int pos,
                                     const uint8_t *skip_mask, uint32_t t);
bool is_temp_or_slot_invariant_bound(ZeroCCCompiler *c, int start, int end, int cmp_idx,
                                            const uint8_t *skip_mask, uint32_t t,
                                            int32_t *out_slot);
bool is_indexed_add(ZeroCCCompiler *c, int start, int end, int add_idx,
                           const uint8_t *skip_mask, int loop_var, int32_t counter_slot,
                           int *out_base_temp, int *out_idx_temp, int *out_scale);
bool get_indexed_info(ZeroCCCompiler *c, int start, int end, int pos,
                             const uint8_t *skip_mask, uint32_t addr,
                             int loop_var, int32_t counter_slot,
                             int *out_base_temp, int *out_idx_temp, int *out_scale);
int classify_addr_temp(ZeroCCCompiler *c, int start, int end, int pos,
                              const uint8_t *skip_mask, uint32_t t,
                              int loop_var, int32_t counter_slot, int depth,
                              int *scale_out, int32_t *out_base, bool *have_base);
/* Sprint 671: canonical identity of an address expression's invariant
 * part (the row base of `a[i][j]`), 0 when there is none. */
uint64_t vec_invariant_part_id(ZeroCCCompiler *c, int start, int end, int pos,
                               const uint8_t *skip_mask, uint32_t t,
                               int loop_var, int32_t counter_slot, bool *unknown);
/* Per-analysis state for value_is_vec_chain (was two file-scope globals). */
typedef struct {
    bool saw_neg;           /* set when a chain contains an OP_NEG (needs the zero vector) */
    bool allow_const_splat; /* fixed-width: loop-invariant constants in a chain are splatted */
    bool saw_load;          /* this value chain has an array-load leaf */
    bool allow_divmod;      /* Sprint 619: OP_DIV/OP_MOD admitted (shape pre-validated) */
    /* Sprint 1410: a loop-invariant runtime scalar (parameter/local) in
     * an integer chain is splatted once before the loop. body_end and
     * elem_size bound the invariance proof; both must be set. */
    bool allow_runtime_splat;
    int allow_fp_runtime_splat; /* FP runtime scalar: 1 = scalable RVV (1418), 2 = fixed-width (1429) */
    bool saw_runtime_splat; /* this value chain has a runtime-splat leaf */
    int body_end;           /* last body index, 0 = runtime splats refused */
    int elem_size;          /* compute element size in bytes (1, 2 or 4) */
} VecChainCtx;
bool value_is_vec_chain(ZeroCCCompiler *c, int start, int pos,
                               const uint8_t *skip_mask, uint32_t t, int depth, VecChainCtx *vc);
/* Sprint 1410: validate `t` (read at `pos`) as a runtime-splat leaf: a
 * temp defined before the loop and never rewritten in the body, or an
 * in-body load of a private stack slot never written in the body and
 * whose address is never taken. On success *def_out is the defining
 * instruction (or -1 for a pre-loop temp) and *slot_out the stack slot
 * for a slot load (0 otherwise). */
void vec_detect_scalable_reduction(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                                   int start, int end, const uint8_t *skip_mask,
                                   int loop_var, int32_t counter_slot,
                                   bool *has_fp, bool *has_double);
bool vec_rewrite_neg(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                     Instr *instr, int i, int v_zero, int esz,
                     bool is_256, bool is_512, int *scalar_to_vec_map,
                     LoopCondDiamond *diamonds, int diamond_count);
int find_def_backward_any(ZeroCCCompiler *c, int pos, uint32_t t);
bool vec_fp_splat_slot_leaf(ZeroCCCompiler *c, int start, int end,
                            const uint8_t *skip_mask, int def_idx, int elem_size,
                            int fp_mode, int *def_out, int32_t *slot_out,
                            int *scalar_esz_out);
bool vec_fp_load_is_slot(ZeroCCCompiler *c, int i, const Instr *instr, int32_t slot);
bool vec_runtime_splat_leaf(ZeroCCCompiler *c, int start, int end, int pos,
                            const uint8_t *skip_mask, uint32_t t, int elem_size,
                            int fp_mode, int *def_out, int32_t *slot_out,
                            int *scalar_esz_out);
bool trace_temp_to_slot_load(ZeroCCCompiler *c, int start, int pos,
                                    const uint8_t *skip_mask, uint32_t t,
                                    int32_t counter_slot);
bool acc_operand_is_plain(ZeroCCCompiler *c, int start, int pos,
                                 const uint8_t *skip_mask, uint32_t t, int depth);
bool detect_loop_reduction(
    ZeroCCCompiler *c,
    int start, int end,
    const uint8_t *skip_mask,
    int loop_var,
    int32_t counter_slot,
    int *out_arr_load_idx,
    int *out_red_load_idx,
    int *out_red_store_idx,
    int *out_red_arith_idx,
    int32_t *out_red_slot,
    int *out_red_temp,
    int *out_red_op,
    bool *out_is_fp,
    bool *out_is_double,
    int chain_mode /* 0 plain, 1 chain operand (1429 fixed), 2 chain + RVV acc forms (1418) */
);
int detect_loop_diamonds(ZeroCCCompiler *c, int start, int end, int test_idx,
                                const uint8_t *skip_mask, LoopCondDiamond *diamonds, int max_diamonds);
int get_rvv_op(int scalar_op);
int get_sve_op(int scalar_op);
int get_vec_op(int scalar_op, bool is_double, bool is_int32, bool is_int16, bool is_int8, bool is_256, bool is_512);
/* One splat operand collected for the transform: a constant definition
 * (is_runtime false, def_idx is the MOV_IMM/FMOV_IMM) or a Sprint 1410
 * runtime scalar (scalar_temp is the invariant temp; slot is its stack
 * slot for a slot-load leaf, 0 for a pre-loop temp; def_idx is the
 * slot load, or -1). */
typedef struct {
    int def_idx;
    uint32_t scalar_temp;
    int32_t slot;
    bool is_runtime;
    bool is_fp; /* runtime FP scalar (1418 RVV, 1429 fixed-width) */
    int scalar_esz; /* FP slot-load width (4 = float slot widened to double lanes), 0 otherwise */
} VecSplatDef;
int collect_splat_defs(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                              int start, int end, VecSplatDef *defs);
size_t splat_rodata(ZeroCCCompiler *c, const VectorizationInfo *vinfo, const Instr *d, int bytes);

void vec_collect_divmod_splats(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                               int *start_idx, int *end_idx, VecSplatDef *splat_def, int splat_n,
                               bool is_256, bool is_512,
                               int *mask_temp, uint32_t *mask_val, int *mask_vec, int *mask_n,
                               int *magic_temp, int *magic_width, uint32_t *magic_val,
                               int *magic_vec, int *magic_n,
                               int *divs_temp, int *divs_width, uint32_t *divs_val,
                               int *divs_vec, int *divs_n, bool *need_zero_vec);
int vec_build_magic_divmod(ZeroCCCompiler *c, int vec_src1, uint32_t d32, bool uns,
                           bool is_mod, int magic_v, int divisor_v, int v_zero,
                           Instr *seq, int *out_sn);

typedef struct {
    int kind;
    int64_t id;
    const char *name;
    int64_t off;
    uint64_t inv;
    bool inv_unknown;
} VecBaseId;

VecBaseId vec_base_identity(ZeroCCCompiler *c, int start, int end, int pos,
                               const uint8_t *skip_mask, uint32_t addr,
                               int loop_var, int32_t counter_slot);
int vec_base_relation(VecBaseId a, VecBaseId b);
typedef struct {
    uint32_t orig;
    uint32_t fresh; /* TEMP_NONE: live-in, keep orig */
} VecCloneTemp;

bool vec_clone_inplace_op(Opcode op);
uint32_t vec_clone_map_temp(ZeroCCCompiler *c, VecCloneTemp *map,
                                   int *map_n, int map_cap, uint32_t id,
                                   bool is_def);

int vec_materialize_splats(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                           int *start_idx, int *end_idx, bool is_256, bool is_512,
                           VecSplatDef *splat_def, int *splat_vec,
                           int *splat_scalar, int *splat_is_fp);

void vec_insert_cmp_guard(ZeroCCCompiler *c, int pos,
                          const VectorizationInfo *vinfo, uint32_t bound_t,
                          int target_label);

/* Sprint 1410/1491 alias guard analysis and insertion (vec_alias.c, vec_ops.c). */
bool vec_record_alias_guard_pair(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                                 int start, int end, const uint8_t *skip_mask,
                                 int loop_var, int32_t counter_slot,
                                 int pos1, uint32_t addr1, int esz1,
                                 int pos2, uint32_t addr2, int esz2,
                                 bool full_overlap, bool mixed_width, bool has_fp);
int vec_insert_alias_guard(ZeroCCCompiler *c, int pos,
                           const VectorizationInfo *vinfo, int target_label);

#endif
